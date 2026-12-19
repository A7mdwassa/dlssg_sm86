# AGENTS.md

Instructions for AI coding agents and contributors working in this repository.

## 1. Project identity

- Repository: reconstructed source for **DLSSG for SM86 v0.4.3-bugfix2**.
- Target: Windows x64 / Direct3D 12, C++20, MSVC; portable logic also builds
  with GCC/Clang on Linux.
- Primary artifacts:
  - six proxy DLL targets (`version`, `winmm`, `dbghelp`, `dinput8`, `dxgi`,
    `d3d12`) from `src/proxy/`;
  - backend ABI/route/validation code in `src/backend/` and `src/pack/`;
  - deterministic generated metadata in `generated/metadata/` and
    `src/backend/generated/`;
  - release-tree builders in `scripts/build_release_{linux.sh,windows.ps1}`.
- Backend id / runtime model: `dlssg-310.9.16-d3d12-sm86` / `310.9.16`
  (alternative profile `310.9` exists for the 310.9.1.0 runtime).

## 2. Read these first

Before non-trivial work, read the relevant parts of:

1. `README.md` — repository overview and commands.
2. `docs/BUILDING.md` — toolchains, release modes, output layout.
3. `docs/DEVELOPMENT.md` — architecture, data flow, change workflows.
4. `docs/TROUBLESHOOTING.md` — runtime/build diagnostics.
5. `docs/reconstructed/CONTRACTS.md` — recovered binary invariants.
6. `docs/reconstructed/EVIDENCE.md` — reverse-engineering source of truth.
7. `docs/reconstructed/PORTABILITY.md` — what is and is not live-verified.

For configuration defaults see `config/dlssg_sm86.ini`; for diagnostics and the
full documentation map see `docs/TROUBLESHOOTING.md` and `docs/README.md`.

## 3. Non-negotiable constraints

1. **Never commit binaries or opaque payloads.** `.dll`, `.exe`, `.i64`, IDA
   side files, `.zip`, `.cubin`, `.fatbin`, `.ptx`, kernel packs, weights,
   shader bytecode, and build/capture outputs are gitignored or forbidden.
   `scripts/verify_fidelity.py` enforces `no_tracked_binaries`.
2. **Do not modify the shipped reference binaries.** `version.dll`,
   `alternatives/*.dll`, `dlssg_sm86/**`, and `version.dll.i64` are local
   read-only reference inputs. Do not overwrite or stage them.
3. **Binary evidence beats stale prose.** When docs and observed binary
   behavior disagree, record the discrepancy in
   `docs/reconstructed/EVIDENCE.md`, pin the behavior in a test, and update
   affected docs. Do not silently "fix" a contract to match old prose.
4. **Keep the registered test suite green.** Behavior changes require
   regression tests. Run the portable tests and, when touching Windows
   adapters/build scripts, the Windows MSVC/Wine test and artifact builds.
   Never report an unrun/GPU-only check as passed.
5. **Preserve ABI and export surfaces.** Do not casually change struct sizes,
   field order, export names, proxy forward tables, event strings, or
   validation reason codes. `tests/golden/surface.json` and
   `docs/reconstructed/CONTRACTS.md` are the reference.
6. **Generated files are generated.** Do not hand-edit
   `generated/metadata/*.json`, `src/backend/generated/pack_metadata.h`,
   `src/proxy/generated/**`, `src/backend/xefg/xe_*.inc`, or
   `xefg_dxil_shaders.h`; run the corresponding scripts and verify deterministic
   output.
7. **Loader-lock discipline.** Code in `src/proxy/loader/**` that can run under
   the Windows loader lock must stay constant-initialized or function-local
   static; never use throwing STL/filesystem operations in early hook paths.
   Use the recovered Win32 explicit path/file APIs where already required.
8. **Do not reintroduce proxy re-entry.** Existing-module checks in
   `prepareLoadRequest` must remain pure lookups
   (`GetModuleHandleExW(...UNCHANGED_REFCOUNT...)` or equivalent), never
   `GetModuleHandleW` that can recurse through OptiScaler's lazy
   `LoadLibraryW` hook.
9. **Release script contract.** Default release mode fetches live NVIDIA/DLSS
   `main` `nvngx_dlss.dll`, `nvngx_dlssd.dll`, and `nvngx_dlssg.dll` and must
   not include kernel packs. `ENABLE_KERNELS=1` switches to the pinned
   release-compatible runtime versions and includes the four local kernel
   packs. Keep Linux and Windows behavior aligned.
10. **Offline/security scope.** Tests must not require network access; only the
    release scripts intentionally download NVIDIA assets. Do not add
    anti-cheat bypasses, credentials, signing keys, or multiplayer-specific
    behavior.

## 4. Build and test commands

### Portable Linux build/tests

```bash
cmake -S . -B build
cmake --build build -j
ctest --test-dir build --output-on-failure
python3 -m unittest discover -s tests/python -p 'test_*.py'
python3 scripts/verify_fidelity.py --root . --release-root .
```

Current expected counts: `102` native tests, `34` Python tests, `29/29`
fidelity checks.

### Windows x64 PE tests/artifacts through `msvc-wine`

Requires `$HOME/msvc/bin/x64/msvcenv.sh` and wrappers (`cl`, `ml64`, `link`,
`wine` on PATH). Override toolchain root with `MSVC_ROOT`.

```bash
./scripts/build_windows_tests_msvc_wine.sh
./scripts/build_windows_artifacts_msvc_wine.sh
```

Expected Windows test result: `105 passed, 0 failed`.

### Release tree builders

