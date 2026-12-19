# DLSSG for SM86 — Reconstructed Source

Behavior-first source reconstruction of **DLSSG for SM86 v0.4.3-bugfix2**, a
Windows x64 / Direct3D 12 mod that lets **RTX 20 (SM75)** and **RTX 30 (SM86)**
GPUs run NVIDIA **DLSS Frame Generation (DLSS-G)** and provides optional
**XeSS-FG**, plus INT8-accelerated **DLSS Super Resolution (SR)** and **DLSS Ray
Reconstruction (RR)** routes.

This repository contains the reconstructed C++20 proxy/backend logic, generated
metadata tables, regression tests, reverse-engineering evidence, and Linux /
Windows release-tree build scripts. It intentionally does **not** track NVIDIA
runtime DLLs, kernel packs, IDA databases, or other opaque binary payloads.

> **Status and scope:** This is a reconstruction of the project-authored
> behavior, not a claim that every private build tool or GPU adapter is
> byte-identical to the original upstream source. Static/portable tests and
> Windows MSVC PE checks are automated here; live GPU validation is tracked
> separately in [`docs/reconstructed/PORTABILITY.md`](docs/reconstructed/PORTABILITY.md).

## Quick links

| I want to… | Read |
|---|---|
| Build or stage a release tree | [`docs/BUILDING.md`](docs/BUILDING.md) |
| Understand modules, contracts, and change workflow | [`docs/DEVELOPMENT.md`](docs/DEVELOPMENT.md) |
| Diagnose a game, build, or log issue | [`docs/TROUBLESHOOTING.md`](docs/TROUBLESHOOTING.md) |
| Install/configure the mod as an end user | [`docs/USER_GUIDE.en.md`](docs/USER_GUIDE.en.md) · [`docs/USER_GUIDE.zh-CN.md`](docs/USER_GUIDE.zh-CN.md) · [`docs/INSTALL.en.md`](docs/INSTALL.en.md) |
| Browse all documentation | [`docs/README.md`](docs/README.md) |
| See recovered binary contracts | [`docs/reconstructed/CONTRACTS.md`](docs/reconstructed/CONTRACTS.md) |
| See the evidence ledger | [`docs/reconstructed/EVIDENCE.md`](docs/reconstructed/EVIDENCE.md) |
| See verification results and gaps | [`docs/reconstructed/FIDELITY.md`](docs/reconstructed/FIDELITY.md) · [`docs/reconstructed/PORTABILITY.md`](docs/reconstructed/PORTABILITY.md) |
| Give instructions to an AI coding agent | [`AGENTS.md`](AGENTS.md) |

## What the project does

- **Proxy layer** — six proxy DLLs (`version`, `winmm`, `dbghelp`, `dinput8`,
  `dxgi`, `d3d12`) compiled from one loader source. Each preserves the System32
  export surface of its target DLL, intercepts DLSS/G NVIDIA module requests,
  validates the bundled runtime by SHA-256, and installs the backend.
- **Backend ABI and route logic** — 22 exported backend functions, exact
  wire-option structs, runtime profiles for DLSS-G 310.9.16.0 / 310.9.1.0,
  kernel selection, SR/RR gates and routes, XeSS-FG descriptor/route metadata,
  and portable NGX gate/parameter-store logic.
- **Kernel-pack readers** — strict PE resource / manifest / index readers for
  `fg_kernels.dll`, `sr_kernels.dll`, `rr_kernels.dll` (DLL and directory pack
  layouts), and `xefg_kernels.dll`, with whole-pack rejection and stable reason
  codes.
- **Windows interoperability fixes** — architecture spoofing, Detours-based
  `nvapi_QueryInterface` interception, a vkd3d-proton/Proton CuModule bridge for
  D3D12 DLSS-G 310.9, and load-hook re-entry protection for OptiScaler +
  Streamline on Assetto Corsa.
- **Diagnostics contracts** — event catalog, `fg_gate` summaries, crash record
  mapping, debug HUD / frame-timing helpers, capture option validation, and
  deterministic metadata extraction.
- **Release tooling** — Linux (MSVC via `msvc-wine`) and Windows (native MSVC)
  builders that compile the backend and all six proxy targets, stage local
  kernel packs when requested, and fetch NVIDIA runtime DLLs without committing
  any binaries.

## Repository layout

