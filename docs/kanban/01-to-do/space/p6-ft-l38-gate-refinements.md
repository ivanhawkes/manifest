---
title: 'Gate licences and standing'
description: 'A licence checked with a clearance'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references: null
---

A licence or standing checked with a gate's clearance, once the game has factions.

<!--more-->

**Done when** it is tested in the `space` suite.

## Must complete first

Settle the licence and standing rules, once the game has factions.

## Built (2026-12-26)

The card's other two refinements, recorded as [D-225](../../../decision-ledger.md#d-225); how they work
is in [space: gates](../../../space.md#gates).

- **Waiting places.** The `gates` system flies a queued ship on autopilot to a place of its own, which
  moves up with the queue, and into the ring once cleared. Destinations and the queue are saved.
- **Giving up.** `Space::ReleaseTransit`, and the player's `Manifest.Travel.LeaveGate` (console
  `leave`), which ends a journey there (`Failure::GateLeft`) so it does not ask again. The answer is the
  existing `TransitLapsed`.
- **No button.** The graphical client has no gate or transit panel to put one on.

**Met** for these two: distinct places clear of the ring and each other, the queue moving up, a place
given up closing the gap, refusals and a replay from a save (`space`); a journey ended (`travel`).

**Plan:** [Space plan](../../../space-plan.md)
