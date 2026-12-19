# Development and Architecture Guide

This guide explains how the reconstructed tree is organized, how data moves
through the proxy/backend contracts, and how to make safe changes. It complements
[`reconstructed/CONTRACTS.md`](reconstructed/CONTRACTS.md) (exact invariants) and
[`ARCHITECTURE.md`](ARCHITECTURE.md) (deep original behavior notes).

## 1. Reconstruction scope and boundaries

The repository reconstructs the project-authored behavior of the v0.4.3-bugfix2
release in portable C++20 plus Windows-specific adapters:

- **Recovered and implemented here:** proxy export/forwarding surfaces, loader
  hooks and role election, strict INI parsing/validation, runtime-request
  classification and SHA-256 gates, architecture-spoof policy, NVAPI D3D12
  CuModule bridge policy/ELF/PTX helpers, wire-option builders, pack/resource
  readers, kernel/image selection rules, NGX gate/parameter-store logic, SR/RR
  route and set-selection logic, XeSS metadata/route tables, diagnostic
  contracts, generated metadata extraction, tests, and release scripts.
- **Windows adapters and static surfaces:** the Windows translation units compile
  and link through MSVC/msvc-wine, and PE export/import surfaces are verified.
  The reconstructed `src/backend/runtimes/310_9_x/backend.cpp` intentionally
  fails closed for GPU hook installation; it exposes the backend handshake and
  route decision/validation contracts. Live GPU results recorded in
  [`reconstructed/PORTABILITY.md`](reconstructed/PORTABILITY.md) used the shipped
  backend binary with the rebuilt proxy.
- **External/opaque assets:** NVIDIA runtime DLLs (`nvngx_dlssg.dll`,
  `nvngx_dlss.dll`, `nvngx_dlssd.dll`), compiled kernel packs
  (`fg_kernels.dll`, `sr_kernels.dll`, `rr_kernels.dll`, `xefg_kernels.dll`),
  neural weights, CUDA/PTX bytecode, and shader bytecode are never committed.
  Metadata/descriptors extracted from them are committed only as hashes,
  manifests, and generated lookup tables.

When documentation and observed binary behavior conflict, the binary evidence and
pinned tests win. Record the source and discrepancy in
[`reconstructed/EVIDENCE.md`](reconstructed/EVIDENCE.md).

## 2. Runtime data flow

```text
Game process
  │ loads one proxy filename (version/winmm/dbghelp/dinput8/dxgi/d3d12)
  ▼
Proxy DLL (src/proxy/loader.cpp + generated/<name>/)
  ├─ resolve forwarded System32 exports, preserve every export name/ordinal
  ├─ process-wide role election: first loaded = active, later = standby
  ├─ patch LoadLibraryA/W/ExA/W via Detours
  ├─ lazy INI parse (strict; invalid key disables its feature group)
  ├─ architecture spoof policy (early kernel32-only peek; delayed records)
  └─ intercept nvngx_dlssg.dll / dlss / dlssd requests
       ├─ choose runtime: Bundled / External / Pinned
       ├─ verify SHA-256 against runtime_identity.h
       ├─ load sm86_backend.dll and call DlssgMod_GetInfo / DlssgMod_Install
       └─ forward options via exact wire structs (backend_options.h)
  ▼
Backend contracts (src/backend/ + src/pack/)
  ├─ runtime profile validation (310.9.16.0 / 310.9.1.0)
  ├─ kernel-pack open/validation and identity routing
  ├─ NGX hooks/parameter store/requirement decisions (fg_gate)
  ├─ SR/RR routes, set selection, weight/shader gates
  ├─ XeSS-FG model/route selection and descriptor tables
  └─ diagnostics: events, frame timing, capture, HUD, crash summaries
```

On Linux/Proton paths where the game runs through vkd3d-proton and dxvk-nvapi,
stock NVAPI lacks NVIDIA's D3D12 CuModule functions. The proxy's NVAPI hook
(`src/proxy/loader/nvapi_cu_bridge*`) provides CuModule function slots over
vkd3d-proton's `ID3D12DeviceExt` / `ID3D12GraphicsCommandListExt1`, retargets
fatbin PTX/cubin twins where appropriate, and returns `NVAPI_INVALID_POINTER` on
null-pointer capability probes so the runtime stays on the expected path.

## 3. Module map

### `src/common/`

Platform-neutral ABI and policy shared by proxy and backend:

