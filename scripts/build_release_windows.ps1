# Build the release tree on Windows with MSVC.
#
# Output layout:
#   <ReleaseDir>\dlssg_sm86.dll
#   <ReleaseDir>\dlssg_sm86\backend\sm86_backend.dll
#   <ReleaseDir>\dlssg_sm86\rr\nvngx_dlssd.dll
#   <ReleaseDir>\dlssg_sm86\sr\nvngx_dlss.dll
#   <ReleaseDir>\dlssg_sm86\runtime\nvngx_dlssg.dll
#   <ReleaseDir>\proxies\{version,winmm,dbghelp,dinput8,dxgi,d3d12}.dll
#   with ENABLE_KERNELS=1, also:
#   <ReleaseDir>\dlssg_sm86\kernels\fg_kernels.dll
#   <ReleaseDir>\dlssg_sm86\rr\rr_kernels.dll
#   <ReleaseDir>\dlssg_sm86\sr\sr_kernels.dll
#   <ReleaseDir>\dlssg_sm86\xefg\xefg_kernels.dll
#
# By default the three NVIDIA nvngx_* DLLs are fetched from NVIDIA/DLSS main
# and no kernel packs are included. Set ENABLE_KERNELS=1 to use the pinned
# nvngx_* DLLs that match the backend profiles and copy the four kernel packs
# from the repository's local dlssg_sm86\ directory (override with
# KERNELS_SOURCE).
[CmdletBinding()]
param(
    [Parameter(Position = 0)]
    [string]$ReleaseDir = ""
)

$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"

$Root = Split-Path -Parent $PSScriptRoot
if (-not $ReleaseDir) {
    $ReleaseDir = Join-Path $Root "dist\release"
} elseif (-not [System.IO.Path]::IsPathRooted($ReleaseDir)) {
    $ReleaseDir = Join-Path (Get-Location).Path $ReleaseDir
}
$ReleaseDir = [System.IO.Path]::GetFullPath($ReleaseDir)

$BuildRoot = Join-Path $Root "out\release-build-windows"
$BuildCache = Join-Path $Root "out\nvngx-cache"
$KernelsSource = if ($env:KERNELS_SOURCE) { $env:KERNELS_SOURCE } else { Join-Path $Root "dlssg_sm86" }
$EnableKernelsValue = if ($null -eq $env:ENABLE_KERNELS) { "" } else { [string]$env:ENABLE_KERNELS }

function Write-ErrorMessage([string]$Message) {
    Write-Host "error: $Message" -ForegroundColor Red
}

function Get-Sha256([string]$Path) {
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
}

function Assert-FileHash([string]$Path, [string]$Expected, [string]$Label) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        throw "$Label not found: $Path"
    }
    $actual = Get-Sha256 $Path
    if ($actual -ne $Expected) {
        throw "$Label SHA-256 mismatch: expected $Expected, got $actual ($Path)"
    }
}

function Copy-VerifiedFile(
    [string]$Source,
    [string]$Destination,
    [string]$ExpectedSha256,
    [string]$Label
) {
    Assert-FileHash $Source $ExpectedSha256 "$Label source"
    $parent = Split-Path -Parent $Destination
    if ($parent) {
        New-Item -ItemType Directory -Path $parent -Force | Out-Null
    }
    $temporary = "$Destination.part"
    if (Test-Path -LiteralPath $temporary) { Remove-Item -LiteralPath $temporary -Force }
    Copy-Item -LiteralPath $Source -Destination $temporary -Force
    Assert-FileHash $temporary $ExpectedSha256 "$Label staged"
    if (Test-Path -LiteralPath $Destination) {
        Remove-Item -LiteralPath $Destination -Force
    }
    Move-Item -LiteralPath $temporary -Destination $Destination -Force
}

