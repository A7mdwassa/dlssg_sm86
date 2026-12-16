<#
.SYNOPSIS
Configure, build, test and install the reconstructed DLSSG for SM86 tree.
#>
[CmdletBinding()]
param(
    [ValidateSet("310.9.16", "310.9")]
    [string]$RuntimeModel = "310.9.16",
    [string]$Runtime310916 = "",
    [string]$Runtime3109 = "",
    [string]$KernelPack = "",
    [string]$BuildDirectory = "",
    [ValidateSet("Release", "Debug", "RelWithDebInfo")]
    [string]$Configuration = "Release",
    [string]$CMake = "cmake",
    [string]$Generator = "",
    [string]$SignCert = "",
    [string]$SignPass = "",
    [switch]$PackageOnly
)

$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $Root

if (-not $BuildDirectory) { $BuildDirectory = "out/build-$RuntimeModel" }

$expectedSha = @{
    "310.9.16" = "cadee1aa6db3907babdc3285da2aebc4553d92b89c38ba3eae8abd8bba1bea72"
    "310.9"    = "ff6e90eb78b827927dff5b4ecc6b1c870c2e9bca29ed9f48c7d348cc9e170b82"
}
$runtime = if ($RuntimeModel -eq "310.9.16") { $Runtime310916 } else { $Runtime3109 }
if (-not $runtime) {
    $runtime = Join-Path $Root "dlssg_sm86/runtime/nvngx_dlssg.dll"
}
if (-not (Test-Path -LiteralPath $runtime) -and $RuntimeModel -eq "310.9.16") {
    $fallback = Join-Path $Root "dlssg_sm86/runtime/nvngx_dlssg.dll"
    if (Test-Path -LiteralPath $fallback) { $runtime = $fallback }
}

if ($runtime -and (Test-Path -LiteralPath $runtime)) {
    $actual = (Get-FileHash -Algorithm SHA256 -LiteralPath $runtime).Hash.ToLowerInvariant()
    if ($actual -ne $expectedSha[$RuntimeModel]) {
        throw "Runtime hash mismatch for $runtime`: expected $($expectedSha[$RuntimeModel]), got $actual"
    }
} elseif (-not $PackageOnly) {
    Write-Warning "Runtime DLL not found; GPU-facing package checks will be skipped until -Runtime310916 is supplied."
}

$configureArgs = @(
    "-S", $Root, "-B", (Join-Path $Root $BuildDirectory),
    "-DDLSSG_RUNTIME_MODEL=$RuntimeModel",
    "-DDLSSG_BUILD_WINDOWS_TARGETS=ON"
)
if ($Generator) { $configureArgs += @("-G", $Generator) }
if ($RuntimeModel -eq "310.9.16") { $configureArgs += "-DDLSSG_RUNTIME_310916=$runtime" }
else { $configureArgs += "-DDLSSG_RUNTIME_3109=$runtime" }
if ($KernelPack) { $configureArgs += "-DDLSSG_KERNEL_PACK=$KernelPack" }
if ($SignCert) {
    $configureArgs += "-DDLSSG_SIGN_CERT=$SignCert"
    if ($SignPass) { $configureArgs += "-DDLSSG_SIGN_PASS=$SignPass" }
}

if (-not $PackageOnly) {
    & $CMake @configureArgs
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }
    & $CMake --build (Join-Path $Root $BuildDirectory) --config $Configuration --parallel
    if ($LASTEXITCODE -ne 0) { throw "CMake build failed" }
    & $CMake --build (Join-Path $Root $BuildDirectory) --config $Configuration --target RUN_TESTS
    if ($LASTEXITCODE -ne 0) { throw "CTest failed" }
}

& $CMake --install (Join-Path $Root $BuildDirectory) --config $Configuration --prefix (Join-Path $Root "dist/Release-$RuntimeModel")
if ($LASTEXITCODE -ne 0) { throw "Install/package step failed" }
Write-Host "Done. Output under dist/Release-$RuntimeModel"
