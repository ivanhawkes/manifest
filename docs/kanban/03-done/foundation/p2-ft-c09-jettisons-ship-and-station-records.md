---
title: 'Jettison''s ship and station records'
description: 'Ship and station definitions shared'
date: '2026-11-19'
author: Ivan Hawkes
params:
    completionDate: '2026-11-19'
    due: null
    dependencies: null
    references:
        - p2-ep-s2-stage-2-validated-content
---

Share Jettison's ship and station definitions
([plan](../../../history/small-trader-and-docking-plan.md#shared-ship-and-station-definitions-c09-done-2026-11-19)):
pad classes, a dock hull for each hull with the starter a skiff, venues naming station layouts, and
the engine's fit rule without a world.

<!--more-->

**Done 2026-11-19**,
[plan](../../../history/small-trader-and-docking-plan.md#shared-ship-and-station-definitions-c09-done-2026-11-19).

**Must complete first:** C05

## Record

[D-062](../../../decision-ledger.md#d-062), built as the
[plan](../../../history/small-trader-and-docking-plan.md#shared-ship-and-station-definitions-c09-done-2026-11-19)
records. The user selected the long-haul trader as a frigate, the sample's 56 x 28 x 14 m
transport, and the compact single-seat as a provisional 6 x 4 x 1.8 m skiff until W05, and allowed
`Jettison::Dock` (with its ai, physics and spatial) into the content module. One Jettison gap: the
fit rule without a world, `Dock::Fits` over `PadClasses`, provisioned in Jettison `15e2561` (its
history, "Content pipeline: fit without a world"), and the pin moved to it. The shell files did not
change.

Evidence, on Lythir: `./scripts/ci.sh --werror --asan --tidy` passed 21 of 21 in each of
`clang-debug`, `clang-release` and `clang-asan` against the fetched pin, and tidy clean. `content`
refuses each broken dock record, the missing dock hull either way, an unknown layout and a home
whose station the starter does not fit, and fits each hull to the highport's pads.