```bash
./scripts/build_release_linux.sh /tmp/release
ENABLE_KERNELS=1 KERNELS_SOURCE=/path/to/dlssg_sm86 ./scripts/build_release_linux.sh /tmp/release-pinned
```

```powershell
.\scripts\build_release_windows.ps1 -ReleaseDir C:\release
$env:ENABLE_KERNELS = "1"
.\scripts\build_release_windows.ps1 -ReleaseDir C:\release-pinned
```

See `docs/BUILDING.md` for prerequisites, hashes, cache paths, and exact output
trees.

### PowerShell syntax check (Linux, if pwsh is available)

```bash
pwsh -NoLogo -NoProfile -Command '$t=$null;$e=$null;[System.Management.Automation.Language.Parser]::ParseFile((Resolve-Path "scripts/build_release_windows.ps1"),[ref]$t,[ref]$e)|Out-Null;if($e.Count){$e;exit 1}'
```

## 5. Repository map for changes

| Area | Files | Notes |
|---|---|---|
| Shared ABI/policy | `src/common/` | Fixed-width structs, gates, kernel selection, spoof policy, runtime identity |
| Proxy | `src/proxy/` | Loader, strict INI, runtime request, arch spoof, NVAPI bridge, generated targets |
| Pack readers | `src/pack/` | Strict validation/rejection; preserve reason strings |
| Backend contracts | `src/backend/{ngx,diag,fg,runtimes,snippet,xefg}/` | Portable logic and recovered tables; Windows adapter boundary documented in `docs/DEVELOPMENT.md` |
| Generated metadata | `generated/metadata/`, `src/backend/generated/` | Regenerate with `scripts/extract_release_metadata.py` |
| Proxy exports | `scripts/generate_proxy.py`, `src/proxy/generated/` | Regenerate from reference DLL PE exports; check with `--check` |
| XeSS tables | `scripts/generate_xefg_tables.py`, `src/backend/xefg/xe_*.inc` | Regenerate from local pack metadata |
| Tests | `tests/native/`, `tests/python/`, `tests/fixtures/`, `tests/golden/` | Prefer synthetic fixtures; no binaries/network |
| Docs | `README.md`, `AGENTS.md`, `docs/` | Update docs with behavior/build changes |
| Release scripts | `scripts/build_release_*` | Must stay parity between Linux and Windows |

## 6. Common change workflows

- **Proxy/INI/runtime behavior:** add a pure test in
  `tests/native/proxy_logic_test.cpp` or `nvapi_cu_bridge_test.cpp`; update
  `docs/reconstructed/CONTRACTS.md` and, if evidence changed,
  `EVIDENCE.md`. Run portable + Windows tests and fidelity.
- **Proxy export tables:** update using `scripts/generate_proxy.py` from the
  matching reference DLLs; never hand-edit generated `.asm/.def/.h/.cpp`; run
  `tests/python/test_generate_proxy.py` and fidelity.
- **Pack format/readers:** add synthetic fixtures under `tests/fixtures/pack/`
  covering valid and rejection cases; preserve exact rejection reason strings;
  update `docs/reconstructed/PACK_FORMATS.md`.
- **Generated metadata:** run `extract_release_metadata.py` with
  `DLSSG_RELEASE_ROOT`/`--release-root` pointing at the matching release; verify
  idempotence and metadata hashes; commit JSON/header only, never raw payloads.
- **Runtime model/profile:** requires binary evidence, CMake/BuildIdentity hash
  updates, proxy and backend identity constants, tests, and documentation.
  Never guess profile RVAs or hashes.
- **Release scripts:** test both default and `ENABLE_KERNELS=1` in fresh output
  directories. Confirm default has no kernel files and pin exact asset hashes
  only for the pinned branch. Keep PowerShell 5.1+ compatible.
- **Diagnostics/events:** preserve event names in `src/backend/diag/diag_events.h`;
  `tests/python/test_diag_catalog.py` checks all 81 event strings.

## 7. Style and tooling

- C++20, `-Wall -Wextra -Wpedantic -Werror` on GCC/Clang; MSVC `/W4
  /permissive- /utf-8` where configured. Keep pure logic platform-neutral and
  isolate Win32/D3D12/NVAPI/Detours code behind `_WIN32`/adapters.
- Python scripts: standard library only, deterministic output, no network in
  tests.
- Shell scripts: `#!/usr/bin/env bash`, `set -euo pipefail`, quote paths,
  verify downloads before moving into place.
- PowerShell: target Windows PowerShell 5.1 and PowerShell 7; use
  `LiteralPath`, quote paths, and avoid editing generated binaries.
- UTF-8 source files without BOM in this repository (unless a specific legacy
  asset already differs); match surrounding style rather than reformat unrelated
  files.
- Do not add external dependencies or large generated artifacts without a clear
  need and tests.

## 8. Pre-commit checklist

1. `git status --short` — only intended source/docs/test files; no binaries,
   `.i64`, caches, or `out/`/`build*/` content.
2. `git diff --check` — no whitespace errors.
3. Portable build/tests (`ctest`) and Python tests.
4. Windows PE tests/artifacts when touching Windows code/build scripts.
5. `scripts/verify_fidelity.py` — 29/29 (or updated intentionally with
   evidence).
6. Relevant docs updated: `README.md`, `docs/BUILDING.md`,
   `docs/DEVELOPMENT.md`, `docs/TROUBLESHOOTING.md`, or
   `docs/reconstructed/*`.
7. Do not push unless the user requested it; when asked, push to the configured
   remote/branch (`origin main`) and report the commit hash and verification
   results.
