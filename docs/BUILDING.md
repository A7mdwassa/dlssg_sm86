# Building, Testing, and Staging Releases

This page is the complete build reference for the reconstructed DLSSG for SM86
repository. For a short overview see the root [`README.md`](../README.md); for
architecture and change rules see [`DEVELOPMENT.md`](DEVELOPMENT.md).

## 1. Build targets at a glance

| Target | Host | Toolchain | Output |
|---|---|---|---|
| Portable tests | Linux | GCC/Clang C++20, CMake ≥ 3.20, Python 3 | `build/sm86_tests`, CTest result |
| Windows PE tests | Linux | `msvc-wine` (MSVC 14.44 + Windows SDK 10.0.26100) + Wine | `build-win/sm86_tests_win.exe` |
| Windows artifacts | Linux | `build_windows_artifacts_msvc_wine.sh` | `build-win/backend/sm86_backend.dll`, `build-win/proxies/*.dll` |
| Release tree | Linux | `scripts/build_release_linux.sh` | `<release_dir>/...` |
| Release tree | Windows | `scripts/build_release_windows.ps1` | `<release_dir>\...` |
| Static fidelity | Linux | Python 3 stdlib | console report; `docs/reconstructed/FIDELITY.md` snapshot |

No target in the portable test suite requires a GPU, network access, NVIDIA
drivers, or the NVIDIA DLLs. The release builders are the only scripts that
intentionally download NVIDIA assets.

## 2. Prerequisites

### 2.1 Linux portable build

- C++20 compiler (`g++` or `clang++`), CMake 3.20+, Python 3.
- The CMake project compiles all files under `src/` into `dlssg_core`, discovers
  `tests/native/*_test.cpp` into `sm86_tests`, and registers the Python test
  suite when `Python3` is found.

### 2.2 Linux release / Windows PE build (`msvc-wine`)

The scripts expect the local MSVC wrapper tree used by this repo:

```text
$HOME/msvc/
└── bin/x64/
    ├── msvcenv.sh
    ├── cl
    ├── ml64
    └── link
```

Override the root with `MSVC_ROOT=/path/to/msvc` when needed. The wrapper scripts
provide MSVC 14.44, Windows SDK 10.0.26100.0, and optional CUDA headers/wrappers.
The Linux release builder also requires `curl`, `unzip`, and `sha256sum`, plus
`bash`. Wine is needed to execute the Windows test executable, not to compile or
link DLLs.

### 2.3 Windows release build

- Visual Studio 2022/2026 Build Tools or full Visual Studio with the **Desktop
  development with C++** workload (MSVC x64 compiler, MASM `ml64`, linker,
  Windows SDK).
- PowerShell 5.1+ or PowerShell 7. `build_release_windows.ps1` checks for
  `cl.exe` in the current environment; if absent, it discovers the latest
  installation through `vswhere.exe` and imports `vcvars64.bat`'s environment
  into the process. You can also launch the script from a Developer PowerShell
  or Developer Command Prompt.
- `Expand-Archive` / `Invoke-WebRequest` (built into supported PowerShell
  versions). No Python installation is required for the Windows release script.

## 3. Portable Linux build and tests

```bash
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
python3 -m unittest discover -s tests/python -p 'test_*.py'
```

Expected current results:

- `sm86_tests`: **102 passed, 0 failed**
- Python suite: **34 tests, OK**

Every source file under `src/` is compiled into the portable core library,
including Win32 compatibility shims in test-only contexts. The Linux build uses
`-Wall -Wextra -Wpedantic -Werror`, so warnings are errors.

## 4. Windows PE tests and artifact builds via `msvc-wine`

### 4.1 Compile and run the Windows test executable

```bash
./scripts/build_windows_tests_msvc_wine.sh
```

This script:

1. Discovers every `src/**/*.cpp` translation unit (excluding non-version
   generated proxy variants and `xefg_absent.cpp`).
2. Adds `tests/native/test_main.cpp`, all `*_test.cpp`, and the six vendored
   Detours translation units.
