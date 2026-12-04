---
title: 'The complete trading fixture'
description: 'Buy to upgrade through public commands'
date: '2026-11-20'
author: Ivan Hawkes
params:
    completionDate: '2026-11-20'
    due: null
    dependencies: null
    references:
        - p2-ep-s4-the-network-and-stage-4-trading
---

Prove the complete public-command buy → load → travel → dock → unload → sell → upgrade fixture,
including directory/pack and cross-build replay.

<!--more-->

**Done 2026-11-20**, [delivered](../../../history/stage-4-trading-plan.md#delivered-w09-2026-11-20).

**Must complete first:** W04, W05, W06, W07, W08

## Record

On pin `13bd9db`, with no engine edit. The `fixture` suite plays one command stream on the trading
scenario from purchase to upgrade, checking every step that credits and goods move only by the
upgrade, provisioning, delivered batches and the households' use, and runs it saved in flight,
replayed and from the pack ([what it chose and its
evidence](../../../history/stage-4-trading-plan.md#delivered-w09-2026-11-20)). Two things the plan
had not foreseen: a batch is about a day, so the suite shortens it with an overlay of its own to see
production within the loop; and the trading fixture sold no oxygen or cartridges, so Ore now makes
them and Brine wants them. No suite had a refused cruise, which `travel` now has.
