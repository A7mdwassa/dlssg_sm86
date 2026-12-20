# Troubleshooting and Diagnostics

Use this page for build failures, release-tree problems, and game/runtime
diagnostics. Configuration defaults live in
[`config/dlssg_sm86.ini`](../config/dlssg_sm86.ini); the documentation map is
[`README.md`](README.md).

## 1. Logs and where to look

Default runtime log:

```text
<game exe dir>/dlssg_sm86/logs/dlssg_sm86.log
```

- Set `[Logging] Level=2` (or `3` for trace) temporarily while diagnosing.
- Check the `configuration` record for parsed settings, runtime mode, warnings,
  invalid keys, and `proxies: {active, standby}`.
- Check `runtime_redirect`, `backend_loaded`, `backend_install`, `fg_gate_*`,
  `kernel_pack*`, `sr_*`, `rr_*`, `xefg_*`, and `nvapi_cu_bridge` records.
- Log rotation/large logs: a healthy DLSS-G session should stay small. The
  OptiScaler Linux RSYNC spam throttle is in the OptiScaler tree, not this repo;
  if logs grow rapidly check which component is emitting the repeated lines.

Common event meanings:

| Event / field | Meaning / action |
|---|---|
| `runtime_redirect` | Active proxy intercepted an NVIDIA DLL request. Contains selected source/runtime path/hash. |
| `configuration_invalid` | A key had an invalid value; the owning feature group is disabled (strict validation, no clamping). Fix the INI key. |
| `configuration_warning` | Unknown/obsolete/renamed key or ignored setting; inspect warning fields. |
| `proxy_multiple` / `proxies.standby` | More than one project proxy loaded in the process. Keep only one proxy beside the game EXE. |
| `bundled_runtime_unavailable` | Bundled runtime missing, unreadable, or SHA-256 mismatch for the selected runtime model. |
| `external_runtime_rejected` | External/Pinned path runtime failed hash validation. |
| `backend_loaded` / `backend_unusable` | Backend DLL load/handshake status and load error. |
| `kernel_pack_missing` / `kernel_pack_rejected` | Kernel pack absent or invalid; `reason` identifies manifest/model/schema/resource/size error. |
| `fg_gate_create_feature` / `fg_gate_summary` | Frame-generation feature creation status and counts (`status:"0x1"` = success). |
| `nvapi_cu_bridge` | Proton/vkd3d-proton NVAPI CuModule bridge active and target SM. |
| `cu_function_create` / `cu_chain_launch` | Runtime CUDA module/launch calls bridged through vkd3d-proton; status `0` = success. |
| `sr_gate` / `rr_gate` / `xefg_*` | SR/RR/XeSS device gates, route selection, refusals, and summaries. |

## 2. Release script / runtime mismatch

### Symptom

Game logs `bundled_runtime_unavailable` or runtime hash mismatch after using
the default release script.

### Cause and fix

Default release mode downloads the latest `nvngx_*` DLLs from NVIDIA/DLSS
`main` and intentionally includes no kernel packs. The proxy/backend gates
expect specific release-compatible hashes (`cadee1aa…` DLSS-G 310.9.16.0,
`858ccff9…` SR 310.9.16.0, `8be37e0d…` RR 310.9.0.0). NVIDIA `main` can change
without notice and may produce a different binary hash/version.

For a complete compatible tree with local kernel packs, rebuild with:

```bash
ENABLE_KERNELS=1 KERNELS_SOURCE=/path/to/dlssg_sm86 \
  ./scripts/build_release_linux.sh /path/to/release-pinned
```

```powershell
$env:ENABLE_KERNELS = "1"
.\scripts\build_release_windows.ps1 -ReleaseDir C:\path\to\release-pinned
```

