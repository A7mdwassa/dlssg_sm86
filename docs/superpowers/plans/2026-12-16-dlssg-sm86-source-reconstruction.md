# DLSSG for SM86 Source Reconstruction Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Reconstruct the project-authored source and generated data of DLSSG for SM86 v0.4.3-bugfix2 as a tested, per-change-committed C++/CMake repository with Codegraph initialized.

**Architecture:** Recover contracts from IDA/Ghidra, PE tables, resources, RTTI, and shipped docs; implement pure logic in portable C++20 headers/sources with Linux tests and keep Win32/D3D12/Detours glue in statically checked adapters. Generated metadata is extracted deterministically from shipped resource packs; compiled kernels/weights and NVIDIA runtimes stay gitignored external inputs.

**Tech Stack:** C++20, CMake, CTest, Python 3.14 stdlib, IDA MCP + Ghidra, Codegraph, git.

**Spec:** `docs/superpowers/specs/2026-12-16-dlssg-sm86-source-reconstruction-design.md`

## Global Constraints

- Release reference root: workspace root; never modify shipped binaries, docs, or release layout.
- Windows x64 / MSVC C++20 / CMake target; portable logic must compile with clang 23 on Linux.
- No raw `.dll`, `.i64`, IDA side files, extracted kernel/weight payloads, or build/capture output in git.
- Commit after every coherent change; every behavior change adds/updates tests and leaves `ctest` + Python tests green.
- Initialize Codegraph after the first source scaffold and keep it out of git.
- Never report GPU-only behavior as runtime-verified.
- Windows sources must pass real MSVC compile/link checks using `$HOME/msvc/bin/x64/msvcenv.sh` and the `cl`/`lib`/`link` wrappers (MSVC 14.44, SDK 10.0.26100, CUDA 13.5); PE checks must confirm zero ordinal imports.
- Exact strings, exports, RVAs, defaults, and validation reasons come from binary evidence; docs are secondary when they disagree and the discrepancy is recorded.

## Review Focus

- **Pack rejection:** a pack with a valid MANIFEST but mismatched INDEX, unknown image ID, wrong model, or path traversal must be rejected whole, never partially accepted (Task 4/5).
- **INI strictness:** invalid values and obsolete keys must produce `configuration_invalid` for the owning feature/group rather than silently clamping/defaulting (Task 6).
- **Recycled handles:** every kernel handle creation clears old routing/variant state, including handles with no variants or not replaced (Task 9).
- **JSON/resource edges:** duplicate names, missing fields, wrong types, truncated compressed data, or non-UTF-8 names must fail cleanly (Task 4/5).
- **Frame timing assembly:** late/lost timestamps, SR/FG interleaving, missing `MultiFrameIndex=1`, and clean-exit `end` state must assemble without misattributing frames (Task 3/12).

---

### Task 1: Repository bootstrap, test harness, first scaffold

**Files:**
- Create: `CMakeLists.txt`, `tests/native/test_harness.h`, `tests/native/test_main.cpp`, `tests/native/smoke_test.cpp`, `config/dlssg_sm86.ini`
- Modify: `.gitignore`, `docs/superpowers/specs/2026-12-16-dlssg-sm86-source-reconstruction-design.md`

**Interfaces:**
- Consumes: approved design.
- Produces: `dlssg_test::Registry`/`TEST_CASE(name)` harness; CTest target `sm86_tests`; `dlssg_test_harness` test.

- [ ] Write failing `tests/native/smoke_test.cpp` asserting the harness runs one test and records failures.
- [ ] Run `cmake -S . -B build && cmake --build build && ctest --test-dir build --output-on-failure`; verify configure fails before CMake files exist.
- [ ] Add minimal CMake C++20 project, harness, config copy from shipped INI, and `enable_testing()`.
- [ ] Re-run configure/build/CTest; expect `dlssg_test_harness` PASS.
- [ ] Run `codegraph init -y` (ignored by git) and verify `.codegraph/` exists; check it stays untracked.
- [ ] Commit: `chore: bootstrap reconstructed source repo and test harness`.