```text
.
├── CMakeLists.txt                 Portable C++20 library, native tests, Python tests
├── cmake/                         Build identity, package, and small-stack helpers
├── build.ps1 / build.cmd          Legacy CMake/package wrapper
├── config/dlssg_sm86.ini          Factory configuration (tracked copy)
├── dlssg_sm86.ini                 Shipped factory INI (reference copy)
├── dlssg_sm86/                    Local gitignored kernel packs (external inputs)
├── alternatives/                  Alternative proxy notes and local reference DLLs
├── generated/metadata/            Deterministically extracted JSON manifests/catalogs
├── src/
│   ├── common/                    ABI, gates, kernel selection, runtime identity, spoof policy
│   ├── pack/                      Strict FG/SR/RR/XeSS pack readers
│   ├── proxy/                     Six-target loader, INI/runtime logic, NVAPI bridge
│   └── backend/
│       ├── ngx/                   NGX ABI, parameter store, requirements, fg_gate
│       ├── fg/                    Kernel identity, variant registry, JIT cache, adapter choice
│       ├── runtimes/310_9_x/      Runtime profiles, backend install decision, exports
│       ├── snippet/               SR/RR route and set-selection logic
│       ├── xefg/                  XeSS-FG limits, models, routes, generated descriptors
│       ├── diag/                  Frame timing, capture options, HUD, probes, crash records
│       └── generated/             Generated pack metadata header
├── scripts/
│   ├── build_release_linux.sh     Linux release-tree builder (msvc-wine)
│   ├── build_release_windows.ps1  Windows release-tree builder (native MSVC)
│   ├── build_windows_tests_msvc_wine.sh
│   ├── build_windows_artifacts_msvc_wine.sh
│   ├── extract_release_metadata.py
│   ├── generate_proxy.py
│   ├── generate_xefg_tables.py
│   └── verify_fidelity.py
├── tests/
│   ├── native/                    102 C++20 regression tests
│   ├── python/                    34 Python stdlib tests
│   ├── fixtures/                  Synthetic pack and Win32 stub fixtures
│   └── golden/surface.json        Pinned external export/ABI surface
└── docs/                          User guides, architecture, reconstruction evidence, operations
```

Ignored external inputs:

- `dlssg_sm86/` — local reference kernel packs, runtime DLLs, and optional
  genuine backend/runtime binaries (never committed).
- `version.dll`, `alternatives/*.dll`, `*.i64` — shipped reference binaries and
  IDA databases used for fidelity checks (never committed).
- `build/`, `build-win/`, `out/`, `dist/` — build outputs and download caches.

## Quick build and test

### Portable tests (Linux, C++20 + Python stdlib)

```bash
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
python3 -m unittest discover -s tests/python -p 'test_*.py'
```

### Build a release tree

Linux requires the local `msvc-wine` toolchain (`$HOME/msvc/bin/x64/cl`,
`ml64`, `link`, `msvcenv.sh`) plus `curl`, `unzip`, and `sha256sum`:

```bash
./scripts/build_release_linux.sh /path/to/release
ENABLE_KERNELS=1 ./scripts/build_release_linux.sh /path/to/release-pinned
```

Windows requires an MSVC x64 build tools installation (auto-discovered through
`vswhere.exe`, or run from a Developer PowerShell/Command Prompt):

```powershell
.\scripts\build_release_windows.ps1 -ReleaseDir C:\path\to\release
$env:ENABLE_KERNELS = "1"
.\scripts\build_release_windows.ps1 -ReleaseDir C:\path\to\release-pinned
```

Both scripts produce:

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

The root `dlssg_sm86.dll` is the version-target proxy staged under the
sideload/OptiScaler-friendly name. The six files under `proxies/` are compiled
for their respective forwarding targets, so each preserves the correct export
surface; `proxies/version.dll` is byte-identical to the root copy.

#### Default mode vs `ENABLE_KERNELS=1`

