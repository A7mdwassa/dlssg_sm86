# Reverse-Engineering Evidence Ledger

| Area | Evidence |
|---|---|
| Proxy ABI | IDA `.i64` of `version.dll`: `DlssgMod_GetInfo` caller at `sub_180018AF0`, install/loader at `sub_180037800`, struct init `sub_1800136F0`; forwarded export tables from PE export directories of all six shipped proxies (19/182/254/8/22/20 exports). |
| Backend handshake | `sm86_backend.dll` RVA `0x5d480` returns 0/-1, writes size 72, max frames 5, id `dlssg-310.9.16-d3d12-sm86`, runtime SHA and pending/installed fields; `DlssgMod_Install` at `0x5d5a0` validates 80/1/module/nested 44/1. |
| Backend exports | PE export table has 22 named functions; reconstructed backend DLL built with MSVC exports the same 22 names and zero ordinal imports. Option sizes recovered by decompiling each export: Capture 88, CaptureSr 96, Crash 12, DebugOverlay 36, DetailRestore 36, ImageApprox 20/24, Probe 16, Rr 48 abi2, Sr 56 abi2, SrTiers 32, Xefg 28/32, InstallCaptureSr 64+44, InstallDebugOverlay 96+44, InstallFrameTiming 80+44, InstallRr/InstallSr 80, Stats size 104 (`SM86Bridge_GetStats` at `0x5ec00`). |
| Runtime profiles | Backend `.rdata` table at RVA `0x20AE40` (310.9.1) and `0x20AF18` (310.9.16), stride `0xD8` (two 216-byte entries); SHA/version strings and 50 dwords dumped byte-for-byte. Known RVAs match docs (uirParam 0x33e80/0x342b0, presetSelect 0x340e0/0x344f0, populate 0x165d0/0x166d0, getSM 0x1b6c0/0x1b7d0, hookMinimum 0x13eb0/0x13fc0). |
| Pack metadata | PE resources parsed by stdlib extractor: `fg_kernels.dll` MANIFEST plain JSON 113,773 bytes; SR/RR MANIFEST+INDEX; XeSS MANIFEST/PERF/15 and 627 named resources; extracted JSON checked by hash tests. |
| Events / strings | Backend scout extracted RTTI (`nlohmann::json_abi_v3_11_2`, `fgPack`, `srPack`, `kernelSet`), event names (`fg_gate_*`, `sr_*`, `rr_*`, `xefg_*`, capture/timing/debug events), status codes (`0xbad00001`, `0xbad0000b`, `0xbad0000c`, `0xe0d55001`) and HUD format tokens. `tests/python/test_diag_catalog.py` verifies 81 event strings exist in shipped backend/proxy binaries. |
| Binary discrepancies | Binary `ModTuningOptions` default `marker_scale` is 3 (init `sub_1800136F0` and parser fallback), while older INSTALL prose says 2; binary/README use 3. Binary accepts `Auto-INT8`/`Auto-PERF` and `Tier*` SR overrides while INSTALL prose says removed; `version.dll` strings and README confirm the binary behavior. `dinput8.dll` exports 8 names (PE table) even if prose rounds alternatives differently. |
| Tests adapted for Windows | MSVC-wine run caught three real portability issues: dangling reference in `CHECK_EQ` macro, backslash path check in kernel-set directory security guard, and open-file removal in log test. All fixed; 97 native tests pass under Linux GCC and Windows MSVC. |
| Pre-boot loader-lock abort (2026-12-16) | Heroic launch log showed unhandled C++ exception `e06d7363` in `VERSION.dll` -> CRT fast-fail `c0000409` at RVA `0x6bd6d`; decoded ThrowInfo pointed to `std::system_error` from CRT narrow path/file handling. Minimal repro (`LoadLibraryW(proxy)` then unrelated `LoadLibraryW`) reproduced it: first hook unconditionally ran lazy settings init under loader lock, hashing `version.dll` via `std::ifstream(std::string)` before logging could start. Fixed by classifying requests before settings init, replacing Windows hash/log file paths with explicit UTF-8→UTF-16 + Win32 APIs (`CreateFileW`/`ReadFile`/`WriteFile`/`CreateDirectoryW`), and exception barriers on all LoadLibrary hooks. Verified with minimal repro, 2 new Windows regression tests, and an actual Heroic launch where `007FirstLight.exe` continued into D3D12 rendering. |

## Explicit limitations

- Some opaque C++ identifiers (anonymous-namespace functions, CRT/STL internals,
  stripped local variable names) are not recoverable; behavior and file names
  follow documented source layout and binary contracts.
- Runtime profile `rva_*` fields not named in docs keep offset-derived names.
- Generated XeSS dispatch groups are reconstructed from manifest base names and
  documented routing rules; the private `xe_graph.inc` generator/dispatch
  sequence is not byte-identically recoverable. Routing and descriptor tables
  are covered by tests against extracted metadata and documented dispatch IDs.
