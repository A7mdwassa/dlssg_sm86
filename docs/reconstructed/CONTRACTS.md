# Recovered Behavioral Contracts

These are the invariants reconstructed from the binaries and shipped docs. They
are implemented in `src/common/`, `src/proxy/`, `src/backend/`, and pinned by
the native/Python tests.

## Loader/backend ABI

- `ModOptions` (80 bytes): `size=80, abi=1`, loaded original runtime module
  handle (backend hashes its image to identify the 310.9.x build), route flags, log path,
  nested tuning struct (44 bytes: max generated frames default 3, log level 2,
  file=1, evaluateEvery=120, markers 8/8/scale 3). Binary evidence:
  `version.dll` `sub_1800136F0`/`sub_180037800`; backend `DlssgMod_Install` at
  RVA `0x5d5a0`.
- `ModBackendInfo` (72 bytes): `size=72, abi=1`, max generated frames 5, backend
  id `dlssg-310.9.16-d3d12-sm86`, runtime SHA-256 `cadee1aa…bea72`, runtime
  version (`pending` before install), kernel-pack found/outcome + three strings.
  Binary evidence: `DlssgMod_GetInfo` RVA `0x5d480`.
- `SM86BridgeStats`: size 104 (`0x68`), append-only; `realCopiesSkipped` at
  offset 88 is retired and always zero.

## Proxy / INI / runtime selection

- Six proxies are one source compiled under `version`, `winmm`, `dbghelp`,
  `dinput8`, `dxgi`, `d3d12`; the first loaded is active, later ones are
  `standby`. Forwarders preserve names+ordinals.
- Existing-module checks in `prepareLoadRequest` use pure
  `GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, ...)` (not
  `GetModuleHandleW`) so OptiScaler's lazy `LoadLibraryW` `GetModuleHandleW`
  hook cannot recurse with this proxy's `LoadLibrary` hook.
- INI values are strict: out-of-range/invalid values emit
  `configuration_invalid` and disable the owning feature group, never clamp.
  `[FrameGeneration] Engine` selects DLSS (6X cap) or XeSS (4X cap, `>3` refused
  as `max_generated_frames_unsupported`). Removed keys are not read.
- Effective SR keys in the binary include `Auto-INT8`, `Auto-PERF` and per-tier
  `Tier*` overrides despite older prose claiming removal (binary + `version.dll` strings are
  authoritative).
- Runtime selection (`Bundled`/`External`/`Pinned`) enforces the backend's
  runtime SHA-256; failures refuse the `nvngx_dlssg.dll` load rather than
  handing back the game's runtime. Relative paths resolve against the proxy
  directory.