### Task 2: Shared ABI, gates, options, and policy logic

**Files:**
- Create: `src/common/mod_api.h`, `bridge.h`, `frame_limits.h`, `kernel_selection.h`, `device_class.h`, `device_sm.h`, `spoof_policy.h`, `sr_options.h`, `rr_options.h`, `sr_gate.h`, `rr_gate.h`, `runtime_identity.h`, `plugin_identity.h`
- Test: `tests/native/common_abi_test.cpp`, `common_policy_test.cpp`

**Interfaces:**
- Consumes: Task 1 harness.
- Produces: `ModBackendInfo`, `ModOptions`, `SM86BridgeStats`, route-flag constants, `kernelFamily::choose(uint32_t sm)`, `selectKernelImage(...)`, INI/runtime/spoof enums and `spoofPolicy::excludedByLocation(...)`; fixed-width layouts matching recovered binaries.

- [ ] Write failing tests for `frame_limits::kMaxGeneratedFrames == 5`, kernel family mapping `75→sm_75`, `86→sm_86`, others→PTX, explicit Cubin exact-SM refusal, and spoof exclusions for `_nvngx.dll`, `nvngx_*`, `nvapi*`, `sm86_backend.dll`, `\NVIDIA\NGX\models\*.bin`.
- [ ] Run `ctest --test-dir build -R common`; expect compile/test failure because headers are absent.
- [ ] Implement headers using values recovered from `sm86_backend.dll` strings/RTTI and shipped docs; add `static_assert(sizeof(...))` tests for ABI structs.
- [ ] Run `ctest --test-dir build --output-on-failure`; expect PASS.
- [ ] Commit: `feat(common): reconstruct ABI, gates, options and spoof policy`.

### Task 3: Portable frame-timing assembler and capture option helpers

**Files:**
- Create: `src/backend/diag/frame_timing_core.h`, `src/backend/diag/capture_options.h`, `scripts/perf/frame_timing_report.py`
- Test: `tests/native/frame_timing_test.cpp`, `tests/native/capture_options_test.cpp`, `tests/python/test_frame_timing_report.py`

**Interfaces:**
- Consumes: Task 1/2.
- Produces: `frameTiming::Assembler::add(...) -> std::vector<FrameRow>`, `formatRow`, per-second summary; `captureOptions::demoteNumericPointerAliases(...)`, key-name parsing (`F1..F24`, nav keys, letters/digits, numeric VK).

- [ ] Write failing tests: SR before FG group belongs to that frame; group stays contiguous; no FG within 250 ms closes SR frame; missing `MultiFrameIndex=1` yields `orphan`; late/lost stamps tagged `x:sr`/`x:fg`; clean exit emits `end`.
- [ ] Write failing options tests: numeric getter aliasing a pointer demotes to opaque/non-reproducible; invalid key/range rejected.
- [ ] Implement pure assembler/options logic and Python report parser.
- [ ] Run CTest and `python3 -m unittest discover -s tests/python -p 'test_*.py'`; expect PASS.
- [ ] Commit: `feat(diag): add frame timing assembler, capture options and report tool`.

### Task 4: Pack readers and strict validation

**Files:**
- Create: `src/pack/fg_manifest.h`, `src/pack/set_summary.h`, `src/pack/sr_pack.h`, `src/pack/kernel_set.h`, `src/pack/kernel_set.cpp`, minimal JSON parser under `src/common/json_lite.h` (or vendored header if present)
- Test: `tests/native/pack_reader_test.cpp`, fixtures under `tests/fixtures/pack/`

**Interfaces:**
- Consumes: Task 2 types.
- Produces: `fgPack::open(bytes, backendModel)` validation result; `srPack::open`; `setSummary::gate_summary`/`locate`; `kernelSet::openKernelSets` and `summarize`.

- [ ] Write failing tests for valid synthetic packs and each rejection: model mismatch, missing blob identity, duplicate kernel name, MANIFEST/INDEX SHA mismatch, INDEX listing other sets, path traversal, unknown JSON fields tolerated per schema, wrong types/truncated JSON rejected.
- [ ] Implement strict readers returning structured `reason` strings matching binary evidence.
- [ ] Run `ctest -R pack`; expect PASS.
- [ ] Commit: `feat(pack): reconstruct strict fg/sr/rr pack readers`.

