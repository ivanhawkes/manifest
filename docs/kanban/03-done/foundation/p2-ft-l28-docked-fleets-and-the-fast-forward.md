---
title: 'Docked fleets and the fast-forward'
description: 'Docked fleets'' observations refreshed'
date: '2026-11-21'
author: Ivan Hawkes
params:
    completionDate: '2026-11-21'
    due: null
    dependencies: null
    references:
        - p2-ep-s4-the-network-and-stage-4-trading
---

Docked fleets and the fast-forward (the user's, 2026-11-21, booked straight after W10).

<!--more-->

`manifest.observe` refreshes every docked fleet's venues each step, so no step is passed over while
any ship is docked, and W10's NPC and blocked jobs wait docked. Examine how a live report can change
only when its market does (its book, its sales window's edge, a docking or a departure), with
observation's quiet naming that step and its skip keeping the reports to the bits stepping gives;
implement it, or record why not and what it costs. Its evidence is W10's zero-client run in the
`fixture` suite, a blocked job's docked wait passed over.

**Must complete first:** W10. **Done 2026-11-21**,
[delivered](../../../history/stage-4-trading-plan.md#delivered-l28-2026-11-21).

## Record

On pin `264a933`, with no engine edit. Observation's skip captures each docked fleet's venue at the
last step passed over, and its quiet asks for no step, so a docked wait is passed over ([what it
chose and its evidence](../../../history/stage-4-trading-plan.md#delivered-l28-2026-11-21)): an hour
docked at Brine is 6 calls, from 3,600. The evidence the row named, W10's zero-client run, cannot
show it: each docked wait there falls while the other ship is steered in a station's frame, which
runs every step, so the fixture's cruise test holds the evidence instead.
