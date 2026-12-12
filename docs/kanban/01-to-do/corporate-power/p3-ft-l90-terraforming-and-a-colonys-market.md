---
title: 'Terraforming and a colony''s market'
description: 'A settled world''s environment, market and returns'
date: '2026-12-12'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies:
        - p3-ft-l13-settlement-and-terraforming
    references: null
---

What [L13](../../03-done/corporate-power/p3-ft-l13-settlement-and-terraforming.md) left: terraforming a settled world, and the venue
that puts a colony on a generated world into an economy, so that it buys, sells, earns and pays back.

<!--more-->

**Done when** a colony on a generated world is in an economy, its people buying their needs at a venue there, and
a terraforming project changes its world's environment from delivered goods.

## What remains

- **Terraforming:** a world's environment as saved state (none is kept today: a generated region has no
  atmosphere, temperature or water of its own), a project that changes it from delivered goods over time, and
  what a changed environment gives (less life support a person, more growth, farming).
- **The skills as prerequisites:** `data/skill-tree/habitats.yaml`'s habitat and terraform skills are sandbox
  definitions, not a mechanic; L13 needs none of them.
- **A colony's market:** a venue or port site in a generated system, so ships travel into it, its people buy
  their needs with their own money, its employer works and pays them, and their health and happiness follow
  the economy's rules; then a port's concession and extraction there, so a colony pays back. Today its company
  delivers its provisions free and gets nothing back.
- **Settlers and habitat modules on sale:** no market in a played world sells passengers or habitat modules
  yet, so a colony is founded only where a scenario stocks them.

## Why

L13's Done-when, an uninhabited world settled and grown, needed none of these
([D-170](../../../decision-ledger.md#d-170)): sealed habitats let people live before any terraforming.

**Plan:** [Planetary plan](../../../planetary-development-plan.md#l13)

- **One household rule.** A supplied colony's daily consumption (`Concessions.cpp`, L13) copies the trade module's
  household logic; share it from the trade module instead.
