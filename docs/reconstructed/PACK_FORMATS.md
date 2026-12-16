# Pack Formats and Generated Metadata

## Frame-generation pack (`fg_kernels.dll`)

- Resource `10/MANIFEST/1033` is plain JSON (113,773 bytes, SHA-256
  `327a4619aefbe7f3e061f2b84d6662058d95c1e4780591b9866c96f9e1877bee`).
- Extracted metadata: `generated/metadata/fg_manifest.json` and resource catalog
  `fg_catalog.json`. Counts: 71 kernels, 460 images, 34 variants, 7 patches,
  3 approximate rows, 0 detail rows, 567 numeric resources.
- Tool `dlssg fg kernel pack`, schema 1, fusion_abi 1, model `310.9.16`, pack id
  `fg-kernels 310.9.16 256ac6076ff8`.
- Kernel recognition is by `(bytes, sha256)` blob identity, never by runtime
  RVA. Resource IDs remain in the documented ranges (SM86 1000+/2000+,
  optimized variants 3000+/4000+, SM75 6000+/7000+, image patches 9000+/9100+,
  variants 10000+/11000+, SM75 patches 13000+/13100+).

## SR pack (`sr_kernels.dll`)

- Resources `MANIFEST` (248,391 bytes; SHA-256 `9bfb9581…3753` as resource;
  extracted file SHA-256 `9ef78328…95a3`) and `INDEX` (4,724 bytes; SHA-256
  `0f48c507…ece`). Named-resource language is `0`.
- Tool `dlssg sr kernel pack`, schema 2, runtime SHA-256 `858ccff9…b4f2`.
  Eight sets: `set_sm_75`, `set_sm_86`, `set_sm_75_mvhi_hdr`,
  `set_sm_86_mvhi_hdr`, `set_sm_75_perf`, `set_sm_86_perf`,
  `set_sm_75_mvhi_hdr_perf`, `set_sm_86_mvhi_hdr_perf`. Resources may be zlib
  compressed (`encoding:"zlib"`, `stored_bytes`).
- Gate summary in INDEX (`size, abi, gate_summary`) lists allowed SM, runtime
  SHA, network and preset families without loading every set.

## RR pack (`rr_kernels.dll`)

- Resources `MANIFEST` (61,984 bytes) and `INDEX` (2,285 bytes). Pack id
  `rr-kernels e978b03407d9`, tool `dlssg rr kernel pack`, schema 2, runtime
  `8be37e0d…b3cbf` (310.9.0.0), network `rr2`, feature 13, sets `set_sm_86`,
  `set_sm_86_perf`, `set_sm_75`, `set_sm_75_perf`. This release ships the pack
  DLL instead of the older loose `rr/index.json` + set directories; the reader
  also supports the directory layout and is tested with synthetic fixtures.

## XeSS-FG pack (`xefg_kernels.dll`)

Three named resources (all language 0):
- `MANIFEST`: 56,894 bytes, 361 files, model `xess-fg 1.3.1.78 model 18`,
  61 shaders, 204 CUDA images, 96 weights.
- `MANIFEST_PERF`: 8,600 bytes, 54 files (50 CUDA + 4 weights).
- `MANIFEST15`: 36,067 bytes, 230 files, model 15 (MFG-Unlocker 1.6.0 port),
  53 shaders, 69 CUDA images, 108 weights.

Total named resources in the pack catalog: 627. `xe_assets.inc`,
`xe_cuda.inc`, `xe_graph.inc`, and `xefg_dxil_shaders.h` are generated
deterministically by `scripts/generate_xefg_tables.py` from these manifests
(208 weight rows, 323 CUDA rows, 98 dispatch base groups). `.bw` Blackwell PTX
images: 21 in model18, 9 own in model15.

## Validation reasons

Strict readers in `src/pack/` reject whole packs with structured reasons:
`unmappable`, `manifest_missing`, `manifest_parse`, `tool`, `schema`,
`fusion_abi`, `model`, `structure`, `detail_constants`, `missing_resource`,
`resource_size`, `index`, `set`, `device_sms`, path traversal/backslash/
drive-qualified paths, duplicate names and digest mismatches. The Python
extractor independently validates resource sizes, SHA-256s and JSON shape.