- Architecture spoof: only Turing `0x160`/Ampere `0x170` are rewritten (Auto:
  Turing→Blackwell `0x1b0`, Ampere→Ada `0x190`). Exclusions: `_nvngx.dll`,
  `nvngx_*`, `nvapi*`, `sm86_backend.dll`, `\DriverStore\FileRepository\`,
  NGX model store except `models\sl_*`, and `.bin` modules outside
  `models\sl_*`. Early kernel32-only peek decides the process policy; parsed
  mismatch only logs `spoof_policy_mismatch`. Automatic records stay silent on
  non-Turing hardware. The `nvapi_QueryInterface` hook is installed with
  Detours on the resolved export function (no executable-padding trampoline),
  and `NvAPI_GPU_GetArchInfo` is interface ID `0xD8265D24` (matching the
  shipped `version.dll`).

## Backend option routes

- The compiled `sm86_backend.dll` consumes exact wire structs for its
  optimized routes: `ImageApproxOptions` (24 B), `DetailRestoreOptions` (36 B),
  `SrTiersOptions` (32 B), `SrOptions` (56 B, abi 2), `RrOptions` (48 B, abi 2),
  `XefgOptions` (32 B, abi 1), and `FeatureInstallOptions` (80 B, abi 1).
  Builders live in `src/proxy/backend_options.h` and are pinned by native tests.
- FG route flags include optimized tier/image-patch/image-approx bits, fusion
  mask, Catmull-Rom warp bit, and preset pins: A=`0x02000000` (bit 25),
  B=`0x04000000` (bit 26), C=`0x06000000` (bits 25+26). The shipped factory-A
  flags are `0x0200004c` (base + optimized + preset A).
- Proxy passes SR `KernelSet`/tier overrides, RR `KernelSet`, XeSS flow/hudless/
  mode options and the reused backend install options, then installs each
  feature route only after the backend handshake/runtime SHA check succeeds.

## NVAPI D3D12 CuModule bridge (Linux / vkd3d-proton)

- Stock dxvk-nvapi does not implement NVIDIA's D3D12 CuModule interfaces, so
  DLSS-G 310.9 falls back to `CreateCubinComputeShaderExV2` which fails under
  vkd3d-proton with `0xBAD00002` / `vr -3`. The proxy intercepts the NVAPI
  interface IDs `CreateCuModule` `0xAD1A677D`, `CreateCuFunction` `0xE2436E22`,
  `LaunchCuKernelChain` `0x24973538`, `LaunchCuKernelChainEx` `0x846A9BF0`,
  `DestroyCuModule` `0x41C65285`, `DestroyCuFunction` `0xDF295EA6` when
  Wine/Proton is detected and the real function is null.
- The bridge implements them over vkd3d-proton `ID3D12DeviceExt`
  (`VK_NVX_binary_import` / `CreateCubinComputeShaderWithName`) and
  `ID3D12GraphicsCommandListExt1::LaunchCubinShaderEx`. Null-pointer capability
  probes return `NVAPI_INVALID_POINTER` (-14), matching the real driver and
  keeping the runtime on the CuModule path.
- Cubin fallback wrappers (`CreateCubinComputeShaderWithName`, `Ex`, `ExV2`,
  `DestroyCubinComputeShader`) retarget CUDA fatbin PTX `.target sm_NN` and
  substitute matching raw ELF cubin twins from loaded `nvngx_dlssg.dll` /
  `nvngx_dlss.dll` for Turing/Ampere (override via
  `DXVK_NVAPI_CUBIN_RETARGET_SM`).
- Live 007 First Light test: bridge log `target_sm:86`, feature 11
  `CreateFeature` `status:"0x1"` / `succeeded:true`, 65 CU functions with
  status 0, 64 chain launches with status 0, evaluate
  `failed_launches_total:0`.
- `[DLSSG] LinuxCuModuleBridge` (`auto`/true default, false turns off both the
  CuModule functions and the Cubin retarget wrapper) makes the bridge
  switchable for OptiScaler's own bridge or one-to-one baseline comparisons.
  `DXVK_NVAPI_CUBIN_RETARGET_SM=0` disables only the retarget wrapper.

## Kernel selection / routing

- Family: SM75→sm75, SM86→sm86, all other SM→sm86-family PTX.
  `KernelImage=Auto` prefers cubin when physical SM equals target and pack has
  cubins; `PTX` always PTX; explicit `Cubin` never falls back to PTX and refuses
  RTX40/50 with `no_sm89_sm120_cubin` or missing pack cubin with
  `pack_has_no_cubin`; `Original` replaces no kernels and conflicts with
  explicit PTX/Cubin. Driver floor is R580 / CUDA 13.0 (`13000`).
- RTX40/50 route: RTX name and SM 89/120; PTX unless Original. RTX40 Original
  with `MaxGeneratedFrames>1` is refused with
  `max_generated_frames_unsupported:runtime_kernels`.
- A selected project route never falls back to runtime kernels when the pack is
  missing/rejected (`fg_kernels_unavailable` / `fg_feature_refused`).
- Handle registry resets the meaning of every handle on bind; stale variants
  from recycled handles are never selected; row-level RVA checks are enforced.

## Runtime profiles (310.9.x)

Both 216-byte table entries are byte-exact from backend `.rdata` RVAs
`0x20AE40` (310.9.1) and `0x20AF18` (310.9.16). Known fields include
`populate` (`0x166d0` / `0x165d0`), `hookMinimum` (`0x13fc0` / `0x13eb0`),
`uirParam` (`0x342b0` / `0x33e80`), `presetSelect` (`0x344f0` / `0x340e0`),
`getSM` (`0x1b7d0` / `0x1b6c0`), DRS limit key `0x104C9A99`, and max frames 5.

## SR / RR / XeSS

- SR modes: Off, Auto-INT8, Auto-PERF, M/L-INT8, M/L-PERF, M/L-FP16; per-tier
  overrides Auto/Native/Off/M/L-INT8/M/L-PERF/M/L-FP16. Smart auto accelerates
  only Performance (M) and UltraPerformance (L), leaving upper tiers Native.
  Precision (`*-INT8`) and Performance (`*-PERF`) families cannot mix
  (`mixed_int8_and_perf_tiers`).
- SR gate requires RTX name, SM75/86, CUDA + driver floor, valid pack with a
  set for the device. LDR tone-mapped input is declined by design (`mvlo_ldr`)
  while the preset is still pinned. Vulkan refuses auxiliary rewrites.
  `KernelSetSM` override forces PTX, waives width binding, and refuses when the
  pack has no such set (`kernel_set_override_missing`).
- RR: Off/Mixed/Performance; Mixed selects `rr2`, Performance selects
  `rr2_perf`; 16 launches, 2 native encoders, 14 replaced; `Observe>0` replaces
  nothing; full INT8 set without `native_launches` refused; gate failure
  forwards the game's own snippet; preset F requires driver R580.
- XeSS-FG: `MaxGeneratedFrames==1`→model18 (2X), 2/3/0→model15 (2X–4X), >3
  refused, no fallback to DLSS. Accepted backbuffer formats: RGBA8/BGRA8/R10G10B10A2
  UNORM or TYPELESS. `UseHudless=Auto/0` interpolates the full frame; `1` is
  strict HUD-less. Synthetic handles stay below OptiScaler's 1,000,000 limit.
  Blackwell uses `.bw` for INT8 tensor-core kernels where present (21 images in
  model18, 9 own images in model15), shared PTX otherwise.

## Diagnostics

- Frame timing assembler: SR before an FG group attaches to that group; an SR
  arriving inside an open group belongs to the next real frame; missing
  MultiFrameIndex=1 groups are `orphan`; missing/lost stamps flag `x:sr`/`x:fg`;
  clean exit writes `# end`.
- HUD latches text/widths once per real-frame group; row 1 format
  `DL  1.7MS [RL] [G1]...`; hotkey press arms an official/accelerated toggle that
  applies at the next frame boundary.
- Capture start modes: 0 immediate, 1 Reset or newly created feature, 2 newly
  created feature only; key gate plus 3-minute timeout. CaptureSR defaults:
  Insert key, one burst per key, 8 GiB default cap when unlimited bursts without
  explicit cap, StartOnCreate disabled for stride!=1 or bursts!=1.
- Numeric getter/pointer alias answers are demoted to opaque, non-reproducible.
- Crash record maps Windows exception codes and module roles to `fg_gate_crash`
  JSON, `ours` true only for backend/proxy.
