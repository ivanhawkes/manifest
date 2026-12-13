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

- **A colony's market:** its people buy their needs at their port with their own money, its employer works and pays
  them, and their health and happiness follow the economy's rules; and the port's concession, extraction and market
  pay its company back, end to end. Today its company delivers its provisions free. The client knows no site of a
  generated system yet.

## Built (2026-12-13): a colony's port

A generated system's planets have a port site each, where a company builds a port over its colony, putting up its
market's working capital with the cost, and ships fly there and back through its pair
([D-184](../../../decision-ledger.md#d-184), new best guesses for the user's review; [stations: port
construction](../../../stations.md#port-construction)). Each world reads its systems, galaxy and venues in a content
set of its own, which grows as it generates them ([the content a world grows](../../../world.md#the-content-a-world-grows)).
Proved in `company_expeditions`: the site refused without a founded colony, delivered at the pair's origin alone, all
held given back when it is abandoned or expires, built and paid into once either side of a save, and a flight there
and back.

## Built (2026-12-13): terraforming

A founded colony terraforms its generated world from delivered goods, the atmosphere and then the biosphere, and needs
less water and food and grows faster as it does ([D-183](../../../decision-ledger.md#d-183), best guesses for the user's
review; [a company's colony](../../../economy.md#a-companys-colony)). Proved in `company_expeditions`: a day's goods are
a day's work and a day short of one does none, a stage's end is logged and its goods then refused, and with one stage
done and half the next the people use that much less water and food and grow by that much more. The console's
`concession state` and the client's `frontier` screen show how far it is, and the screen now delivers to a founded
colony too, which only the console could. The skills are no prerequisite.

## Built (2026-12-13): settlers on sale

The user's ruling of 2026-12-13: build the settlers part now.

- **Settlers and habitat modules on sale** ([D-177](../../../decision-ledger.md#d-177), best guesses for the user's
  review): the stargates world's eight regions of 25 thousand people written or more sell settlers and habitat modules
  at their highports, and stock the rest of `colony.inputs`, so a colony is founded from one market
  (`colonyGoods`, `data/build.sh`). The employer makes settlers from the land and the region loses them as a batch
  is finished, never below `colony.emigrationFloor` (50,000); the user chose emigration from the core worlds, where
  D-161 had no region lose people. Proved in `trade` (a region loses a batch's people, keeps its floor, and medical
  supplies cost it none) and in `company_expeditions` (a player buys every input at Bifrost's market, loads, delivers
  and founds a colony, no cargo put aboard by hand, Bifrost's people fallen and above its floor).
- **One household rule:** `Trade::Eaten` (`Economy.h`) is the one rule a household eats a need by; the trade
  module's households and a supplied colony's people (`Concessions.cpp`) both call it.
- Left in this card: a colony's market, so its Done-when is not met.

## Why

L13's Done-when, an uninhabited world settled and grown, needed none of these
([D-170](../../../decision-ledger.md#d-170)): sealed habitats let people live before any terraforming.

**Plan:** [Planetary plan](../../../planetary-development-plan.md#l13)