Then verify the exact hashes listed in [`BUILDING.md`](BUILDING.md#54-pinned-mode-enable_kernels1).

### Missing kernel packs

`ENABLE_KERNELS=1` expects the four kernel-pack files under
`$KERNELS_SOURCE` (default `<repo>/dlssg_sm86/`):

```text
kernels/fg_kernels.dll
sr/sr_kernels.dll
rr/rr_kernels.dll
xefg/xefg_kernels.dll
```

The script fails early with SHA-256 mismatch/not found if those files are
missing or belong to a different release. They are local gitignored binary
assets and are never committed.

### Default mode intentionally removes stale kernel outputs

If you run default mode into a directory previously built with
`ENABLE_KERNELS=1`, the scripts delete the four managed kernel files so the
result matches the selected mode. Other files/config are preserved.

## 3. Game/runtime: proxy or DLSS not active

1. Confirm exactly one project proxy is loaded beside the game EXE:
   - root `dlssg_sm86.dll` for OptiScaler sideload/loader scenarios, or
   - one of `proxies/{version,winmm,dbghelp,dinput8,dxgi,d3d12}.dll` for normal
     system-DLL proxy loading.
2. Check the release tree contains the corresponding `dlssg_sm86\` directory
   beside the proxy (or beside the game EXE when using a subdirectory `.asi`).
3. Set `[Logging] Level=2` and restart the game (INI is read at startup).
4. If the log has no lines for the game EXE, the game does not load that proxy
   name. Exit the game, remove the current proxy DLL, and try the next filename
   in this order: `version` → `winmm` → `dbghelp` → `dinput8` → `dxgi` →
   `d3d12`. Never place two project proxies together; `dxgi`/`d3d12` are
   last-resort render-path proxies.
5. Confirm the proxy is not a naive rename of the wrong target binary. Each
   proxy target under `proxies/` is compiled with its own export table. The root
   `dlssg_sm86.dll` is the version-target proxy staged under the sideload name.

### `load_error: 182` / `ERROR_INVALID_ORDINAL` or opti-scaler `No DLSSG Support`

This was a build/link bug in older releases where proxy import libraries shadowed
system `d3d12.lib`/`dxgi.lib` and caused ordinal imports. In this tree,

- release scripts build all proxy targets in isolated work directories and link
  with explicit objects;
- `verify_fidelity.py` and Python tests assert zero ordinal imports in built and
  shipped DLLs;
- `scripts/build_windows_artifacts_msvc_wine.sh` builds outputs under
  `build-win/` and never uses proxy `.lib` files as system libraries.

If rebuilding manually, make sure you use the supplied scripts and check:
`python3 scripts/verify_fidelity.py --root . --release-root .`.

### Proxy LoadLibrary re-entry / Streamline or OptiScaler stack overflow

Seen as `slInit` error `24` / `STATUS_STACK_OVERFLOW` (`0xC00000FD`) with
repeated `hookedLoadLibraryW` → `GetModuleHandleW("nvngx_dlssg.dll")` →
`LoadLibraryW` frames. The proxy must use
`GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, ...)` for its
existing-module checks in `src/proxy/loader.cpp`. A regression test,
`proxy_windows_loadlibrary_hook_does_not_reenter_getmodulehandlew`, hangs on the
old behavior and passes on the fix.

### Proton / vkd3d-proton: feature create `0xBAD00002`

Stock dxvk-nvapi lacks NVIDIA D3D12 CuModule interfaces. Check the log for:

```text
nvapi_cu_bridge ... bridge:"vkd3d-proton_cumodule" target_sm:86
```

If absent, verify the rebuilt proxy includes `src/proxy/loader/nvapi_cu_bridge.cpp`
and Detours hook of resolved `nvapi_QueryInterface`; run
`tests/native/nvapi_cu_bridge_test.cpp` and Windows PE tests. Ensure Proton
environment allows NVAPI/NVCUDA as required by your setup. Live validation is
recorded in [`reconstructed/PORTABILITY.md`](reconstructed/PORTABILITY.md).

To disable the proxy's own bridge (for example to let OptiScaler's
`NvApiCuModuleBridge` handle the calls or to compare against the original
0.4.3-bugfix2 behavior), set `[DLSSG] LinuxCuModuleBridge=false` in
`dlssg_sm86.ini`. When OptiScaler loads this proxy, its companion INI writes
`LinuxCuModuleBridge=false` by default so OptiScaler's verified
`NvApiCuModuleBridge` is the active path; the standalone factory INI keeps
`auto` (on). `auto`/`true`/`1` keep the bridge on; with `false`/`0` both the
CuModule functions and the Cubin retarget wrapper resolve to plain dxvk-nvapi
results. `DXVK_NVAPI_CUBIN_RETARGET_SM=0` disables only the Cubin retarget
wrapper while keeping the CuModule bridge.

## 4. Build troubleshooting

### `msvc-wine` cl wrapper not found

Linux tests/artifact/release scripts look in `$HOME/msvc/bin/x64/cl` by default.
Set `MSVC_ROOT` to the directory containing your wrapper tree:

```bash
MSVC_ROOT=/path/to/msvc ./scripts/build_windows_artifacts_msvc_wine.sh
```

Ensure `msvcenv.sh`, `cl`, `ml64`, `link` exist/executable and that the Windows
SDK/Detours include paths expected by `msvcenv.sh` are available.

### `cl.exe not found` on Windows

The Windows release script first checks `PATH`, then queries `vswhere.exe` for
an installation with `Microsoft.VisualStudio.Component.VC.Tools.x86.x64` and
imports `VC\Auxiliary\Build\vcvars64.bat`. If it still fails:

- install the "Desktop development with C++" workload and Windows SDK;
- run from a Visual Studio **Developer PowerShell** or **x64 Native Tools
  Command Prompt**;
- verify `where.exe cl`, `where.exe ml64`, and `where.exe link` succeed.

### PowerShell script rejected in a restricted environment

The scripts use standard PowerShell 5.1+ features (`Get-FileHash`,
`Expand-Archive`, `Invoke-WebRequest`). If execution policy blocks local scripts:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\build_release_windows.ps1 -ReleaseDir C:\release
```

