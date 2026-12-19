# Documentation Index

This directory mixes recovered/original release documentation with new
repository-focused guides. Start with the table below depending on your goal.

| Document | Audience | Contents |
|---|---|---|
| [`../README.md`](../README.md) | Everyone | Repository overview, quick commands, release modes, verification status |
| [`../AGENTS.md`](../AGENTS.md) | AI agents / contributors | Mandatory rules, workflows, commands, review checklist |
| [`BUILDING.md`](BUILDING.md) | Builders/contributors | Toolchains, portable tests, Windows PE tests, release trees, pinned hashes, caches |
| [`DEVELOPMENT.md`](DEVELOPMENT.md) | Developers | Architecture, data flow, module map, contracts, generated tables, change recipes |
| [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md) | Builders/testers | Build/runtime/log diagnostics and common failure modes |
| [`USER_GUIDE.en.md`](USER_GUIDE.en.md) · [`USER_GUIDE.zh-CN.md`](USER_GUIDE.zh-CN.md) | End users | Archived v0.4.3-bugfix2 release notes, feature matrix, install/config/HUD guide |
| [`INSTALL.en.md`](INSTALL.en.md) · [`INSTALL.md`](INSTALL.md) | End users | Complete INI key reference, runtime/kernel layout, logging and compatibility notes |
| [`ARCHITECTURE.md`](ARCHITECTURE.md) | Advanced developers | Original detailed execution architecture (Chinese), route flags, hook/fusion behavior, frame timing |
| [`CAPTURE.md`](CAPTURE.md) · [`CAPTURE_SR.md`](CAPTURE_SR.md) | Advanced developers | Frame-generation and SR/RR capture contracts, offline replay/capture options |
| [`PROJECT.md`](PROJECT.md) | Developers | Original project structure/build options (Chinese) plus repository addendum |
| [`SIGNING.md`](SIGNING.md) | Release managers | Optional Authenticode signing and test-certificate flow |
| [`reconstructed/CONTRACTS.md`](reconstructed/CONTRACTS.md) | Developers/reviewers | Recovered ABI, INI, runtime, routing, pack, bridge and diagnostic invariants |
| [`reconstructed/EVIDENCE.md`](reconstructed/EVIDENCE.md) | Reviewers | Reverse-engineering evidence ledger and explicit limitations |
| [`reconstructed/PACK_FORMATS.md`](reconstructed/PACK_FORMATS.md) | Format implementers | FG/SR/RR/XeSS pack resources, metadata counts, validation reasons |
| [`reconstructed/FIDELITY.md`](reconstructed/FIDELITY.md) | Reviewers | Latest static fidelity check report (29/29) |
| [`reconstructed/PORTABILITY.md`](reconstructed/PORTABILITY.md) | Testers/reviewers | Linux/MSVC-Wine results, live Proton/Wine game runs, unverified areas |
| [`../generated/metadata/README.md`](../generated/metadata/README.md) | Maintainers | Generated JSON catalog descriptions, digests, regeneration command |
| [`../tests/golden/README.md`](../tests/golden/README.md) | Test maintainers | Pinned export/ABI surface and golden-file rules |
| [`../alternatives/README.md`](../alternatives/README.md) | End users | Chinese notes for choosing alternative proxy filenames |
| [`superpowers/specs/2026-12-16-dlssg-sm86-source-reconstruction-design.md`](superpowers/specs/2026-12-16-dlssg-sm86-source-reconstruction-design.md) · [`superpowers/plans/2026-12-16-dlssg-sm86-source-reconstruction.md`](superpowers/plans/2026-12-16-dlssg-sm86-source-reconstruction.md) | Maintainers/historians | Approved reconstruction design and implementation plan |

## Suggested reading paths

### I want to build and run tests

1. [`../README.md`](../README.md) quick build section.
2. [`BUILDING.md`](BUILDING.md) prerequisites and commands.
3. [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md) if a build or script fails.

### I want to modify proxy/backend behavior

1. [`../AGENTS.md`](../AGENTS.md) constraints and pre-commit checklist.
2. [`DEVELOPMENT.md`](DEVELOPMENT.md) architecture and change recipes.
3. [`reconstructed/CONTRACTS.md`](reconstructed/CONTRACTS.md) + [`reconstructed/EVIDENCE.md`](reconstructed/EVIDENCE.md)
   for invariants and source-of-truth decisions.
4. [`ARCHITECTURE.md`](ARCHITECTURE.md) for deeper original behavior notes.

### I want to use the mod in a game

1. [`USER_GUIDE.en.md`](USER_GUIDE.en.md) or [`USER_GUIDE.zh-CN.md`](USER_GUIDE.zh-CN.md).
2. [`INSTALL.en.md`](INSTALL.en.md) or [`INSTALL.md`](INSTALL.md) for all INI keys.
3. [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md) for logs and runtime-hash issues.

### I want to audit the reconstruction

1. [`reconstructed/CONTRACTS.md`](reconstructed/CONTRACTS.md)
2. [`reconstructed/EVIDENCE.md`](reconstructed/EVIDENCE.md)
3. [`reconstructed/PACK_FORMATS.md`](reconstructed/PACK_FORMATS.md)
4. [`reconstructed/FIDELITY.md`](reconstructed/FIDELITY.md)
5. [`reconstructed/PORTABILITY.md`](reconstructed/PORTABILITY.md)

## Language and provenance notes

- Original shipped documentation is retained in Chinese and/or English as it was
  published; archived package READMEs were moved to `docs/USER_GUIDE.*` so the
  repository root `README.md` can describe the source tree/build workflow without
  losing the end-user manual.
- Text under `docs/reconstructed/` and the new repository guides describe how
  this Python/C++ reconstruction differs from the shipped binaries and what was
  verified on the current host.
- Paths under `dlssg_sm86/`, `version.dll`, and `alternatives/*.dll` are local
  reference inputs/assets and are intentionally gitignored; docs may refer to
  them even on a fresh clone without those files present.