### Task 5: Resource extraction and checked-in generated metadata

**Files:**
- Create: `scripts/extract_release_metadata.py`, `generated/metadata/README.md`, generated `generated/metadata/*.json` + `src/backend/generated/pack_metadata.h`
- Test: `tests/python/test_extract_release_metadata.py`, `tests/native/generated_metadata_test.cpp`

**Interfaces:**
- Consumes: reference DLL resources at `DLSSG_RELEASE_ROOT` (default workspace root), Task 4 JSON structures.
- Produces: `extract_release_metadata.py --release-root ... --out ...`; manifests/indexes for FG, SR, RR, XeSS; resource catalogs with IDs, sizes, SHA-256; compact C++ descriptor header.

- [ ] Write failing Python test that extracts to a temp dir, checks FG MANIFEST rows/counts/hashes, SR/RR MANIFEST+INDEX consistency, XeSS MANIFEST/MANIFEST_PERF/MANIFEST15 and named resources, idempotence, and path traversal rejection in synthetic pack.
- [ ] Implement stdlib PE resource parser (including named RCDATA resources) and metadata extraction; emit JSON deterministically (sorted keys).
- [ ] Generate checked-in metadata and header; add C++ test for descriptor counts and key hashes.
- [ ] Run Python tests and CTest; expect PASS; verify `git status` contains no raw payloads or `.dll`.
- [ ] Commit: `feat(generated): reconstruct pack metadata extraction and descriptors`.

### Task 6: Proxy pure logic and export generator

**Files:**
- Create: `src/proxy/ini_parse.h`, `ini_engines.h`, `runtime_request.h`, `file_hash.h`, `file_hash.cpp`, `scripts/generate_proxy.py`, `src/proxy/generated/<name>/proxy.*`
- Test: `tests/native/proxy_logic_test.cpp`, `tests/python/test_generate_proxy.py`

**Interfaces:**
- Consumes: Task 2/5.
- Produces: INI tokenizer `ini::parse`, typed getters, `iniGroupOf`, `engineFrameCeilingExceeded`, `ignoredForEngine`, `runtimeRequest::classify`/`decide`; generated forwarder tables for 6 proxy names.

- [ ] Write failing tests for valid values, strict out-of-range `configuration_invalid`, unknown keys ignored, old-name warnings/errors, removed keys ignored, Engine=DLSS/XeSS ceilings, runtime request classification (nvngx_dlssg/dlss/dlssd, OTA model paths, DONT_RESOLVE, datafile), Bundled/External/Pinned decisions, and SHA-256 known vectors.
- [ ] Write failing test that `generate_proxy.py --release-root . --check` exports of each shipped proxy match generated forwarders by name and ordinal.
- [ ] Implement pure parser/engine/request logic and generator; generate tables.
- [ ] Run CTest + Python tests; expect PASS.
- [ ] Commit: `feat(proxy): reconstruct ini, runtime request, hashing and forwarder generation`.

### Task 7: Proxy loader and architecture spoof adapters

**Files:**
- Create: `src/proxy/loader.cpp`, `loader/log.h`, `loader/log.cpp`, `loader/arch_spoof.h`, `loader/arch_spoof.cpp`, `proxy_forward.h`
- Test: `tests/native/proxy_source_invariants_test.py` (or Python), `tests/python/test_proxy_catalog.py`

**Interfaces:**
- Consumes: Task 2, 5, 6; export tables.
- Produces: `DlssgProxy_Name`, `DlssgProxy_Role`; loader role election, LoadLibrary interception, backend handshake/install, delayed spoof logging; event catalog fixture.

- [ ] Write failing checks: only constant/function-local static initialization in `src/proxy/loader/**`; forward tables cover every system export; key event names/strings from `version.dll` appear in reconstructed source catalog; no banned loader-lock file I/O in early spoof peek.
- [ ] Implement Win32 adapter source guarded for Windows and portable companion helpers; add minimal stub-header syntax check target.
- [ ] Run all tests plus syntax check; expect PASS.
- [ ] Commit: `feat(proxy): reconstruct loader and architecture spoof adapters`.