| Mode | NVIDIA `nvngx_*` DLLs | Kernel packs |
|---|---|---|
| Default (`ENABLE_KERNELS=0`/unset) | Downloaded fresh from [`NVIDIA/DLSS` `main`](https://github.com/NVIDIA/DLSS/tree/main/lib/Windows_x86_64/rel) (`nvngx_dlss.dll`, `nvngx_dlssd.dll`, `nvngx_dlssg.dll`), validated as PE DLLs | Not included; managed kernel outputs are removed from the release tree |
| `ENABLE_KERNELS=1` | Pinned compatible versions verified by SHA-256: DLSS-G/SR 310.9.16.0 and RR 310.9.0.0 | Copied from `$KERNELS_SOURCE` (default: repo `dlssg_sm86/`) and verified by SHA-256 |

**Important:** the backend/proxy runtime identity gates are pinned to the
release-compatible hashes (`cadee1aa…` for DLSS-G, `858ccff9…` for SR,
`8be37e0d…` for RR). NVIDIA's `main` branch may publish DLLs with a different
binary hash/version even when the file version string is similar; those latest
DLLs are staged by the default mode for upstream tracking/tooling, but a runtime
hash mismatch will cause the mod to refuse the NVIDIA runtime at load time. Use
`ENABLE_KERNELS=1` for a complete, hash-compatible release tree with kernel
packs. Details and hashes are in [`docs/BUILDING.md`](docs/BUILDING.md).

## Verification status

| Check | Current result |
|---|---|
| Linux native C++ tests (`sm86_tests`) | **102 passed, 0 failed** |
| Python stdlib tests | **34 passed** |
| Windows x64 PE tests via MSVC/Wine | **105 passed, 0 failed** |
| Static fidelity (`verify_fidelity.py`) | **29/29 checks passed** |
| Live 007 First Light (Proton/Wine, RTX 3060) | Backend installs FG/SR/RR, CuModule bridge and 65/64 CU launches verified |
| Live Assetto Corsa + OptiScaler (Proton/Wine, RTX 3060) | DLSS-G 4X, Streamline init, FPS/menu overlay, and RSYNC cap verified |

See [`docs/reconstructed/PORTABILITY.md`](docs/reconstructed/PORTABILITY.md)
and [`docs/reconstructed/EVIDENCE.md`](docs/reconstructed/EVIDENCE.md) for the
exact commands, logs, hashes, and remaining unverified areas (other GPUs/games,
native Windows execution, full SR/RR/XeSS output fidelity, and signing).

## Configuration and user documentation

- Archived end-user guides: [`docs/USER_GUIDE.en.md`](docs/USER_GUIDE.en.md)
  and [`docs/USER_GUIDE.zh-CN.md`](docs/USER_GUIDE.zh-CN.md).
- Full INI reference: [`docs/INSTALL.en.md`](docs/INSTALL.en.md) /
  [`docs/INSTALL.md`](docs/INSTALL.md).
- Architectural deep dives: [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md),
  [`docs/CAPTURE.md`](docs/CAPTURE.md), [`docs/CAPTURE_SR.md`](docs/CAPTURE_SR.md).
- Optional Authenticode signing: [`docs/SIGNING.md`](docs/SIGNING.md).
- Factory INI: [`config/dlssg_sm86.ini`](config/dlssg_sm86.ini).

Common defaults: `Engine=DLSS`, `MaxGeneratedFrames=3` (4X), `Optimized=1`,
`Preset=A`, `[Runtime] Mode=Bundled`, logging at `dlssg_sm86\logs\dlssg_sm86.log`.
Only use the proxy/mod with single-player/offline games; do not use it in
multiplayer titles with anti-cheat.

## Known limitations

- The repository is a **behavior-first reconstruction**. Portable modules and
  Windows compile/link/export surfaces are tested here; the reconstructed
  Windows backend adapter fails closed for GPU hook installation until the
  full hardware adapter is implemented. Live GPU runs recorded in
  `PORTABILITY.md` used the matching shipped `sm86_backend.dll` alongside the
  rebuilt proxy.
- NVIDIA runtime DLLs and kernel/weight/shader payloads are third-party binary
  assets with their own terms and are not redistributed in git. The
  `dlssg_sm86/` folder is a local, gitignored input required by pinned builds.
- GPU validation is limited to the recorded hardware/titles; see
  `PORTABILITY.md` for the complete gap list.
- The default release mode intentionally fetches live NVIDIA `main` binaries;
  those binaries can change without notice or fail the pinned runtime hash gate.
  Use `ENABLE_KERNELS=1` for a reproducible compatible package.

## Contributing

Read [`AGENTS.md`](AGENTS.md) before making changes. The short version:

1. Keep binary payloads and build outputs out of git.
2. Treat binary evidence and tests as authoritative over stale prose; record
   discrepancies in `docs/reconstructed/EVIDENCE.md`.
3. Add or update regression tests for behavior changes and keep `ctest`,
   Python tests, Windows PE tests, and `verify_fidelity.py` green.
4. Regenerate generated metadata/tables with the scripts instead of editing
   generated files by hand.
5. Update the relevant doc when behavior, build steps, or contracts change.

## License and third-party notices

Project-authored source is MIT-licensed (`LICENSE.md`). Vendored Microsoft
Detours, adapted NVAPI CuModule/fatbin policy helpers, and third-party notices
are documented in `THIRD_PARTY_NOTICES.txt` and `third_party/*/LICENSE.md`.
NVIDIA/Intel runtime and kernel payloads remain under their respective terms
and are not part of this source repository.
