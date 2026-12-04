---
title: 'One hosted world'
description: 'The Stage 3 inventory refreshed and built'
date: '2026-11-19'
author: Ivan Hawkes
params:
    completionDate: '2026-11-19'
    due: null
    dependencies: null
    references:
        - p2-ep-s3-stage-3-authority-and-commands
---

First refresh the [Stage 3 plan](../../../history/stage-3-authority-plan.md)'s 2026-11-15 inventory
against the Stage 1–2 code, and obtain the user's choice of how a player takes a `playerHome` region
at allocation ([open](../../../history/stage-2-content-plan.md#authoring-decisions-still-open)).

<!--more-->

Add reflected one-world state, distinct accounts/control identities, counters and serialisation;
settle the registry-adapter and capacity-conversion owners, then prove index rebuilding. Commands
and queries live in a game module, not `tools/tui`, so A06 moves the console onto them rather than
rewriting them. Add the TUI-off build to the gate. **Done 2026-11-19**, history.

**Must complete first:** A01

## Record

The user chose how a player takes a home region ([D-075](../../../decision-ledger.md#d-075)) and how
a
server keeps free regions in supply ([D-076](../../../decision-ledger.md#d-076)), and renamed
`EcsWorld` to
`EntityStore`. Stage 3's inventory was refreshed: the engine's archives now write string- and
enumeration-keyed maps, which the plan had listed as missing. The new `world` module puts the hosted
state on the session's `SimWorld` ([registry
owner](../../../history/stage-3-authority-plan.md#registry-owner)):
organisations, regions and their public and household accounts are seeded from the scenario, a
kind is part of every identity so equal text never aliases, and `Identities` saves its counters and
rebuilds its lookup on load, refusing a duplicate (`world`, 6 cases; `host`). The capacity
conversion's owner is settled for A04. `clang-notui` is a gate stage. No Jettison gap.