### Task 8: Backend NGX ABI, parameter store, requirements, fg_gate

**Files:**
- Create: `src/backend/ngx/ngx_abi.h`, `param_store.h`, `requirements_status.h`, `fg_gate.h`, `fg_gate.cpp`
- Test: `tests/native/ngx_test.cpp`

**Interfaces:**
- Consumes: Task 2.
- Produces: typed NGX parameter slots (`+0x40..+0x78`), numeric conversions, `requirements_status` mapping, single `EvaluateFeature`/`CreateFeature` trampoline observers, engine veto/refuse state.

- [ ] Write failing tests for numeric getter conversions (int slot read as float/double/bytes), shared getter dedup groups, `GetFeatureRequirements` arch rewriting, refusal status `0xbad00001`, and observer chaining order.
- [ ] Implement pure parameter store/status logic and Windows `fg_gate` adapter.
- [ ] Run CTest; expect PASS.
- [ ] Commit: `feat(ngx): reconstruct parameter store, requirements bridge and fg_gate`.

### Task 9: Kernel identity, variant registry, profiles and backend routing core

**Files:**
- Create: `src/backend/fg/variant_registry.h`, `fg_identity.h`, `asset_sources.h`, `adapter_choice.h`, `jit_cache.h`, `jit_cache.cpp`, `src/backend/runtimes/310_9_x/profile.h`, `backend.cpp`
- Test: `tests/native/variant_registry_test.cpp`, `tests/native/profile_test.cpp`, `tests/native/routing_core_test.cpp`

**Interfaces:**
- Consumes: Task 4/5/8.
- Produces: `VariantRegistry::bind/rvaOf/setFor/newestFor/select`, `RuntimeProfile` constants/RVAs, `detectGPU` choice policy, `optimizedLaunch` dispatch/fusion state machine model.

- [ ] Write failing tests: bind(A with variants)→bind(B unrouted)→bind(A) yields no stale variant; recycled handle logs/counters; `setFor` rejects rows not matching RVA; `profileConsistent` rejects inconsistent tables; Fusion disable bits 1..32 each suppress only their class; tier 0 builds no rows.
- [ ] Recover profile constants/hook RVAs from backend/string/IDA-Ghidra evidence and implement headers/core logic.
- [ ] Run CTest; expect PASS.
- [ ] Commit: `feat(fg): reconstruct variant registry, runtime profiles and routing core`.

### Task 10: SR/RR option routes, gates, set selection

**Files:**
- Create: `src/backend/snippet/route.h`, `net_profile.h`, `set_choice.h`, `shader_registry.h`, `weight_buffers.h`, `sr_sha.h`, `sr_310_7/*`, `rr_310_9/*`
- Test: `tests/native/sr_rr_route_test.cpp`, `tests/native/set_choice_test.cpp`

**Interfaces:**
- Consumes: Task 2/4/9.
- Produces: SR mode/tier resolution (`Auto-PERF`, `Auto-INT8`, `M-*`, `L-*`, per-tier overrides), mixed-family rejection, SR/RR device gates, set selection by SM/family, weight-buffer width validation, RR Mixed vs Performance selection.

- [ ] Write failing tests for smart auto keeping DLAA/Quality/Balanced native, accelerating Performance/UltraPerformance; mixing INT8/PERF rejected; RR only on RTX 20/30+driver floor; full INT8 set requires `native_launches`; no usable set refuses rather than native fallback when INT8 chosen.
- [ ] Implement pure route logic and Windows route adapters.
- [ ] Run CTest; expect PASS.
- [ ] Commit: `feat(snippet): reconstruct SR/RR route logic and set selection`.

### Task 11: XeSS-FG limits, routes and generated descriptors