3. Compiles them with `cl` (`/std:c++20 /EHsc /W3 /utf-8 /D_CRT_SECURE_NO_WARNINGS`)
   into `build-win/sm86_tests_win.exe`.
4. Runs the executable under Wine.

Expected current result: **105 passed, 0 failed**. This suite covers Windows
loader behavior, the proxy `LoadLibrary` re-entry regression, NVAPI CuModule
policy/ELF helpers, option wire structs, pack validation, and the portable
logic.

### 4.2 Build backend and all six proxies

```bash
./scripts/build_windows_artifacts_msvc_wine.sh
```

Outputs:

```text
build-win/
├── backend/sm86_backend.dll      22 exports, zero ordinal imports
└── proxies/
    ├── version.dll               19 exports
    ├── winmm.dll                 182 exports
    ├── dbghelp.dll               254 exports
    ├── dinput8.dll               8 exports
    ├── dxgi.dll                  22 exports
    └── d3d12.dll                 20 exports
```

The backend sources are compiled with `/DDLSSG_BACKEND_EXPORTS`; each proxy is
compiled with `/DDLSSG_TARGET_<NAME>` using its generated `.asm`, `.cpp`, `.def`,
`.h`, and shared loader/Detours sources. See `docs/DEVELOPMENT.md` for why the
six proxy targets cannot merely be arbitrary renames of one binary.

### 4.3 Static fidelity verification

```bash
python3 scripts/verify_fidelity.py --root . --release-root .
```

`--release-root` is the unmodified release directory containing the reference
`version.dll`, `alternatives/*.dll`, and `dlssg_sm86/` local assets. The script
performs 29 checks:

- PE export surfaces for all six shipped and built proxies;
- regenerated forwarder tables (`generate_proxy.py --check`);
- backend export names in source, reference DLL, and built DLL;
- zero ordinal imports in reference/built DLLs;
- generated metadata hashes and XeSS generated tables;
- factory INI equality;
- event-catalog coverage (81 event strings);
- absence of tracked binaries.

The last recorded snapshot is [`docs/reconstructed/FIDELITY.md`](reconstructed/FIDELITY.md).

## 5. Release tree builders

Both release scripts build `sm86_backend.dll`, build all six proxy targets, stage
the release tree, fetch NVIDIA runtime DLLs, and validate required files.

### 5.1 Commands

Linux:

```bash
# Default: latest NVIDIA main DLLs, no kernel packs
./scripts/build_release_linux.sh /path/to/release

# Pinned compatible runtime DLLs + local kernel packs
ENABLE_KERNELS=1 ./scripts/build_release_linux.sh /path/to/release-pinned

# Optional alternate local kernel-pack root
KERNELS_SOURCE=/path/to/dlssg_sm86 ENABLE_KERNELS=1 \
  ./scripts/build_release_linux.sh /path/to/release-pinned
```

Windows:

```powershell
# Default: latest NVIDIA main DLLs, no kernel packs
.\scripts\build_release_windows.ps1 -ReleaseDir C:\path\to\release

# Pinned compatible runtime DLLs + local kernel packs
$env:ENABLE_KERNELS = "1"
.\scripts\build_release_windows.ps1 -ReleaseDir C:\path\to\release-pinned
```

Both scripts accept a relative or absolute release directory; the default is
`dist/release` (Linux) / `dist\release` (Windows). Windows `ENABLE_KERNELS`
comes from the process environment; accepted values are unset, `0`, or `1` (any
other value fails). Linux accepts the same values via environment variable.

### 5.2 Output tree

Common files in every mode:

```text
<release_dir>/
├── dlssg_sm86.dll
├── dlssg_sm86/
│   ├── backend/sm86_backend.dll
│   ├── runtime/nvngx_dlssg.dll
│   ├── sr/nvngx_dlss.dll
│   └── rr/nvngx_dlssd.dll
└── proxies/
    ├── version.dll
    ├── winmm.dll
    ├── dbghelp.dll
    ├── dinput8.dll
    ├── dxgi.dll
    └── d3d12.dll
```

