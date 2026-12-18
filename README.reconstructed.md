# DLSSG for SM86 v0.4.3-bugfix2 — Reconstructed Source

This tree reconstructs the project-authored source and generated metadata of the
Windows x64 / D3D12 **DLSSG for SM86** release from:

- the shipped documentation under `docs/`,
- `version.dll` (IDA database and PE exports),
- `sm86_backend.dll` (PE exports, disassembly/decompilation, RTTI and strings),
- the R2RADATA/metadata resources in `fg_kernels.dll`, `sr_kernels.dll`,
  `rr_kernels.dll`, and `xefg_kernels.dll`.

NVIDIA runtime DLLs (`nvngx_dlssg.dll`, `nvngx_dlss.dll`, `nvngx_dlssd.dll`) and
compiled kernel/weight payloads are **external binary assets** and are not
tracked. The original release package stays untouched and is used as the
read-only reference (`DLSSG_RELEASE_ROOT`, default repository root).

## Layout

| Path | Contents |
|---|---|
| `src/common/` | Loader/backend ABI (`mod_api.h`), bridge flags, kernel selection, SR/RR options, gates, spoof policy, runtime/plugin identities |
| `src/proxy/` | Shared proxy loader, strict INI parser/engines, runtime request logic, SHA-256, architecture spoof, NVAPI D3D12 CuModule/PTX bridge (`loader/nvapi_cu_bridge*`), backend wire-option builders (`backend_options.h`), generated forwarder tables for 6 proxy names |
| `src/backend/ngx/` | NGX parameter store, requirement bridge, portable `fg_gate` observer/refusal state machine |
| `src/backend/fg/` | Variant registry with handle-recycling guards, JIT cache, adapter choice, kernel identity |
| `src/backend/runtimes/310_9_x/` | Byte-exact 216-byte runtime profiles, install decision matrix, backend exports |
| `src/backend/snippet/` | SR/RR route policy, set choice, weight-width gate, shader registry |
| `src/backend/xefg/` | XeSS-FG limits, models/routes, handles, engine policy, generated descriptor tables |
| `src/backend/diag/` | Frame timing assembler/report, capture contracts, debug HUD, markers, probes, crash records |
| `src/pack/` | Strict readers for FG/SR/RR/XeSS packs and kernel sets |
| `generated/metadata/` | Deterministically extracted manifests, indexes, catalogs and summary |
| `scripts/` | Proxy/table generators, metadata extractor, fidelity verifier, MSVC-wine build scripts |
| `tests/` | Native C++20 tests, Python format/extractor/fidelity tests, synthetic fixtures, golden surface |

## Verification

Portable tests (Linux, C++20 + CMake + Python stdlib):

```bash
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
python3 -m unittest discover -s tests/python -p 'test_*.py'
```

Real Windows MSVC PE build/tests through the local msvc-wine toolchain
(`$HOME/msvc`: MSVC 14.44, Windows SDK 10.0.26100, CUDA 13.5):

```bash
./scripts/build_windows_tests_msvc_wine.sh       # compiles + runs Windows test exe under Wine
./scripts/build_windows_artifacts_msvc_wine.sh   # builds sm86_backend.dll + 6 proxy DLLs
python3 scripts/verify_fidelity.py --root . --release-root .
```

The Windows build compiles all reconstructed C++ translation units (including
Win32 adapters and vendored MIT Detours) into a PE test executable and into the
backend and proxy DLLs. `verify_fidelity.py` checks export surfaces, zero
ordinal imports in built/shipped backend, generated metadata hashes, event
catalog coverage, factory INI equality, and absence of tracked binaries.

## Release tree build

Linux (MSVC via msvc-wine) and Windows (native MSVC) scripts build the backend
and all six target-specific proxy DLLs, then stage a release tree:

```bash
./scripts/build_release_linux.sh /path/to/release
```

```powershell
.\scripts\build_release_windows.ps1 -ReleaseDir C:\path\to\release
```

By default the scripts fetch the current `nvngx_dlssg.dll`, `nvngx_dlss.dll`,
and `nvngx_dlssd.dll` from `NVIDIA/DLSS` `main`. The default tree contains the
proxies, backend, and those three NVIDIA DLLs, with no kernel packs.

Set `ENABLE_KERNELS=1` to build the pinned-runtime release: DLSS-G/SR
310.9.16.0, Ray Reconstruction 310.9.0.0, and the four kernel packs copied from
the local `dlssg_sm86/` checkout (override the source directory with
`KERNELS_SOURCE`):

```bash
ENABLE_KERNELS=1 ./scripts/build_release_linux.sh /path/to/release
```

```powershell
$env:ENABLE_KERNELS = "1"
.\scripts\build_release_windows.ps1 -ReleaseDir C:\path\to\release
```

Both modes update `<release_dir>/dlssg_sm86.dll`, the six proxies under
`<release_dir>/proxies/`, the backend, and the three `nvngx_*` DLLs. Downloads
are verified (SHA-256 for the pinned archives; PE `MZ` validation for the live
NVIDIA DLLs), and pinned archives are cached under `out/nvngx-cache/`.

See `docs/reconstructed/FIDELITY.md` for the latest static report,
`docs/reconstructed/PORTABILITY.md` for live 007 First Light verification
evidence and residual gaps, and `docs/reconstructed/EVIDENCE.md` for the
CuModule bridge / backend-route root-cause notes.

## License

The reconstructed source follows the release's MIT license (`LICENSE.md`).
Vendored Microsoft Detours is MIT (`third_party/Detours/LICENSE.md`). The
CuModule policy/PTX-retarget helpers are adapted from OptiScaler PR #45 /
dlssg-open (MIT, `third_party/dlssg-open/LICENSE.md`). Bundled NVIDIA/Intel
binaries and kernel payloads remain under their respective terms
(`THIRD_PARTY_NOTICES.txt`) and are not part of this source tree.
