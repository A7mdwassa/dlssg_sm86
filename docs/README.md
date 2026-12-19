# Documentation Index

Start with the table below depending on your goal.

| Document | Audience | Contents |
|---|---|---|
| [`../README.md`](../README.md) | Everyone | Repository overview, quick commands, release modes, verification status |
| [`../AGENTS.md`](../AGENTS.md) | AI agents / contributors | Mandatory rules, workflows, commands, review checklist |
| [`BUILDING.md`](BUILDING.md) | Builders/contributors | Toolchains, portable tests, Windows PE tests, release trees, pinned hashes, caches |
| [`DEVELOPMENT.md`](DEVELOPMENT.md) | Developers | Architecture, data flow, module map, contracts, generated tables, change recipes |
| [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md) | Builders/testers | Build/runtime/log diagnostics and common failure modes |
| [`reconstructed/CONTRACTS.md`](reconstructed/CONTRACTS.md) | Developers/reviewers | Recovered ABI, INI, runtime, routing, pack, bridge and diagnostic invariants |
| [`reconstructed/EVIDENCE.md`](reconstructed/EVIDENCE.md) | Reviewers | Binary evidence ledger and explicit reconstruction limitations |
| [`reconstructed/PACK_FORMATS.md`](reconstructed/PACK_FORMATS.md) | Format implementers | FG/SR/RR/XeSS pack resources, metadata counts, validation reasons |
| [`reconstructed/FIDELITY.md`](reconstructed/FIDELITY.md) | Reviewers | Latest static fidelity check report (29/29) |
| [`reconstructed/PORTABILITY.md`](reconstructed/PORTABILITY.md) | Testers/reviewers | Linux/MSVC-Wine results, live Proton/Wine game runs, unverified areas |
| [`../generated/metadata/README.md`](../generated/metadata/README.md) | Maintainers | Generated JSON catalog descriptions, digests, regeneration command |
| [`../tests/golden/README.md`](../tests/golden/README.md) | Test maintainers | Pinned export/ABI surface and golden-file rules |
| [`../config/dlssg_sm86.ini`](../config/dlssg_sm86.ini) | Users/builders | Factory configuration defaults |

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

### I want to configure or diagnose a game setup

1. [`../config/dlssg_sm86.ini`](../config/dlssg_sm86.ini) for factory defaults and key names.
2. [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md) for logs, proxy selection, runtime-hash checks, and diagnostics.
3. [`../README.md`](../README.md) for release-tree layout and build modes.

### I want to audit the reconstruction

1. [`reconstructed/CONTRACTS.md`](reconstructed/CONTRACTS.md)
2. [`reconstructed/EVIDENCE.md`](reconstructed/EVIDENCE.md)
3. [`reconstructed/PACK_FORMATS.md`](reconstructed/PACK_FORMATS.md)
4. [`reconstructed/FIDELITY.md`](reconstructed/FIDELITY.md)
5. [`reconstructed/PORTABILITY.md`](reconstructed/PORTABILITY.md)

## Provenance notes

- The repository-focused guides (`README.md`, `AGENTS.md`, `BUILDING.md`,
  `DEVELOPMENT.md`, `TROUBLESHOOTING.md`) describe the current source tree,
  build/release scripts, and testing workflow.
- `reconstructed/` contains the binary contracts, metadata formats, evidence
  ledger, static fidelity report, and portability/verification status recovered
  during reconstruction.
- Paths under `dlssg_sm86/`, `version.dll`, and `alternatives/*.dll` are local
  reference inputs/assets and are intentionally gitignored; docs may refer to
  them even on a fresh clone without those files present.