Additional files with `ENABLE_KERNELS=1`:

```text
<release_dir>/dlssg_sm86/kernels/fg_kernels.dll
<release_dir>/dlssg_sm86/rr/rr_kernels.dll
<release_dir>/dlssg_sm86/sr/sr_kernels.dll
<release_dir>/dlssg_sm86/xefg/xefg_kernels.dll
```

Details:

- The root `dlssg_sm86.dll` is a copy of the **version-target** proxy staged
  under the OptiScaler/sideload-friendly name. `proxies/version.dll` has the
  same bytes.
- The other files in `proxies/` are compiled for their own system-DLL forwarding
  target. They all contain the same mod loader/backend logic, but their export
  tables and forwarding slots differ so each works when placed beside a game
  under that name.
- The builders intentionally do not copy `dlssg_sm86.ini`; existing user
  configuration in a target directory is preserved. Copy
  `config/dlssg_sm86.ini` separately for a fresh installation.
- In default mode the scripts remove the four managed kernel-pack output paths
  from `<release_dir>` if they already exist, so re-running default mode over a
  previous `ENABLE_KERNELS=1` directory leaves a kernel-free tree.
- The builders compile the backend from the reconstructed source tree. The
  reconstructed backend currently exposes the full ABI surface and validation
  logic but its Windows GPU install adapter fails closed; live GPU validation in
  `PORTABILITY.md` used the matching shipped backend binary with the rebuilt
  proxy. Do not assume a release tree built here is a drop-in GPU runtime
  replacement for the shipped backend.

### 5.3 Default mode: latest NVIDIA/DLSS `main`

Default mode always downloads these files fresh from:

```text
https://raw.githubusercontent.com/NVIDIA/DLSS/main/lib/Windows_x86_64/rel/nvngx_dlssg.dll
https://raw.githubusercontent.com/NVIDIA/DLSS/main/lib/Windows_x86_64/rel/nvngx_dlss.dll
https://raw.githubusercontent.com/NVIDIA/DLSS/main/lib/Windows_x86_64/rel/nvngx_dlssd.dll
```

Downloads are written to a `.part` file, checked for a PE `MZ` header, and then
moved into place. The DLLs are not pinned because this mode is meant to track
the current upstream NVIDIA `main` branch. No kernel packs are staged.

> **Runtime-hash caveat:** the proxy/backend runtime identity gates expect the
> hashes recorded in `docs/reconstructed/CONTRACTS.md` and
> `src/common/runtime_identity.h`. NVIDIA `main` may publish a DLL whose file
> version string resembles the supported release but whose binary SHA-256 does
> not match; when using the full mod, `Mode=Bundled` will refuse that runtime
> (`bundled_runtime_unavailable` / runtime hash mismatch). For a complete
> compatible package with kernel packs, use `ENABLE_KERNELS=1`.

### 5.4 Pinned mode: `ENABLE_KERNELS=1`

This mode reproduces the runtime/kernel identity pairing used by the shipped
v0.4.3-bugfix2 package:

| Asset | Version | Bytes | SHA-256 |
|---|---|---:|---|
| `nvngx_dlssg.dll` | 310.9.16.0 | 7,506,544 | `cadee1aa6db3907babdc3285da2aebc4553d92b89c38ba3eae8abd8bba1bea72` |
| `nvngx_dlss.dll` | 310.9.16.0 | 74,187,376 | `858ccff96360c3098db9264cd6f13d04a027e09b6ce7ad5bbc297570e824b4f2` |
| `nvngx_dlssd.dll` | 310.9.0.0 | 79,669,360 | `8be37e0da7a04852a84e45315f7d231ca59a3c3c71f6b4ea9680e883966b3cbf` |
| `fg_kernels.dll` | pack `310.9.16` | 19,995,936 | `1b98a185873edefbfac0fbc2874b1da85289b84c963d340f87c7cc5e7eaff7b3` |
| `sr_kernels.dll` | schema 2 | 24,449,824 | `da77fb2ee39137145545511b68a179c85942b32615ddc615dcc4807a9c48801c` |
| `rr_kernels.dll` | schema 2 | 7,882,528 | `66450c1e516c8341323adb95eb4b872b8165ee6bec0edc0c7919368c94d4cc7a` |
| `xefg_kernels.dll` | model 15/18/perf | 24,363,296 | `00bf4d9a07ba9e855c9af2cdf76037c55ed14ab42a19e7f78917413ca846e73f` |

