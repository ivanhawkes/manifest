---
title: 'The cruise by acceleration'
description: 'A drive''s acceleration profile'
date: '2026-11-20'
author: Ivan Hawkes
params:
    completionDate: '2026-11-20'
    due: null
    dependencies: null
    references:
        - p2-ep-s4-the-network-and-stage-4-trading
---

Cruise by acceleration ([D-090](../../../decision-ledger.md#d-090)).

<!--more-->

Jettison provisions a `CruiseDrive` acceleration profile (a boost for a time split across both ends,
a sustained rate between) with its time and placement, a drive without one cruising as now; the game
mode chooses its cruise model, the Manifest mode authoring a manned and an unmanned profile, given
by a hull's occupants, and Astralis keeping its time-compressed drives. Prove local trips at 2 g, a
long one switching to 1 g after two hours, an unmanned one at 12 g, Astralis's cruise unchanged, and
a save mid-cruise. **Done 2026-11-20**,
[delivered](../../../history/stage-4-trading-plan.md#delivered-w17-2026-11-20), on pin `54fb871`.

**Must complete first:** W05

## Record

On pin `54fb871`, with one engine provision, `Space::CruiseProfile`: a drive's boost, its time and a
sustained acceleration in place of the power law. The Manifest mode gives every hull a manned or an
unmanned profile by its occupants and Astralis keeps its drives ([what it chose and its
evidence](../../../history/stage-4-trading-plan.md#delivered-w17-2026-11-20)). In the engine, a slow
ship chasing a station round its planet need not settle in the cruise's eight solve rounds, so a
profiled cruise searches for the fewest whole steps that cover its course. The user chose that a
hull with its occupants left out, the long-haul trader, cruises manned.
