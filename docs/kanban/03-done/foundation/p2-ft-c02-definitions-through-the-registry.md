---
title: 'Definitions through the registry'
description: 'Reflected definitions and their packaging'
date: '2026-11-18'
author: Ivan Hawkes
params:
    completionDate: '2026-11-18'
    due: null
    dependencies: null
    references:
        - p2-ep-s2-stage-2-validated-content
---

Add reflected engine-readable definitions, generated record packaging and equivalence checks; define
the canonical manifest/fingerprint builder and preserve exact price text and IDs/selections.

<!--more-->

**Done 2026-11-18**, session handoff.

**Must complete first:** C01

## Record

The six definition types load through `Jettison::Sim::DefinitionRegistry` from records that
`data/build.sh` writes, and the canonical content manifest is defined; what was built is recorded
in the [schema contract](../../../history/stage-2-content-plan.md#records) and under
[content identity](../../../history/stage-2-content-plan.md#content-identity). Nothing consumes the
records yet:
the host, the TUI and the model still read `core-config` through the legacy loaders, which C03
moves and retires. No Jettison gap: the SDK's Reflect, Serialise, Sim and Vfs at pin `e53681e`
cover it, and are now in the SDK import's required list.

Evidence, on Lythir, 24 build and test jobs, 16 tidy: `./scripts/ci.sh --werror --asan --tidy`
passed 22 of 22 in each of `clang-debug`, `clang-release` and `clang-asan`, with the new `content`
(10 cases, 4757 assertions) and `packaging` suites, and tidy clean. The `sim` replay hashes did not
move: no generator reads the records yet.