| File(s) | Responsibility |
|---|---|
| `mod_api.h`, `bridge.h` | `ModOptions` (80 B), `ModBackendInfo` (72 B), `SM86BridgeStats` (104 B), backend exports and bridge flags |
| `runtime_identity.h` | Known runtime identities/hashes (DLSS-G 310.9.16/310.9, SR 310.9.16, RR 310.9.0) |
| `kernel_selection.h`, `device_sm.h`, `device_class.h`, `frame_limits.h` | SM family decisions, kernel-image selection rules, engine frame caps |
| `sr_options.h`, `rr_options.h`, `sr_gate.h`, `rr_gate.h` | SR/RR option parsing/validation, mode families, device gates |
| `spoof_policy.h` | Architecture spoof policy and exclusion rules |
| `plugin_identity.h`, `json_lite.h` | Plugin identities and minimal JSON support |

### `src/proxy/`

| File(s) | Responsibility |
|---|---|
| `loader.cpp` | Windows loader entry, role election, export forwarding setup, LoadLibrary hooks, INI application, runtime/backend loading, crash-safe exception barriers |
| `ini_parse.h`, `ini_engines.h` | Strict tokenizer/values, engine ceilings, key grouping, diagnostic effects |
| `runtime_request.h` | Recognizes DLSS/DLSS-G/DLSS-D/NGX OTA requests and selects Bundled/External/Pinned/GamesOwn paths |
| `file_hash.{h,cpp}` | Streaming SHA-256 helper with explicit Windows file APIs for loader-lock safety |
| `loader/log.{h,cpp}` | Proxy logging path and JSON-ish event formatting |
| `loader/arch_spoof.{h,cpp}` | Detours hook on `nvapi_QueryInterface`, architecture redirection, exclusions, delayed log queue |
| `loader/nvapi_cu_bridge*` | D3D12 NVAPI CuModule bridge, fatbin retargeting, ELF cubin twin substitution |
| `backend_options.h` | Wire-compatible option struct builders passed to backend exports |
| `generated/<name>/proxy.{h,cpp,asm,def}` | Generated export tables and forwarding stubs for six targets |

Critical proxy safety rules:

- **No dynamic/static initialization dependency** in `src/proxy/loader/**` that
  could run under the loader lock; use constant init or function-local statics.
- Early file reads/logs must use Win32 explicit-path APIs, not throwing
  `std::filesystem`/`std::ifstream` narrow paths.
- `prepareLoadRequest()` must use pure module lookup
  `GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, ...)` for
  existing `nvngx_dlssg.dll` / `nvngx_dlss.dll` / `nvngx_dlssd.dll` checks.
  `GetModuleHandleW` can re-enter OptiScaler's hook which lazily calls
  `LoadLibraryW`, producing unbounded recursion and a stack overflow.
- Do not drop exception barriers around LoadLibrary hooks; a failure must fall
  back to the real loader path rather than unwind through the loader lock.

### `src/pack/`

Strict readers and validators:

- `fg_manifest.h` — FG manifest structure, image/kernel identity, variants,
  patches, approx/detail rows.
- `sr_pack.h` — SR pack resource/index validation and zlib-aware metadata.
- `set_summary.h` — SR/RR gate summaries and pack location logic (DLL/dir).
- `kernel_set.{h,cpp}` — kernel-set parsing and validation across directory and
  pack-DLL layouts.
- `xefg_manifest.h`, `sha256.h`, `util.h` — XeSS manifests, hashing, safe path
  checks.

Validation is whole-pack: any missing resource, wrong schema/tool/model,
duplicate entry, mismatched index, bad digest, path traversal/backslash/drive
path, or resource-size mismatch rejects the pack with a stable reason string.

### `src/backend/`

| Directory | Contents |
|---|---|
| `ngx/` | NGX ABI structs, parameter store conversions/alias demotion, requirements status mapping, `fg_gate.{h,cpp}` observer/refusal state machine |
| `fg/` | `variant_registry.h` handle-recycling guards, `adapter_choice.h`, `jit_cache.{h,cpp}`, identity/asset helpers |
| `runtimes/310_9_x/` | `profile.h` byte-exact 310.9.1/310.9.16 profile tables, `backend_core.h` install decision/routing logic, `backend.cpp` handshake/handlers, `backend_exports.cpp` native export surface |
| `snippet/` | SR/RR shared route/net-profile/set-choice/shader/weight logic; `sr_310_7/` SR route; `rr_310_9/` RR route |
| `xefg/` | XeSS-FG limits/model/routes/engine helpers plus generated `xe_assets.inc`, `xe_cuda.inc`, `xe_graph.inc`, `xefg_dxil_shaders.h` |
| `diag/` | Event catalog, frame timing assembler/core, capture options/contracts, HUD/marker helpers, probes, crash record mapping |
| `generated/` | `pack_metadata.h` generated from `generated/metadata/*.json` |