function Ensure-DownloadedFile(
    [string]$Url,
    [string]$Destination,
    [string]$ExpectedSha256,
    [string]$Label
) {
    $parent = Split-Path -Parent $Destination
    if ($parent) {
        New-Item -ItemType Directory -Path $parent -Force | Out-Null
    }
    if (Test-Path -LiteralPath $Destination) {
        if ((Get-Sha256 $Destination) -eq $ExpectedSha256) { return }
    }
    $temporary = "$Destination.part"
    if (Test-Path -LiteralPath $temporary) { Remove-Item -LiteralPath $temporary -Force }
    Write-Host "Downloading $Label ..."
    try {
        Invoke-WebRequest -Uri $Url -OutFile $temporary -UseBasicParsing
    } catch {
        if (Test-Path -LiteralPath $temporary) { Remove-Item -LiteralPath $temporary -Force }
        throw "failed to download $Label from ${Url}: $_"
    }
    try {
        Assert-FileHash $temporary $ExpectedSha256 "$Label archive"
    } catch {
        Remove-Item -LiteralPath $temporary -Force -ErrorAction SilentlyContinue
        throw
    }
    if (Test-Path -LiteralPath $Destination) {
        Remove-Item -LiteralPath $Destination -Force
    }
    Move-Item -LiteralPath $temporary -Destination $Destination -Force
}

function Invoke-Checked([string]$Exe, [string[]]$Arguments) {
    & $Exe @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Exe failed with exit code $LASTEXITCODE"
    }
}

function Install-LatestDll(
    [string]$Url,
    [string]$Destination,
    [string]$Label
) {
    $parent = Split-Path -Parent $Destination
    if ($parent) {
        New-Item -ItemType Directory -Path $parent -Force | Out-Null
    }
    $temporary = "$Destination.part"
    if (Test-Path -LiteralPath $temporary) { Remove-Item -LiteralPath $temporary -Force }
    Write-Host "Downloading latest $Label from NVIDIA/DLSS main ..."
    try {
        Invoke-WebRequest -Uri $Url -OutFile $temporary -UseBasicParsing
    } catch {
        if (Test-Path -LiteralPath $temporary) { Remove-Item -LiteralPath $temporary -Force }
        throw "failed to download $Label from ${Url}: $_"
    }
    $stream = [System.IO.File]::OpenRead($temporary)
    try {
        $mz0 = $stream.ReadByte()
        $mz1 = $stream.ReadByte()
    } finally {
        $stream.Dispose()
    }
    if ($mz0 -ne 0x4D -or $mz1 -ne 0x5A) {
        Remove-Item -LiteralPath $temporary -Force -ErrorAction SilentlyContinue
        throw "$Label from $Url is not a PE DLL"
    }
    if (Test-Path -LiteralPath $Destination) {
        Remove-Item -LiteralPath $Destination -Force
    }
    Move-Item -LiteralPath $temporary -Destination $Destination -Force
}

function Initialize-MsvcEnvironment {
    $cl = Get-Command "cl.exe" -ErrorAction SilentlyContinue
    if ($cl) { return $cl.Source }

    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path -LiteralPath $vswhere) {
        $install = & $vswhere -latest -products "*" `
            -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
            -property installationPath | Select-Object -First 1
        if ($install) {
            $vcvars = Join-Path $install "VC\Auxiliary\Build\vcvars64.bat"
            if (Test-Path -LiteralPath $vcvars) {
                $envLines = & cmd.exe /d /s /c "`"$vcvars`" >nul && set"
                foreach ($line in $envLines) {
                    if ($line -match "^([^=]+)=(.*)$") {
                        [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], "Process")
                    }
                }
            }
        }
    }

    $cl = Get-Command "cl.exe" -ErrorAction SilentlyContinue
    if (-not $cl) {
        throw "cl.exe not found. Run this script from a Visual Studio Developer PowerShell/Command Prompt, or install the MSVC x64 build tools."
    }
    return $cl.Source
}

