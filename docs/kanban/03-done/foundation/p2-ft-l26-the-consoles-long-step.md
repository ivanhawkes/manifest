---
title: 'The console''s long step'
description: 'A long step no longer blocks the console'
date: '2026-11-20'
author: Ivan Hawkes
params:
    completionDate: '2026-11-20'
    due: null
    dependencies: null
    references:
        - p2-ep-s4-the-network-and-stage-4-trading
---

The console's long step ([W15](../../../history/stage-4-trading-plan.md#delivered-w15-2026-11-20),
the user's, 2026-11-20).

<!--more-->

`step 5d` blocks the console and the TUI until it ends, with no progress and no way to stop it, and
Ore to Brine on the manned profile costs 9 min 35 s of a release build (about 25 µs a step). Step
beside the frontend, showing progress and stoppable, and profile where a step's time goes; a
reusable cost found in Jettison's systems is provisioned there.

**Must complete first:** Before the next task that plays a long journey through the console, at the
latest W09's fixture. **Done 2026-11-20**,
[delivered](../../../history/stage-4-trading-plan.md#delivered-l26-2026-11-20).

## Record

On pin `13bd9db`, with one engine provision. `step` runs a slice at a time beside the frontend, with
its progress in the TUI and `stop` to end it ([what it chose and its
evidence](../../../history/stage-4-trading-plan.md#delivered-l26-2026-11-20)). Profiled, a cruising
step was 26 µs, nearly half of it Jettison evaluating a station's orbit once for each entity on its
rails; placed once a body there, it is 13 µs, and `step-budget` fails a release build's step above
half as much again. Asked whether Manifest's systems could run less often for the same results, the
profile said they are under 5% of a step: what costs is the engine's movement.
