---
title: 'Station upgrades'
description: 'A station''s own tech tree, by its operator'
date: '2026-12-24'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references: 
        - p0-ft-l113-the-shipyard-upgrades-screen
---

A station's own tech tree, bought by whoever operates it, and its window among the skill trees'
([L113](../../02-in-progress/graphical-client/p0-ft-l113-the-shipyard-upgrades-screen.md)).

<!--more-->

## What remains

The user asked for a screen for it on 2026-12-24, but a station has nothing to upgrade in the hosted game: the shipyards' skills
(`data/skill-tree/shipyards.yaml`: Dry Dock, Outfitting Lines, Refit Docks, Modular Hull Production) act in the
[sandbox](../../../sandbox.md) alone. The mechanic comes first, then its window.

## Waiting on the user

**What a station's upgrades do, and what they cost.** Proposed, by the lead: the operator buys them, paid in goods delivered to
the station as a [port's](../../../stations.md#port-construction) are. *Outfitting Lines*: ships' upgrades are sold only where a station
has them, its operator taking a share of the price. *Refit Docks*: those upgrades cheaper there. *Dry Dock*: hulls sold there, with
[L48](../ships-and-drives/p7-ft-l48-buying-and-selling-ships.md). *Warehousing*, a new skill: more space for consigned goods and more fees.
The scenarios' highports would start with Outfitting Lines.