**Files:**
- Create: `src/backend/xefg/xefg_limits.h`, `xefg_m15_routes.h`, `xefg_images.h`, `xefg_handles.h`, `xefg_engine.cpp`, `xefg_absent.cpp`, generated `xe_graph.inc`, `xe_assets.inc`, `xe_cuda.inc`, `xefg_dxil_shaders.h`
- Test: `tests/native/xefg_test.cpp`, `tests/python/test_xefg_metadata.py`

**Interfaces:**
- Consumes: Task 5 generated XeSS metadata, Task 8 fg_gate observer API.
- Produces: model selection (`MaxGeneratedFrames==1 → model18`, else `model15`, max 3), engine config/fallback refusal, route/shader descriptor tables consistent with pack resources, CUDA image selection (SM75/SM86/BW/PTX rules).

- [ ] Write failing tests for model/ceiling selection, XeSS max generated frames 3, no fallback to DLSS, unsupported backbuffer format veto, SM≥100 choosing `.bw` where present, and descriptor table coverage of all named pack resources.
- [ ] Implement limits/routes/images/descriptor data and engine orchestration source; absent-engine stub returns configuration_invalid.
- [ ] Run CTest + Python tests; expect PASS.
- [ ] Commit: `feat(xefg): reconstruct model limits, routes and descriptors`.

### Task 12: Diagnostics: capture, marker, probes, HUD, crash/exit records

**Files:**
- Create: `src/backend/diag/capture.h`, `capture.cpp`, `capture_sr.cpp`, `capture_rr.cpp`, `marker.h`, `marker.cpp`, `mfg_probe.h/.cpp`, `drs_probe.h/.cpp`, `frame_timing.h/.cpp`, `debug_hud.h/.cpp`, `cuda_driver.h`, `kernel_fatal.h`, `crash_record.h/.cpp`, `probe.h/.cpp`
- Test: `tests/native/diag_test.cpp`, `tests/python/test_diag_catalog.py`

**Interfaces:**
- Consumes: Task 2/3/8/9.
- Produces: capture option normalization, manifest/checkpoint schema, probe parameter catalog, debug HUD formatting/state (`RR:PERF`, `SR:M-PERF[P]`, `DL 1.7MS [RL] [G1]..`, fixed widths, hotkey toggle), crash/exit record fields.

- [ ] Write failing tests for HUD row formatting/colors/latching, hotkey parsing/toggle, capture start-on-reset rules, plane classification/demotion, passage of clean `end` vs absent, diagnostic event catalog strings.
- [ ] Implement pure formatting/state logic and guarded Win32/D3D12 adapter implementations.
- [ ] Run CTest + Python tests; expect PASS.
- [ ] Commit: `feat(diag): reconstruct HUD, capture contracts, probes and crash records`.

### Task 13: Build/package tooling, recovered docs and final fidelity verification

**Files:**
- Create: `build.ps1`, `build.cmd`, `cmake/BuildIdentity.cmake`, `cmake/Package.cmake`, `cmake/SmallStack.cmake`, `scripts/analysis/*`, `docs/reconstructed/{CONTRACTS.md,PACK_FORMATS.md,EVIDENCE.md,FIDELITY.md,PORTABILITY.md}`, `README.reconstructed.md`
- Test: `scripts/verify_fidelity.py`, `tests/python/test_verify_fidelity.py`

**Interfaces:**
- Consumes: all previous tasks and reference release root.
- Produces: `verify_fidelity.py` report covering export surfaces, proxy forward sets, resource metadata hashes, string/event catalog coverage, config defaults, banned payloads; build/package scripts implementing the documented two-runtime table and hash gates.

- [ ] Write failing fidelity tests for export surface mismatch, missing resource metadata, forbidden tracked binary, and config default mismatch.
- [ ] Implement scripts/docs and run `scripts/verify_fidelity.py --release-root . --root .`; expect zero critical mismatches and report residual gaps explicitly.
- [ ] Run full suite: CMake configure/build, `ctest --test-dir build --output-on-failure`, `python3 -m unittest discover -s tests/python`, `git status --short`, `git log --oneline`; expect all registered tests PASS and clean tree after commit.
- [ ] Commit: `docs: add reconstructed contracts, fidelity report and final verification`.
