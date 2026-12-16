# Generated pack metadata

These JSON files are extracted from the shipped, unmodified resource packs in a
matching release package (`DLSSG_RELEASE_ROOT` / `--release-root`). They contain
manifests, indexes, pack descriptors, resource identifiers, sizes and SHA-256
digests only. No kernel bodies, shader bytecode, weights or DLL files are copied
into the repository.

Regenerate them from a release root:

```sh
DLSSG_RELEASE_ROOT=/path/to/dlssg-release-0.4.3-bugfix2-x64 \
python3 scripts/extract_release_metadata.py \
  --release-root "$DLSSG_RELEASE_ROOT" \
  --out generated/metadata \
  --header src/backend/generated/pack_metadata.h
```

The script uses only the Python standard library. It parses PE32/PE32+ resource
directories (including named RCDATA resources), validates FG/SR/RR/XeSS
manifests, indexes, set summaries and compressed resources, and serializes JSON
with sorted keys and deterministic indentation. Re-running it against the same
release produces byte-identical output.

## Files

| File | Contents |
|---|---|
| `summary.json` | Pack/package digests, pack counts and SHA-256 of every generated metadata file |
| `fg_manifest.json` | FG kernel pack `MANIFEST` (`310.9.16`, schema 1, fusion ABI 1) |
| `fg_catalog.json` | Catalog of all 567 numeric RCDATA resources (460 referenced by the manifest, 107 retired/unreferenced) with sizes and SHA-256 |
| `sr_manifest.json` / `sr_index.json` | SR kernel pack `MANIFEST` and `INDEX` (schema 2 / packet index schema 1) |
| `sr_catalog.json` | Catalog of the 636 SR resources, stored and decoded sizes/SHA-256, compression encoding |
| `rr_manifest.json` / `rr_index.json` | RR kernel pack `MANIFEST` and `INDEX` |
| `rr_catalog.json` | Catalog of the 139 RR resources |
| `xefg_manifest.json` | XeSS-FG model 18 `MANIFEST` (361 entries) |
| `xefg_manifest15.json` | XeSS-FG model 15 `MANIFEST15` (230 entries) |
| `xefg_manifest_perf.json` | XeSS-FG `MANIFEST_PERF` (54 entries) |
| `xefg_catalog.json` | Catalog of all 627 named RCDATA resources with sizes, SHA-256 and referencing manifests |

Extracted release digests (`dlssg-release-0.4.3-bugfix2-x64`):

| Pack | Bytes | SHA-256 |
|---|---:|---|
| `dlssg_sm86/kernels/fg_kernels.dll` | 19,995,936 | `1b98a185873edefbfac0fbc2874b1da85289b84c963d340f87c7cc5e7eaff7b3` |
| `dlssg_sm86/sr/sr_kernels.dll` | 24,449,824 | `da77fb2ee39137145545511b68a179c85942b32615ddc615dcc4807a9c48801c` |
| `dlssg_sm86/rr/rr_kernels.dll` | 7,882,528 | `66450c1e516c8341323adb95eb4b872b8165ee6bec0edc0c7919368c94d4cc7a` |
| `dlssg_sm86/xefg/xefg_kernels.dll` | 24,363,296 | `00bf4d9a07ba9e855c9af2cdf76037c55ed14ab42a19e7f78917413ca846e73f` |

Key resource digests:

| Resource | SHA-256 |
|---|---|
| FG `MANIFEST` | `327a4619aefbe7f3e061f2b84d6662058d95c1e4780591b9866c96f9e1877bee` |
| SR `MANIFEST` | `bd1130a9c94086452d2e362d0932d5c627a9fce5455166e1cd960b5f780cefa4` |
| SR `INDEX` | `0f48c50722b13be42a0835bd90c30bcb5ec31fd41009e9056e63b55ae090fece` |
| RR `MANIFEST` | `9bfb9581618cfea918fa57876549a55a69b9bc378f7d10c4ae7226deb90a3753` |
| RR `INDEX` | `ff6040bcee09fbdd792f4a57b0ccab410f1b073d07a60b422ab0994889004eee` |
| XeSS `MANIFEST` | `91dba35ba42972200b5f9585266ac1118b193a0c55b1f5ab8396a1181f21cda2` |
| XeSS `MANIFEST_PERF` | `f893ff9b31c58ca1e3335ac3d34219a94479abb9eacf77faa5eb209615da8337` |
| XeSS `MANIFEST15` | `2d2360a3f7e3504041c15cd66ef50210bc7815d211232d301bd14296b909282f` |

`src/backend/generated/pack_metadata.h` embeds the metadata-file hashes, pack
descriptors, FG kernel descriptors, SR/RR set descriptors and the XeSS named
resource catalog so portable C++ tests and runtime diagnostics can refer to the
release metadata without reading the release DLLs.
