# Portability and Verification Status

## Verified on this host

- **Linux native (GCC 16, C++20, `-Wall -Wextra -Wpedantic -Werror`)**:
  `sm86_tests` passes **102/102** and the Python unittest suite passes **34/34**
  through `ctest --test-dir build --output-on-failure`.
- **Windows x64 native PE via msvc-wine (MSVC 19.44.35230 / Windows SDK
  10.0.26100.0 / CUDA 13.5 wrappers)**:
  - `scripts/build_windows_tests_msvc_wine.sh` compiles every reconstructed
    source file (including `loader.cpp` Win32 body, `nvapi_cu_bridge.cpp`, and
    vendored Detours), links `build-win/sm86_tests_win.exe`, and runs it under
    Wine. Current result: **105 passed, 0 failed** (including the proxy
    LoadLibrary hook re-entry regression test).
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
- **Release tree builders (`scripts/build_release_linux.sh`)**:
  - Default mode (latest NVIDIA/DLSS `main` DLLs, no kernels) was run into a
    fresh output directory; output contained `dlssg_sm86.dll`, backend, six
    target-specific proxies, and the three upstream `nvngx_*` DLLs, with no
    `*_kernels.dll` files.
  - `ENABLE_KERNELS=1` mode was run into a fresh output directory; all four
    local kernel packs and the pinned runtime DLLs passed SHA-256 verification
    and matched the v0.4.3-bugfix2 release identities. Re-running default mode
    over a pinned tree leaves the managed kernel outputs absent.
  - `scripts/build_release_windows.ps1` parsed cleanly with the PowerShell
    parser; native Windows execution was not available on this Linux host.
- **Live game run (2026-12-16)**: 007 First Light `Retail/007FirstLight.exe`
  launched through Heroic (`sideload`, Proton-Wineland Latest,
  `PROTON_ENABLE_NVAPI=1`, `PROTON_NVIDIA_NVCUDA=1`, RTX 3060, driver 620.85)
  using the fixed proxy (`build-win/proxies/version.dll`), genuine
  `dlssg_sm86/backend/sm86_backend.dll` (SHA-256 `2e73ff16…72fdb`), genuine
  kernel packs/runtime, and `[DLSSG] Optimized=1 Mode=Performance Preset=A`,
  `[SuperResolution] Mode=Auto-PERF`, `[RayReconstruction] Mode=Performance`.
  Observed in `dlssg_sm86/logs/dlssg_sm86.log`:
  - `nvapi_cu_bridge`: `bridge:"vkd3d-proton_cumodule"`, `target_sm:86`.
  - `fg_gate_create_feature` feature 1 -> `status:"0x1"`, feature 11 ->
    `status:"0x1"`, `succeeded:true` (no `0xbad00002` refusal).
  - `fg_gate_summary`: `create_calls:2`, `create_failures:0`,
    `last_create_status:"0x1"`, `hooks_installed:true`.
  - 65 `cu_function_create` events with `status:0`; 64 `cu_chain_launch`
    events with `status:0`; evaluate samples reached `feature_sequence:4320`
    with `failed_launches_total:0`.
  - Backend installs: FG `status:0` with `route_flags:33554508` (`0x0200004c`),
    optimized tier 1 exact, kernel pack 71/71 matched; SR `status:0`
    (`Auto-PERF`); RR `status:0` (`Performance`, `rr2_perf`).

- **Live Assetto Corsa + OptiScaler run (2026-12-18/19, CachyOS, RTX 3060,
  driver 620.85.02, Proton wineland-11.0-20261202, DXVK + vkd3d-proton
  Dx11wDx12 bridge)**: rebuilt proxy (`dlssg_sm86.dll` with the
  `GetModuleHandleExW` re-entry fix) paired with the genuine
  `dlssg_sm86/backend/sm86_backend.dll` (`2e73ff16…72fdb`), genuine kernel
  packs and pinned runtime:
  - Streamline `slInit` succeeded after the proxy fix; `NVSDK_NGX_D3D11_Init_ProjectID`
    routed through `NGXProxy` with result `1`, backend installed (`status:0`),
    feature 11 created (`status:"0x1"`, `multi_frame_count_max:4`), DLSS-G
    interpolation enabled (`mode=eOn`, `numFramesToGenerate=3`).
  - Live FPS overlay showed `DXVK w/Dx12 | FPS: 145.0/36.3, 6.98 ms (DLSSG x4)
    | DLSS -> DLSS 310.9.16 w/Dx12`.
  - `DLSSG_Dx12::Dispatch Result: Ok` repeated across frames; menu opened with
    Insert and showed `Input: DLSS` and `DLSS 310.9.16 w/Dx12`; closing the menu
    re-enabled DLSS-G (`DLSS-G interpolation state changed from disabled to
    enabled`). The menu's temporary DLSS-G disable while visible is intentional
    OptiScaler interlock behavior.
  - Linux RSYNC `setDynamicMFGParams failed` log lines were capped at 5 for the
    whole run (down from >50k lines before the OptiScaler-side throttle).
  - Full Assetto Corsa stacking also required OptiScaler-side overlay fixes
    (queue-family recording for vkd3d-proton and DLSS-G render-delay transition),
    documented in the OptiScaler repository, not in this tree.

## Not exhaustively verified

The live run covers DLSS Frame Generation with the configured optimized route
in this one title; the following remain contract/syntax tested or only partly
exercised live:

- Other games/GPUs, native Windows (non-Wine) execution, and other driver
  versions. The native Windows release script was syntax-validated only on this
  host.
- The reconstructed backend built from `src/backend/` exposes the full ABI and
  validation/routing contracts but fails closed for GPU hook installation; live
  runs used the genuine shipped backend binary together with rebuilt proxy code.
- Default release mode stages current NVIDIA/DLSS `main` DLLs; if upstream hashes
  differ from the pinned backend runtime identities, the runtime hash gate will
  reject them. Use `ENABLE_KERNELS=1` for the pinned compatible stack.
- Stock/default route fallback kernels and custom `DXVK_NVAPI_CUBIN_RETARGET_SM`
  overrides (the live test's backend supplied sm86 cubins, though the bridge
  reached `target_sm:86`).
- Full SR/RR/XeSS-FG output fidelity on all presets/tiers, D3D12 capture
  readbacks, fence tracking, HUD/marker pixel output, frame-timing GPU
  timestamps, and crash-filter/WER behavior.
- Packaging/signing with a real certificate and unmodified NVIDIA runtimes.
- Detours hooks in other host processes; the live run exercised the
  `nvapi_QueryInterface` hook, the CuModule bridge, and LoadLibrary hooks
  successfully.

