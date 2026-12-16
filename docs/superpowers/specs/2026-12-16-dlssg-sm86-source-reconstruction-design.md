# DLSSG for SM86 v0.4.3-bugfix2 — Source Reconstruction Design

## Intent and why

Rebuild a maintainable, testable original-language source repository for the custom
Windows x64 / D3D12 mod shipped in this release package. The source must explain and
reproduce the shipped behavior of every project-authored component, not merely provide a
sketch. The package contains no project source, only binaries, docs, and an IDA database
for `version.dll`; the original open-source layout and detailed invariants are described
in `docs/PROJECT.md` and `docs/ARCHITECTURE.md`.

## Chosen scope (user-selected)

**Executable mod + generated data, opaque kernel payloads.**

In scope:

1. All six proxy DLLs from one C++ source base: `version`, `winmm`, `dbghelp`,
   `dinput8`, `dxgi`, `d3d12`. This includes export forwarding, role election,
   `LoadLibrary*` interception, INI parsing/validation, runtime selection, SHA-256 gates,
   backend handshake/install, delayed architecture spoofing, and proxy/backend logs.
2. `sm86_backend.dll` behavior and ABI, including NGX gates/hooks, parameter store,
   kernel-pack identity and routing/fusion state machine, variants and image patches,
   SR and RR routes, XeSS-FG engine orchestration, Debug HUD/hotkey, capture (FG/SR/RR),
   frame timing, markers, diagnostics, and crash records/exit summaries.
3. Pack readers and format logic for `fg_kernels.dll`, `sr_kernels.dll`,
   `rr_kernels.dll` (RR directory/set JSON), and `xefg_kernels.dll` manifests/indexes.
4. Build/tooling scaffolding implied by the docs: CMake, `build.ps1`/`build.cmd`,
   package/identity helpers, proxy export-generation script, portable test harness, and
   reverse-engineering fidelity validators.
5. Generated data and metadata recoverable from the shipped binaries/resources:
   kernel manifests and indexes, blob identities/hashes/sizes, entry names/roles,
   variant/patch/approx/detail rows, XeSS model manifests, dispatch graph descriptors,
   shader routing tables, and embedded asset tables. These are stored as checked-in
   generated headers/JSON where lawful and reproducible; extraction scripts recover them
   from a user-supplied release.

Out of scope / external binary assets:

- NVIDIA's unmodified `nvngx_dlssg.dll`, `nvngx_dlss.dll`, `nvngx_dlssd.dll` are never
  committed as source; build/package scripts accept them from a matching release.
- Compiled kernel bodies (CUDA/PTX/cubin/fatbin), DXIL/DXBC shader bytecode, and neural
  weights are opaque assets. They are not decompiled to source. Tests and scripts treat
  them as hashed inputs; generated metadata records their identities and layout.
- Proprietary runtime DLLs, raw extracted weights, and raw kernel payloads are excluded
  from git. Local extraction output goes to a gitignored asset directory.

Non-goals: retraining neural networks, making GPU-dependent Windows tests run on Linux,
supporting Vulkan or retired runtime models beyond profiles already described for this
release, and modifying the shipped release files.

Anti-goals: silently inventing behavior where binary evidence and docs disagree (log the
discrepancy and pin it in a test), checking in proprietary binary payloads, or writing
placeholder source that claims parity without tests.

## Constraints

- Target is Windows x64 / MSVC C++20 / CMake (original build uses Visual Studio and
  CTest). The native test host is Linux with clang/GCC 16, CMake, Ghidra, IDA MCP,
  Python 3.14, and (per the user) an `msvc-wine` MSVC 14.44 / Windows SDK 10.0.26100 /
  CUDA 13.5 toolchain at `$HOME/msvc` whose `bin/x64/msvcenv.sh` + `cl` wrappers run
  under Wine. Portable logic is compiled and unit-tested natively on Linux; Windows
  sources are compiled/linked with that MSVC wrapper and statically verified (exports,
  ABI layout, PE import/export tables, source-level invariants). No GPU is present.
- Repository root is the current workspace (release root). Initialize git there; keep
  shipped release binaries and IDA working files ignored/untracked, and preserve existing
  docs/config/license/manual files as reference inputs. All reconstructed source lives in
  the layout documented by `docs/PROJECT.md`.
- Initialize Codegraph on the new repository after the first source scaffold.
- Commit after every coherent change; every commit that adds/changes behavior also adds or
  updates tests and must leave the registered test suite green (or document a skipped
  Windows/GPU-only check as such, never as passed).
- No network dependence for tests. Python scripts use the standard library.

## Approaches considered

1. **Full decompilation-style C++ translation** of every binary function, preserving
   compiler-generated CRT/Detours code. High token/time cost, mostly third-party runtime
   noise, and hard to maintain. Rejected because static CRT/Detours code is not original
   project source and is available from upstream libraries.
2. **Behavior-first modular reconstruction matching documented source layout**
   (chosen). Use IDA/Ghidra/PE/string/resource analysis plus the architecture docs to
   recover project-authored functions, data structures, constants, logs, hooks, and
   generated tables; implement them in the documented source tree with portable pure
   logic separated from Win32/D3D12 adapters. Verify with native tests, ABI/static
   validators, binary-resource extractors, and differential surface/catalog checks.
