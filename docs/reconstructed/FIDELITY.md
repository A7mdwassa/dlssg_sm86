# Static Fidelity Report

Overall: **PASS** (29/29 checks)

| Check | Result | Detail |
|---|---|---|
| `proxy_surface:version` | PASS | 19 exports |
| `proxy_surface:winmm` | PASS | 182 exports |
| `proxy_surface:dbghelp` | PASS | 254 exports |
| `proxy_surface:dinput8` | PASS | 8 exports |
| `proxy_surface:dxgi` | PASS | 22 exports |
| `proxy_surface:d3d12` | PASS | 20 exports |
| `proxy_forwarders_generated` | PASS | generate_proxy: all six proxy forward tables match shipped PE exports |
| `backend_export_surface_source` | PASS | all 22 exports declared |
| `backend_export_surface_reference` | PASS | 22 exports |
| `reference_backend_zero_ordinal_imports` | PASS | ordinal imports checked |
| `backend_built_exports` | PASS | 22 exports |
| `backend_built_zero_ordinal_imports` | PASS | ordinal imports checked |
| `proxy_built_exports:version` | PASS | 19 exports |
| `proxy_built_zero_ordinal_imports:version` | PASS | ordinal imports checked |
| `proxy_built_exports:winmm` | PASS | 182 exports |
| `proxy_built_zero_ordinal_imports:winmm` | PASS | ordinal imports checked |
| `proxy_built_exports:dbghelp` | PASS | 254 exports |
| `proxy_built_zero_ordinal_imports:dbghelp` | PASS | ordinal imports checked |
| `proxy_built_exports:dinput8` | PASS | 8 exports |
| `proxy_built_zero_ordinal_imports:dinput8` | PASS | ordinal imports checked |
| `proxy_built_exports:dxgi` | PASS | 22 exports |
| `proxy_built_zero_ordinal_imports:dxgi` | PASS | ordinal imports checked |
| `proxy_built_exports:d3d12` | PASS | 20 exports |
| `proxy_built_zero_ordinal_imports:d3d12` | PASS | ordinal imports checked |
| `generated_metadata_hashes` | PASS | all metadata digests match |
| `xefg_generated_tables` | PASS | xefg generated tables in sync (4 files) |
| `factory_ini_matches_config` | PASS | config/dlssg_sm86.ini equals shipped factory INI |
| `event_catalog_in_release` | PASS | 81 events |
| `no_tracked_binaries` | PASS | clean |

GPU/hooking/capture execution is not covered by this static report; see `PORTABILITY.md` for the residual runtime gaps.
