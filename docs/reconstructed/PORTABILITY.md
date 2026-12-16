# Portability and Verification Status

## Verified on this host

- **Linux native (GCC 16, C++20, `-Wall -Wextra -Wpedantic -Werror`)**: all
  portable logic and native tests compile and pass under CTest; Python unittest
  suite (28 tests) passes.
- **Windows x64 native PE via msvc-wine (MSVC 19.44.35230 / Windows SDK
  10.0.26100.0 / CUDA 13.5 wrappers)**:
  - `scripts/build_windows_tests_msvc_wine.sh` compiles every reconstructed
    source file (including `loader.cpp` Win32 body and vendored Detours), links
    `build-win/sm86_tests_win.exe`, and runs it under Wine. Current result:
    **95 passed, 0 failed**.
  - `scripts/build_windows_artifacts_msvc_wine.sh` builds
    `build-win/backend/sm86_backend.dll` (22 exports, zero ordinal imports) and
    all six proxy DLLs (`version`, `winmm`, `dbghelp`, `dinput8`, `dxgi`,
    `d3d12`); built proxies contain every export of the shipped PE tables and
    zero ordinal imports.
- **Static fidelity (`scripts/verify_fidelity.py`)**: 29/29 checks pass —
  proxy export surfaces, proxy forward-table regeneration, backend export
  surface, zero ordinal imports (shipped backend, built backend, built proxies),
  metadata hashes, XeSS generated tables, factory INI, 81 event strings, and no
  tracked binaries. Report: `FIDELITY.md`.

## Not runtime-verified here

This host has no D3D12 game or RTX GPU execution path for the mod. The following
remain source-complete/contract-tested but not exercised live:

- Live NGX-core detours (`CreateFeature`/`EvaluateFeature`/requirements),
  deferred `LoadLibrary` hooking of `nvngx_dlssg.dll` / `_nvngx.dll`, and real
  CUDA/NVAPI device selection.
- Actual GPU kernel submission/replacement/fusion, image patches, SR/RR snippet
  runtime paths, XeSS-FG CUDA/DXIL graph execution, and weight buffer binding
  widths against a real runtime DLL image.
- D3D12 capture readbacks, fence tracking, HUD/marker pixel output, frame
  timing GPU timestamp queries, and crash-filter/WER behavior.
- Packaging/signing with a real certificate and unmodified NVIDIA runtimes.
- Detours is real upstream source linked into the Windows artifacts; hooks were
  compile/link verified, not run against a game process.

The Windows `DlssgMod_Install` adapter currently fails closed after ABI
validation because hardware detection/hook installation is not executed on the
GPU-less verification host; all install/routing rules are exercised through
`decideInstall`, `FgGate`, SR/RR/XeSS route tests and the backend option
exports.