NVIDIA runtime archives come from pinned DLSS Swapper mirrors (matching NVIDIA
signed binaries):

```text
nvngx_dlssg: https://dlss-swapper-downloads.beeradmoore.com/dlss_g/dlss_g_v310.9.16.0_F80D3622BE5AF2DEA01EA7FC4A741520.zip
nvngx_dlss : https://dlss-swapper-downloads.beeradmoore.com/dlss/dlss_v310.9.16.0_C77DDAE731F54720DDEEEE06AC356C5A.zip
nvngx_dlssd: https://dlss-swapper-downloads.beeradmoore.com/dlss_d/dlss_d_v310.9.0.0_C45E1FFE3EC65E02A6466D3780757A6C.zip
```

The archive SHA-256 values are verified before extraction, then the extracted
DLL SHA-256 is verified before staging:

- `nvngx_dlssg` archive: `3a249b94bb2961a17a151ad2634eab0d05defda7df5467de85a75ef411261285`
- `nvngx_dlss` archive: `6c15c2d5e106379175671a95d8c387eae2d58f322a071b9b2d045eee2f271fc3`
- `nvngx_dlssd` archive: `bea91e63794507c031aa009a59e56a5eeeac6d9819507c53d5dfd75fec6cc88a`

Cached archives live in `out/nvngx-cache/` and are reused only when their
SHA-256 still matches. Kernel packs are copied from `KERNELS_SOURCE` (default
`<repo>/dlssg_sm86/`) after validating all four source hashes. The kernels are
local binary assets in the working tree; they are ignored by git and are not
created by the scripts.

## 6. Generated metadata and tables

```bash
# Extract/refresh JSON metadata and C++ pack metadata from a reference release
DLSSG_RELEASE_ROOT=/path/to/dlssg-release-0.4.3-bugfix2-x64 \
python3 scripts/extract_release_metadata.py \
  --release-root "$DLSSG_RELEASE_ROOT" \
  --out generated/metadata \
  --header src/backend/generated/pack_metadata.h

# Verify proxy export tables against reference proxies
python3 scripts/generate_proxy.py --release-root . --check

# Regenerate XeSS descriptor tables (after updating extracted manifests)
python3 scripts/generate_xefg_tables.py
```

Generated files are deterministic; re-running against the same inputs should
produce no diff. Never stage raw DLLs, kernel bodies, weights, or shader
bytecode while refreshing metadata.

## 7. Legacy CMake/package wrapper

`build.ps1` / `build.cmd` are retained from the reconstructed release packaging
flow. They configure CMake with `DLSSG_RUNTIME_MODEL`, optional runtime paths,
kernel pack, and signing certificate arguments, then attempt install/package
under `dist/Release-<model>`. The primary, tested way to produce the documented
release tree with all current proxy/backend artifacts is
`scripts/build_release_linux.sh` or `scripts/build_release_windows.ps1`; use the
legacy wrapper only if you specifically need its CMake package flow.

## 8. Signing

See [`SIGNING.md`](SIGNING.md) for optional Authenticode SHA-256 signing of the
project DLLs (root proxy, alternative proxies, backend, resource packs) and
instructions for a throwaway self-signed test certificate. Never commit a
certificate, PFX, or password to the repository.

## 9. Cleanup and reproducibility

- `build/`, `build-win/`, `out/`, and `dist/` are local outputs/caches and are
  ignored by git.
- Pinned release archives are cached under `out/nvngx-cache/`; deleting that
  directory forces a fresh download and verification.
- Default latest downloads are not cached.
- Use a fresh temporary directory to verify release outputs if you need to
  ensure that no stale kernel or proxy files remain.