### `curl`/`unzip`/`sha256sum` missing on Linux

The Linux release script needs these standard CLI tools. Install them with your
distribution package manager. For downloads, the script uses DLSS Swapper ZIP
mirrors only in `ENABLE_KERNELS=1`; default mode downloads raw NVIDIA/DLSS
`main` DLLs directly. Both modes verify before staging.

### Empty/incorrect release output

Check that the script completed without errors and that the expected files exist.
In pinned mode verify the four kernel packs and three pinned runtime DLLs
against the hash table in [`BUILDING.md`](BUILDING.md). See
[`reconstructed/PORTABILITY.md`](reconstructed/PORTABILITY.md) for verification
status.

## 5. Kernel pack and route issues

Common pack rejection reasons logged in `kernel_pack_rejected` / pack readers:
`missing_resource`, `manifest_missing`, `manifest_parse`, `tool`, `schema`,
`fusion_abi`, `model`, `structure`, `detail_constants`, `resource_size`,
`index`, `set`, `device_sms`, `unmappable`, path traversal/backslash/drive
paths, duplicate names, digest mismatches.

Checks:

- Use a matching pack version for the selected model (default `310.9.16`
  `fg_kernels.dll`; `310.9` model expects its own pack).
- Keep SR/RR/XeSS pack DLLs and their paired NVIDIA snippet DLLs intact.
- Do not mix packs from another release; whole-pack validation rejects on first
  mismatch rather than partially loading.
- Run `python3 scripts/extract_release_metadata.py` or `verify_fidelity.py` to
  validate resource hashes against extracted metadata.

Golden rules and reason codes live in
[`reconstructed/CONTRACTS.md`](reconstructed/CONTRACTS.md) and
[`reconstructed/PACK_FORMATS.md`](reconstructed/PACK_FORMATS.md).

## 6. Diagnostic capture / frame timing

- `[Debug] DebugHud=1` enables the two-line in-game HUD; add
  `[Debug] ToggleOfficialKey=F9` (or another key) to compare official FP16 vs
  accelerated modes without restarting.
- `[Logging] FrameTiming=1` writes per-real-frame timing records to
  `<log dir>/frame_timing.txt`; summarize with:

```bash
python3 scripts/perf/frame_timing_report.py <frame_timing.txt>
```

- Capture controls (`[Debug] Capture*`, capture start modes, key gates/timeouts)
  follow the contracts in `reconstructed/CONTRACTS.md` and the capture option
  tests. Capture options that alias pointers are intentionally demoted to
  non-reproducible/opaque.

## 7. When reporting an issue

Include:

1. Release/build commit hash and whether `ENABLE_KERNELS=1` was used.
2. Hash/size of `dlssg_sm86.dll`, proxy target filename, backend, runtime DLLs,
   and kernel packs in the folder.
3. Game executable, GPU, driver, OS, and Proton/Wine version.
4. Relevant `dlssg_sm86.log` lines (`configuration`, `runtime_redirect`,
   `backend_*`, `kernel_pack*`, `fg_gate_*`, `nvapi_cu_bridge`, errors) and
   whether the run ended with a clean `fg_gate_exit`/summary.
5. Whether the same configuration works with the original release binary vs
   reconstructed build, without including proprietary DLLs in the report.
