---
title: 'Terraforming and a colony''s market'
description: 'A settled world''s environment, market and returns'
date: '2026-12-12'
author: Ivan Hawkes
params:
    completionDate: '2026-12-21'
    due: null
    dependencies:
        - p3-ft-l13-settlement-and-terraforming
    references: null
---

What [L13](p3-ft-l13-settlement-and-terraforming.md) left: terraforming a settled world, and the venue
that puts a colony on a generated world into an economy, so that it buys, sells, earns and pays back.

<!--more-->

**Done when** a colony on a generated world is in an economy, its people buying their needs at a venue there, and
a terraforming project changes its world's environment from delivered goods.

## Built (2026-12-21): a colony's market

As a colony's port on a generated world is built, the world's content grows: the port's venue takes `colony.market`'s
rows, each the colony's region's, and the region joins the scenario's, so it is in the economy as any region is
([D-188](../../../decision-ledger.md#d-188), new best guesses for the user's review; [a company's
colony](../../../economy.md#a-companys-colony)). Its employer makes copper and drinking water and pays wages from the
working capital its company put up, its households buy their needs from the port's broker with their own money, and
their health and happiness follow the economy's rules; its company then delivers only what terraforming uses, and
what terraforming meets of a need its households buy less of. The broker's capital rose from 100,000 to 600,000 so
it bids for a tote of copper; tin is left out of the market. Proved in `content` (the venue's rows, the region added,
an untraded item left out, `colony.market`'s checks) and `company_expeditions` (the market opened in the build's
step and either side of a save; a provision refused and a terraforming good taken; a day short and the sicker, wages
paid; staples bought from the broker and the people recovering; the concession extracted from the port and its
copper sold to the broker there, the company's account rising). No fixture pin moved.

**Exit criterion met:** a colony on a generated world is in an economy, its people buying their needs at a venue
there, and a terraforming project changes its world's environment from delivered goods.

**Left out:** the client knows no site of a generated system yet, so the market is reached from the console and the
protocol; the provisions a colony had at its pair's origin venue stay there, its company's to sell.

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

## Why

L13's Done-when, an uninhabited world settled and grown, needed none of these
([D-170](../../../decision-ledger.md#d-170)): sealed habitats let people live before any terraforming.

**Plan:** [Planetary plan](../../../planetary-development-plan.md#l13)