3. **Documentation-only reimplementation** ignoring binary details. Fast but would miss
   exact export/ABI/string/table behavior and would not satisfy `fully reverse engineer.
   Rejected as insufficient; binary evidence is the tie-breaker over prose.

## Architecture of reconstructed repository

Follow `docs/PROJECT.md` and `docs/ARCHITECTURE.md` paths:

- `CMakeLists.txt`, `cmake/` (`BuildIdentity.cmake`, `Package.cmake`, `SmallStack.cmake`),
  `build.ps1`, `build.cmd`, `config/dlssg_sm86.ini`.
- `src/proxy/`: `loader.cpp`, `loader/log.{h,cpp}`, `loader/arch_spoof.{h,cpp}`,
  `file_hash.{h,cpp}`, `proxy_forward.h`, `ini_parse.h`, `ini_engines.h`,
  `runtime_request.h`, `generated/<proxy-name>/proxy.*`.
- `src/common/`: `mod_api.h`, `bridge.h`, `kernel_selection.h`, `frame_limits.h`,
  `sr_options.h`, `rr_options.h`, `device_class.h`, `device_sm.h`, `sr_gate.h`,
  `rr_gate.h`, `spoof_policy.h`, `plugin_identity.h`, `runtime_identity.h`, plus shared
  `capture_options`/`frame_timing_core` helpers where docs place them.
- `src/backend/ngx/`: `fg_gate.{h,cpp}`, `ngx_dispatch.h`, `param_store.h`,
  `requirements_status.h`, `ngx_abi.h`.
- `src/backend/diag/`: `capture.{h,cpp}`, `capture_sr.*`, `capture_rr.*`, `mfg_probe.*`,
  `drs_probe.*`, `marker.{h,cpp}`, `frame_timing.{h,cpp}`, `frame_timing_core.h`,
  `cuda_driver.h`, `kernel_fatal.h`, `crash_record.*`, `debug_hud.*`, `probe.*`.
- `src/backend/fg/`: `jit_cache.{h,cpp}`, `variant_registry.h`, `asset_sources.h`,
  `fg_identity.h`, `adapter_choice.h`.
- `src/backend/runtimes/310_9_x/`: `backend.cpp`, `profile.h` (profiles for 310.9.16.0
  and 310.9.1.0).
- `src/backend/snippet/`: shared `route.h`, `net_profile.h`, `set_choice.h`,
  `shader_registry.h`, `weight_buffers.h`, `sr_sha.h`; `sr_310_7/` SR route;
  `rr_310_9/` RR route.
- `src/backend/xefg/`: `xefg_engine.cpp`, `xefg_images.h`, `xefg_handles.h`,
  `xefg_limits.h`, `xefg_m15_routes.h`, `xefg_absent.cpp`, generated `xe_graph.inc`,
  `xe_assets.inc`, `xe_cuda.inc`, `xefg_dxil_shaders.h` reconstructed as descriptors/data.
- `src/pack/`: `fg_manifest.h`, `set_summary.h`, `sr_pack.h`, `kernel_set.{h,cpp}`.
- `third_party/`: Detours/JSON/d3dx12 integration via documented dependencies without
  vendoring unrelated binaries; minimal compatibility headers where needed for analysis.
- `scripts/`: `generate_proxy.py`, `analysis/*`, `extract_release_metadata.py`, and
  fidelity validators.
- `tests/native/`, `tests/python/`, `tests/golden/`, `tests/fixtures/`: portable tests,
  fixture builders, golden normalized catalogs.

Separation rule: pure parsing/selection/validation/assembly logic is header/source that
builds on Linux; Win32, D3D12, NVAPI, Detours, and loader-lock glue stays in adapters and
is compiled only for Windows. Shared structs use fixed-width types and explicit layout
assertions that portable tests can check.

## Reverse-engineering method and evidence

1. Inventory each binary: PE sections, exports/imports, version/resource directories,
   RTTI, strings, exception data, build identity, SHA-256, rich header/compiler.
2. For `version.dll`: use the existing `.i64` with IDA MCP for user functions, xrefs, and
   Hex-Rays pseudocode; identify loader entry, LoadLibrary hooks, INI, SHA, arch spoof,
   export stubs. Repeat targeted analysis on one alternate proxy to confirm generated
   differences only.
3. For `sm86_backend.dll`: create a separate IDA/Ghidra analysis database outside tracked
   files, map exports and cross-references to key event strings, recover ABI struct
   layouts, profile constants/RVAs, hook install paths, and pack/resource parsing.
4. For kernel packs: parse PE resources (`RCDATA`, `MANIFEST`, `INDEX`, JSON, compression)
   with a stdlib Python extractor; reconstruct manifests/indexes/graph/shader tables and
   verify hashes/sizes/counts. Keep raw payloads only in gitignored `assets/`.
5. Cross-check every reconstructed module against docs (especially COMPAT invariants named
   in docs) and binary evidence. Each discrepancy gets a fixture/test documenting the
   source of truth.

## Verification and test strategy

- Minimal self-contained C++ test harness (no external dependency) registered with CTest.
- Pure-logic tests for every documented invariant: INI syntax/grouping/engine ceilings,
  runtime-request selection, spoof policy, kernel family/image selection, device class/SM,
  SR/RR option validation and gates, frame limits, pack/manifest parsing and rejection,
  set selection, variant registry recycling rules, frame-timing assembly, capture option
  helper/demotion, XeSS limits/model selection/routes, log catalog/surface.
- Static binary fidelity validators (Python, no GPU): compare export names/ordinals,
  forwarded export set, backend export surface, generated metadata against resource
  extraction, string/event catalogs, and default INI values. These run against the
  reference release files in the workspace, keeping original release untouched.
- Layout/ABI tests: static_assert sizes/offsets for public structs (`mod_api.h`,
  `bridge.h`, options structs) using recovered evidence; PE checks confirm DLL x64.
- Scripts tests: run extractor on shipped packs into temp dir, verify manifest counts,
  hashes, SHA-256 digests, idempotence, and no mutation of source tree.
- Windows/GPU-only behavior: compile and link Windows translation units with the
  `$HOME/msvc` `msvc-wine` wrapper (MSVC 19.44 / Windows SDK 10.0.26100 / CUDA 13.5) and
  inspect produced PE exports/imports (zero ordinal imports). Provide optional CTest
  labels (`windows`, `gpu`); never claim GPU runtime execution passed on this host.

## Delivery phases (each phase = tested commits)

1. Bootstrap repository: git, `.gitignore`, design doc, source skeleton, LICENSE/config
   preservation, CMake + test harness, Codegraph init.
2. Common ABI/policy/options headers and pure tests.
3. Proxy parser/engine/runtime-request/spoof logic + proxy export generator and tests;
   then loader/arch spoof/file hash/Win32 source modules and static proxy validators.
4. Pack format readers/validators + metadata extractors and fixtures for FG/SR/RR/XeSS.
5. FG runtime profile/router/fusion/variant registry + backend hook/ABI code.
6. NGX gate/param store/requirements and diagnostics (frame timing, capture, marker,
   probes, debug HUD/hotkey, crash/exit summaries).
7. SR/RR route logic and XeSS engine orchestration with generated descriptors.
8. Build/package scripts, docs/README for reconstructed source, full fidelity report and
   final verification run.

## Builder-check resolutions (settled calls)

The builder-check raised four gaps; these are the settled answers:

1. **Citations such as `docs/COMPAT.md`, `PACK_FORMAT.md`, `SR.md`, `RR.md`,
   `MFG_PROBE.md`, `TURING_TEST.md`, `VALIDATION.md` are not present in the release.**
   Where shipped docs cite them, the compatibility contracts and pack formats must be
   recovered from the binaries, PE resources, RTTI/string evidence, and the shipped docs.
   Write those recovered contracts to `docs/reconstructed/CONTRACTS.md` and
   `docs/reconstructed/PACK_FORMATS.md`; do not pretend the missing docs exist.
2. **Extraction and executable fixtures target only artifacts shipped in this release**
   (310.9.16.0 runtime/backend/FG pack and compressed SR/RR/XeSS packs). The 310.9.1.0
   profile remains in source only if exact constants are evidenced in the backend binary,
   marked static/unverified. The RR directory/set parser is still implemented from
   binary/doc evidence and tested with synthetic fixtures; no missing 310.9 release is
   assumed.
3. **Unshipped GPU harnesses (`sm86_scene`, `sm86_bench`, `sm86_replay`,
   `capability_probe`, perf/game drivers) are not reconstructed as full D3D12 programs**
   because no binaries or format specs for them are shipped. Reproducible portable tools
   that the release formats do support (pack/manifest extraction, fidelity/static
   validators, log/surface/catalog tests, frame-timing record parsers/reporters) are
   included. Windows/GPU tests are labeled optional and never reported as passed.
4. **No GPU is available, but a Windows MSVC toolchain is available through
   `msvc-wine` at `$HOME/msvc` (MSVC 14.44.35207 + Windows SDK 10.0.26100.0 +
   CUDA 13.5 wrappers in `bin/x64`).** Therefore: portable logic still runs in
   the Linux-native CTest build, and in addition Windows x64 translation units
   must pass real MSVC compile/link checks through the `msvcenv.sh` + `cl`
   wrapper (and CMake/Ninja where configured) before completion. This can
   validate Windows headers, macros, ABI `static_assert`s, DLL exports and
   PE import/export tables, but does not replace live GPU/hooking/capture
   execution, which remains unverified at runtime.

## Open builder decisions already settled

- Use portable C++20 + CMake as original project indicates; Linux tests target pure code.
- Store generated metadata under `src/` as headers/data and generated JSON under
  `tests/golden/`; raw binary payloads under gitignored `assets/` only.
- Keep original docs/manual/license/config files in place; added reconstruction docs go
  under `docs/reconstructed/` and `docs/superpowers/specs/`.
- Use `assets/` + `DLSSG_RELEASE_ROOT` (default workspace root) for extractors, so the
  reference release binaries are inputs, never copied into git.