### `scripts/`

| Script | Purpose |
|---|---|
| `build_windows_tests_msvc_wine.sh` | Compile all portable + Windows translation units into PE test exe and run under Wine |
| `build_windows_artifacts_msvc_wine.sh` | Build `sm86_backend.dll` and six proxies with MSVC wrappers |
| `build_release_linux.sh` | End-to-end Linux release tree builder (`ENABLE_KERNELS` mode switch) |
| `build_release_windows.ps1` | End-to-end Windows release tree builder (`ENABLE_KERNELS` mode switch) |
| `generate_proxy.py` | Parse reference proxy PE exports and generate/check forwarding tables |
| `extract_release_metadata.py` | Parse reference kernel-pack PE resources and generate metadata JSON/header |
| `generate_xefg_tables.py` | Generate XeSS C++ descriptor tables from extracted manifests |
| `verify_fidelity.py` | Static export/import/metadata/event/INI/no-binary verifier |
| `perf/frame_timing_report.py` | Parse frame-timing logs into summaries |

## 4. Key invariants to protect

Read [`reconstructed/CONTRACTS.md`](reconstructed/CONTRACTS.md) for the full
list. The most commonly touched areas are:

- **Struct ABI:** `ModOptions` 80 B / ABI 1; `ModBackendInfo` 72 B / ABI 1;
  `SM86BridgeStats` 104 B; option wire structs have exact sizes and ABIs tested
  in `tests/native/common_abi_test.cpp` and `backend_options_test.cpp`.
- **Strict INI:** invalid/out-of-range keys produce `configuration_invalid` and
  disable the owning feature group; never clamp silently. Removed keys are not
  read. Binary truth includes `Auto-INT8`, `Auto-PERF`, and per-tier `Tier*`
  overrides even where older prose says otherwise.
- **Runtime selection:** backend runtime SHA must match the selected model;
  `Bundled`/`External`/`Pinned` failures refuse the runtime load instead of
  falling back to the game's NVIDIA DLL.
- **Proxy exports:** six proxy targets preserve all system DLL export names and
  ordinals plus `DlssgProxy_Name` / `DlssgProxy_Role`; regenerate, never
  hand-edit. Built/shipped DLLs must have zero ordinal imports.
- **Spoof policy:** early kernel32-only peek decides process policy; parsed
  mismatch logs only. Exclusions cover NVIDIA components and model stores per
  `openspec`/source tests.
- **NVAPI bridge:** interface IDs and target SM mapping are pinned; capability
  null-pointer probes return `NVAPI_INVALID_POINTER`; fatbin/cubin twin rules are
  tested in `nvapi_cu_bridge_test.cpp`.
- **Kernel routes:** selected project routes never fall back to runtime kernels
  if pack is missing/rejected; handle recycling resets variant state; RTX 40
  Original multi-frame refusal, SR/RR/XeSS gates and formats match contracts.
- **Diagnostics:** 81 event strings in `diag_events.h` must remain present in the
  reference backend/proxy catalogs; crash mapping and HUD/frame-timing formats
  are pinned.

## 5. Generated files and regeneration

Do not edit these by hand:

- `src/proxy/generated/<name>/{proxy.h,proxy.cpp,proxy.asm,proxy.def}` —
  regenerate with `python3 scripts/generate_proxy.py --release-root . --update`
  using reference DLLs; verify with `--check`.
- `generated/metadata/*.json` and `src/backend/generated/pack_metadata.h` —
  regenerate with `scripts/extract_release_metadata.py` against a matching
  release root; deterministic output and hashes are checked by CTest/Python.
- `src/backend/xefg/{xe_assets.inc,xe_cuda.inc,xe_graph.inc,xefg_dxil_shaders.h}` —
  regenerate with `scripts/generate_xefg_tables.py` from the extracted XeSS
  manifests in `generated/metadata/`.

Raw binary payloads stay in `dlssg_sm86/` (gitignored). Only metadata, hashes,
and generated C++ descriptors are committed.

## 6. Change recipes

### Change proxy INI/runtime/routing logic

1. Add a focused test in `tests/native/proxy_logic_test.cpp` (and/or
   `nvapi_cu_bridge_test.cpp`).
2. Update `src/proxy/` implementation; keep Windows path/file APIs and
   exception barriers intact.