# Latest NVIDIA/DLSS main runtimes (default; no kernel packs).
$NvidiaMainBase = "https://raw.githubusercontent.com/NVIDIA/DLSS/main/lib/Windows_x86_64/rel"
$LatestRuntimeAssets = @(
    [pscustomobject]@{
        Label = "nvngx_dlssg.dll"
        Url = "$NvidiaMainBase/nvngx_dlssg.dll"
        DllName = "nvngx_dlssg.dll"
        RelativeDest = "dlssg_sm86\runtime\nvngx_dlssg.dll"
    },
    [pscustomobject]@{
        Label = "nvngx_dlss.dll"
        Url = "$NvidiaMainBase/nvngx_dlss.dll"
        DllName = "nvngx_dlss.dll"
        RelativeDest = "dlssg_sm86\sr\nvngx_dlss.dll"
    },
    [pscustomobject]@{
        Label = "nvngx_dlssd.dll"
        Url = "$NvidiaMainBase/nvngx_dlssd.dll"
        DllName = "nvngx_dlssd.dll"
        RelativeDest = "dlssg_sm86\rr\nvngx_dlssd.dll"
    }
)

# Pinned NVIDIA runtime assets (ENABLE_KERNELS=1).  These are the exact
# versions matching the local kernel packs and backend profiles:
# DLSS-G/SR 310.9.16.0 and RR 310.9.0.0.
$PinnedRuntimeAssets = @(
    [pscustomobject]@{
        Name = "dlssg"
        Label = "nvngx_dlssg"
        Url = "https://dlss-swapper-downloads.beeradmoore.com/dlss_g/dlss_g_v310.9.16.0_F80D3622BE5AF2DEA01EA7FC4A741520.zip"
        ZipSha256 = "3a249b94bb2961a17a151ad2634eab0d05defda7df5467de85a75ef411261285"
        DllName = "nvngx_dlssg.dll"
        DllSha256 = "cadee1aa6db3907babdc3285da2aebc4553d92b89c38ba3eae8abd8bba1bea72"
        RelativeDest = "dlssg_sm86\runtime\nvngx_dlssg.dll"
    },
    [pscustomobject]@{
        Name = "dlss"
        Label = "nvngx_dlss"
        Url = "https://dlss-swapper-downloads.beeradmoore.com/dlss/dlss_v310.9.16.0_C77DDAE731F54720DDEEEE06AC356C5A.zip"
        ZipSha256 = "6c15c2d5e106379175671a95d8c387eae2d58f322a071b9b2d045eee2f271fc3"
        DllName = "nvngx_dlss.dll"
        DllSha256 = "858ccff96360c3098db9264cd6f13d04a027e09b6ce7ad5bbc297570e824b4f2"
        RelativeDest = "dlssg_sm86\sr\nvngx_dlss.dll"
    },
    [pscustomobject]@{
        Name = "dlssd"
        Label = "nvngx_dlssd"
        Url = "https://dlss-swapper-downloads.beeradmoore.com/dlss_d/dlss_d_v310.9.0.0_C45E1FFE3EC65E02A6466D3780757A6C.zip"
        ZipSha256 = "bea91e63794507c031aa009a59e56a5eeeac6d9819507c53d5dfd75fec6cc88a"
        DllName = "nvngx_dlssd.dll"
        DllSha256 = "8be37e0da7a04852a84e45315f7d231ca59a3c3c71f6b4ea9680e883966b3cbf"
        RelativeDest = "dlssg_sm86\rr\nvngx_dlssd.dll"
    }
)

$KernelAssets = @(
    [pscustomobject]@{
        RelativePath = "kernels\fg_kernels.dll"
        Label = "fg_kernels.dll"
        Sha256 = "1b98a185873edefbfac0fbc2874b1da85289b84c963d340f87c7cc5e7eaff7b3"
    },
    [pscustomobject]@{
        RelativePath = "sr\sr_kernels.dll"
        Label = "sr_kernels.dll"
        Sha256 = "da77fb2ee39137145545511b68a179c85942b32615ddc615dcc4807a9c48801c"
    },
    [pscustomobject]@{
        RelativePath = "rr\rr_kernels.dll"
        Label = "rr_kernels.dll"
        Sha256 = "66450c1e516c8341323adb95eb4b872b8165ee6bec0edc0c7919368c94d4cc7a"
    },
    [pscustomobject]@{
        RelativePath = "xefg\xefg_kernels.dll"
        Label = "xefg_kernels.dll"
        Sha256 = "00bf4d9a07ba9e855c9af2cdf76037c55ed14ab42a19e7f78917413ca846e73f"
    }
)

