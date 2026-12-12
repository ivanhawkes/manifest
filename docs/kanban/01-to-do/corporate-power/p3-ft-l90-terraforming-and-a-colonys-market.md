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

## Built (2026-12-13): settlers on sale

The user's ruling of 2026-12-13: build the settlers part now; terraforming and a colony's own market stay above.

- **Settlers and habitat modules on sale** ([D-176](../../../decision-ledger.md#d-176), best guesses for the user's
  review): the stargates world's eight regions of 25 thousand people written or more sell settlers and habitat modules
  at their highports, and stock the rest of `colony.inputs`, so a colony is founded from one market
  (`colonyGoods`, `data/build.sh`). The employer makes settlers from the land and the region loses them as a batch
  is finished, never below `colony.emigrationFloor` (50,000); the user chose emigration from the core worlds, where
  D-161 had no region lose people. Proved in `trade` (a region loses a batch's people, keeps its floor, and medical
  supplies cost it none) and in `company_expeditions` (a player buys every input at Bifrost's market, loads, delivers
  and founds a colony, no cargo put aboard by hand, Bifrost's people fallen and above its floor).
- **One household rule:** `Trade::Eaten` (`Economy.h`) is the one rule a household eats a need by; the trade
  module's households and a supplied colony's people (`Concessions.cpp`) both call it.
- Left in this card: terraforming, the skills as prerequisites and a colony's market, so its Done-when is not met.

## Why

L13's Done-when, an uninhabited world settled and grown, needed none of these
([D-170](../../../decision-ledger.md#d-170)): sealed habitats let people live before any terraforming.

**Plan:** [Planetary plan](../../../planetary-development-plan.md#l13)