3. Run portable and Windows tests:
   `ctest`, `./scripts/build_windows_tests_msvc_wine.sh`,
   `python3 scripts/verify_fidelity.py --root . --release-root .`.
4. Update `docs/reconstructed/CONTRACTS.md` and relevant user docs. If binary
   evidence changed, update `EVIDENCE.md`.

### Change proxy export tables

1. Confirm reference `version.dll` / `alternatives/*.dll` are present locally.
2. Run `python3 scripts/generate_proxy.py --release-root . --update`.
3. Review generated diffs and run Python tests + `verify_fidelity.py` +
   Windows artifact build (checks export surfaces and zero ordinal imports).

### Change pack readers/formats

1. Add synthetic fixtures in `tests/fixtures/pack/` covering valid inputs and
   every new rejection path.
2. Update `src/pack/`; keep stable reason strings or update contracts/docs
   deliberately.
3. Run CTest/Python tests; update `docs/reconstructed/PACK_FORMATS.md`.

### Change runtime model/profile

This is high risk. You need binary evidence (profile table hash/RVAs), updates
to `cmake/BuildIdentity.cmake`, `src/common/runtime_identity.h`,
`src/backend/runtimes/310_9_x/profile.h`, proxy runtime gates, tests, and docs.
Do not guess constants; add fixture/evidence entries.

### Change release scripts

Requirements:

- Default mode: compile backend + six target proxies; download live `NVIDIA/DLSS`
  `main` `nvngx_dlssg.dll`, `nvngx_dlss.dll`, `nvngx_dlssd.dll`; verify PE `MZ`
  header; stage **no** kernel packs.
- `ENABLE_KERNELS=1`: use pinned release-compatible runtime archives (SHA-256
  verified after download and extraction) and copy/hash-check the four local
  kernel packs from `KERNELS_SOURCE`.
- Keep `build_release_linux.sh` and `build_release_windows.ps1` behavior and
  output layout aligned. Test both modes in fresh temp release dirs.
- Preserve non-destructive handling of existing user config (`dlssg_sm86.ini`
  is not copied or deleted by the scripts).

## 7. Testing strategy

| Suite | Command | Notes |
|---|---|---|
| Portable native | `ctest --test-dir build --output-on-failure` | 102 C++ tests; no GPU/network |
| Python stdlib | `python3 -m unittest discover -s tests/python -p 'test_*.py'` | 34 tests; fixtures/extractor/generators/fidelity |
| Windows PE | `./scripts/build_windows_tests_msvc_wine.sh` | 105 tests compiled with MSVC and run under Wine |
| Static fidelity | `python3 scripts/verify_fidelity.py --root . --release-root .` | 29 checks |
| Release builders | Linux script in default + `ENABLE_KERNELS=1` | Verify file tree/hashes and no binaries staged into git |

The Python tests are self-contained and must never require network access. When
editing code near Win32 paths, prefer adding both a portable policy test and a
Windows regression where practical (see the proxy LoadLibrary re-entry test).

## 8. Interoperability notes

- **OptiScaler + Assetto Corsa / Streamline:** proxy `LoadLibrary` re-entry was
  fixed by replacing `GetModuleHandleW` with `GetModuleHandleExW` pure lookup;
  Streamline `slInit` now succeeds and DLSS-G 4X creates feature 11. The
  Vulkan overlay/delay/RSYNC fixes live in the OptiScaler repository, not here;
  see `reconstructed/EVIDENCE.md` for the proxy-side details.
- **Proton/vkd3d-proton:** `nvapi_QueryInterface` is hooked with Detours on the
  resolved export function; the bridge provides D3D12 CuModule interfaces when
  the real function is absent. See `nvapi_cu_bridge_test.cpp` and
  `reconstructed/PORTABILITY.md`.
- **Menu/DLSS-G interlock:** opening the OptiScaler menu intentionally toggles
  DLSS-G off while visible in the current OptiScaler integration; that is an
  upstream behavior, not a proxy/backend contract in this repo.

## 9. Review checklist

- No binaries/opaque payloads staged; `.gitignore` rules respected.
- All new behavior covered by tests; no skipped checks reported as passed.
- ABI/wire structs, exports, event strings, validation reasons, runtime hashes
  unchanged unless intentionally evidenced and documented.
- Windows compile path still passes through MSVC/Wine; no ordinal imports
  introduced; loader-lock rules respected.
- Generated files match scripts; docs and `AGENTS.md`/`README.md` links still
  accurate.