$ProxyNames = @("version", "winmm", "dbghelp", "dinput8", "dxgi", "d3d12")

try {
    if ($EnableKernelsValue -notin @("", "0", "1")) {
        throw "ENABLE_KERNELS must be 0 or 1"
    }
    $UsePinnedKernels = ($EnableKernelsValue -eq "1")

    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

    $clExe = Initialize-MsvcEnvironment
    $msvcBin = Split-Path -Parent $clExe
    $mlExe = Join-Path $msvcBin "ml64.exe"
    $linkExe = Join-Path $msvcBin "link.exe"
    if (-not (Test-Path -LiteralPath $mlExe)) { throw "ml64.exe not found beside $clExe" }
    if (-not (Test-Path -LiteralPath $linkExe)) { throw "link.exe not found beside $clExe" }

    # Validate local kernel packs before building or downloading (pinned mode only).
    if ($UsePinnedKernels) {
        foreach ($asset in $KernelAssets) {
            $sourcePath = Join-Path $KernelsSource $asset.RelativePath
            Assert-FileHash $sourcePath $asset.Sha256 "$($asset.Label) source"
        }
    }

    if (Test-Path -LiteralPath $BuildRoot) {
        Remove-Item -LiteralPath $BuildRoot -Recurse -Force
    }
    New-Item -ItemType Directory -Path $BuildRoot -Force | Out-Null

    # --- backend ----------------------------------------------------------
    $backendWork = Join-Path $BuildRoot "backend"
    New-Item -ItemType Directory -Path $backendWork -Force | Out-Null
    $backendSources = @(
        "src\backend\diag\capture.cpp",
        "src\backend\diag\capture_rr.cpp",
        "src\backend\diag\capture_sr.cpp",
        "src\backend\diag\crash_record.cpp",
        "src\backend\diag\debug_hud.cpp",
        "src\backend\diag\frame_timing.cpp",
        "src\backend\diag\marker.cpp",
        "src\backend\fg\jit_cache.cpp",
        "src\backend\ngx\fg_gate.cpp",
        "src\backend\runtimes\310_9_x\backend.cpp",
        "src\backend\runtimes\310_9_x\backend_exports.cpp",
        "src\backend\snippet\sr_310_7\sr_route.cpp",
        "src\backend\xefg\xefg_descriptors.cpp",
        "src\backend\xefg\xefg_engine.cpp",
        "src\pack\kernel_set.cpp",
        "third_party\Detours\src\detours.cpp",
        "third_party\Detours\src\modules.cpp",
        "third_party\Detours\src\disasm.cpp",
        "third_party\Detours\src\disolx64.cpp",
        "third_party\Detours\src\image.cpp",
        "third_party\Detours\src\creatwth.cpp"
    ) | ForEach-Object { Join-Path $Root $_ }

    Write-Host "Building sm86_backend.dll ..."
    Push-Location $backendWork
    try {
        $clArgs = @(
            "/nologo", "/std:c++20", "/EHsc", "/W3", "/utf-8",
            "/D_CRT_SECURE_NO_WARNINGS", "/DDLSSG_BACKEND_EXPORTS",
            "/I", (Join-Path $Root "src"),
            "/I", (Join-Path $Root "third_party\Detours\src")
        ) + $backendSources + @(
            "/LD", "/Fe:sm86_backend.dll", "/link", "/SUBSYSTEM:WINDOWS"
        )
        Invoke-Checked $clExe $clArgs
    } finally {
        Pop-Location
    }
    $backendDll = Join-Path $backendWork "sm86_backend.dll"
    if (-not (Test-Path -LiteralPath $backendDll)) {
        throw "backend build did not produce $backendDll"
    }

    # --- proxies ----------------------------------------------------------
    $proxyOutput = Join-Path $BuildRoot "proxies"
    New-Item -ItemType Directory -Path $proxyOutput -Force | Out-Null
    $proxyObjects = @(
        "loader.obj", "file_hash.obj", "log.obj", "arch_spoof.obj",
        "nvapi_cu_bridge.obj", "proxy.obj", "detours.obj", "modules.obj",
        "disasm.obj", "disolx64.obj", "image.obj", "creatwth.obj",
        "proxy_fwd.obj"
    )
    $proxySources = @(
        "src\proxy\loader.cpp",
        "src\proxy\file_hash.cpp",
        "src\proxy\loader\log.cpp",
        "src\proxy\loader\arch_spoof.cpp",
        "src\proxy\loader\nvapi_cu_bridge.cpp",
        "third_party\Detours\src\detours.cpp",
        "third_party\Detours\src\modules.cpp",
        "third_party\Detours\src\disasm.cpp",
        "third_party\Detours\src\disolx64.cpp",
        "third_party\Detours\src\image.cpp",
        "third_party\Detours\src\creatwth.cpp"
    ) | ForEach-Object { Join-Path $Root $_ }

    foreach ($name in $ProxyNames) {
        $work = Join-Path $BuildRoot "proxy-work\$name"
        New-Item -ItemType Directory -Path (Join-Path $work "asm") -Force | Out-Null
        Copy-Item -LiteralPath (Join-Path $Root "src\proxy\generated\$name\proxy.asm") `
            -Destination (Join-Path $work "asm\proxy_fwd.asm") -Force
        Copy-Item -LiteralPath (Join-Path $Root "src\proxy\generated\$name\proxy.def") `
            -Destination (Join-Path $work "proxy.def") -Force

        Write-Host "Building proxies\$name.dll ..."
        Push-Location $work
        try {
            Invoke-Checked $mlExe @("/nologo", "/c", "asm\proxy_fwd.asm")
            $targetMacro = "/DDLSSG_TARGET_$($name.ToUpperInvariant())"
            $clArgs = @(
                "/nologo", "/c", "/std:c++20", "/EHsc", "/W3", "/utf-8",
                "/D_CRT_SECURE_NO_WARNINGS", $targetMacro,
                "/I", (Join-Path $Root "src"),
                "/I", (Join-Path $Root "third_party\Detours\src")
            ) + $proxySources + @(
                (Join-Path $Root "src\proxy\generated\$name\proxy.cpp")
            )
            Invoke-Checked $clExe $clArgs
            $linkArgs = @(
                "/nologo", "/DLL", "/DEF:proxy.def", "/OUT:$name.dll",
                "/SUBSYSTEM:WINDOWS"
            ) + $proxyObjects
            Invoke-Checked $linkExe $linkArgs
        } finally {
            Pop-Location
        }
        $builtProxy = Join-Path $work "$name.dll"
        if (-not (Test-Path -LiteralPath $builtProxy)) {
            throw "proxy build did not produce $builtProxy"
        }
        Copy-Item -LiteralPath $builtProxy -Destination (Join-Path $proxyOutput "$name.dll") -Force
    }

    # --- stage release tree ----------------------------------------------
    $releaseBackendDir = Join-Path $ReleaseDir "dlssg_sm86\backend"
    $releaseProxyDir = Join-Path $ReleaseDir "proxies"
    New-Item -ItemType Directory -Path $releaseBackendDir -Force | Out-Null
    New-Item -ItemType Directory -Path $releaseProxyDir -Force | Out-Null

    # Root package DLL is the version-target proxy, matching the shipped
    # dlssg_sm86.dll sideload name without changing its forwarding table.
    Copy-Item -LiteralPath (Join-Path $proxyOutput "version.dll") `
        -Destination (Join-Path $ReleaseDir "dlssg_sm86.dll") -Force
    Copy-Item -LiteralPath $backendDll `
        -Destination (Join-Path $releaseBackendDir "sm86_backend.dll") -Force
    foreach ($name in $ProxyNames) {
        Copy-Item -LiteralPath (Join-Path $proxyOutput "$name.dll") `
            -Destination (Join-Path $releaseProxyDir "$name.dll") -Force
    }

    if ($UsePinnedKernels) {
        # Kernel packs come from the repository checkout.
        foreach ($asset in $KernelAssets) {
            Copy-VerifiedFile `
                (Join-Path $KernelsSource $asset.RelativePath) `
                (Join-Path $ReleaseDir ("dlssg_sm86\" + $asset.RelativePath)) `
                $asset.Sha256 $asset.Label
        }

        # Pinned NVIDIA runtimes matching the kernel packs.
        foreach ($asset in $PinnedRuntimeAssets) {
            $zipPath = Join-Path $BuildCache ("$($asset.Name).zip")
            Ensure-DownloadedFile $asset.Url $zipPath $asset.ZipSha256 "$($asset.Label) archive"

            $extractDir = Join-Path $BuildRoot ("extract-" + $asset.Name)
            if (Test-Path -LiteralPath $extractDir) {
                Remove-Item -LiteralPath $extractDir -Recurse -Force
            }
            New-Item -ItemType Directory -Path $extractDir -Force | Out-Null
            Expand-Archive -LiteralPath $zipPath -DestinationPath $extractDir -Force
            Copy-VerifiedFile `
                (Join-Path $extractDir $asset.DllName) `
                (Join-Path $ReleaseDir $asset.RelativeDest) `
                $asset.DllSha256 "$($asset.DllName)"
        }
    } else {
        # Default: latest NVIDIA/DLSS main runtimes, no kernel packs.
        foreach ($asset in $KernelAssets) {
            $kernelPath = Join-Path $ReleaseDir ("dlssg_sm86\" + $asset.RelativePath)
            if (Test-Path -LiteralPath $kernelPath) {
                Remove-Item -LiteralPath $kernelPath -Force
            }
        }
        foreach ($asset in $LatestRuntimeAssets) {
            Install-LatestDll $asset.Url (Join-Path $ReleaseDir $asset.RelativeDest) $asset.Label
        }
    }

    $requiredFiles = @(
        "dlssg_sm86.dll",
        "dlssg_sm86\backend\sm86_backend.dll",
        "dlssg_sm86\rr\nvngx_dlssd.dll",
        "dlssg_sm86\sr\nvngx_dlss.dll",
        "dlssg_sm86\runtime\nvngx_dlssg.dll",
        "proxies\version.dll",
        "proxies\winmm.dll",
        "proxies\dbghelp.dll",
        "proxies\dinput8.dll",
        "proxies\dxgi.dll",
        "proxies\d3d12.dll"
    )
    if ($UsePinnedKernels) {
        $requiredFiles += @(
            "dlssg_sm86\kernels\fg_kernels.dll",
            "dlssg_sm86\rr\rr_kernels.dll",
            "dlssg_sm86\sr\sr_kernels.dll",
            "dlssg_sm86\xefg\xefg_kernels.dll"
        )
    }
    foreach ($relative in $requiredFiles) {
        $path = Join-Path $ReleaseDir $relative
        if (-not (Test-Path -LiteralPath $path -PathType Leaf) -or
            (Get-Item -LiteralPath $path).Length -eq 0) {
            throw "release is missing expected file: $path"
        }
    }

    Write-Host "Release tree ready at $ReleaseDir"
    foreach ($relative in @(
        "dlssg_sm86.dll",
        "dlssg_sm86\backend\sm86_backend.dll",
        "dlssg_sm86\runtime\nvngx_dlssg.dll",
        "dlssg_sm86\sr\nvngx_dlss.dll",
        "dlssg_sm86\rr\nvngx_dlssd.dll"
    )) {
        $path = Join-Path $ReleaseDir $relative
        Write-Host ("{0}  {1}" -f (Get-Sha256 $path), $path)
    }
} catch {
    Write-ErrorMessage $_.Exception.Message
    exit 1
}
