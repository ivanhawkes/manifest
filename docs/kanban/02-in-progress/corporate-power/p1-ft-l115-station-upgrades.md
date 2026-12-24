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
([L113](../../03-done/graphical-client/p0-ft-l113-the-shipyard-upgrades-screen.md)).

<!--more-->

## What remains

The rules are built (below); the window is not. The Stations window goes third among the skill trees', with the stations the
player operates and those their ships are docked at, each upgrade's goods as "have / need" and its refusals, and Warehousing's
name and text in the four languages. The ship window shows the price at the docked station (`Company::UpgradePrice`) and says
when it has no Outfitting Lines: until then a purchase elsewhere is only refused `WrongVenue`.

## Built (2026-12-24)

- A private port's takings, which nothing ever paid out, go to its company as each day ends
  ([stations](../../../stations.md#port-construction)).
- The yards' tree has Outfitting Lines at its root and the new Warehousing; four offers are a station's, priced in goods, and a
  scenario's venue authors what its station starts with.
- `Manifest.Company.UpgradeStation` buys a tier with goods the operator's company holds at the station; the upgrades are the
  station's whoever runs it next, in the snapshot for every player, and in the console's `port upgrade` and `port sites`
  ([station upgrades](../../../stations.md#station-upgrades), [D-206](../../../decision-ledger.md#d-206)).
- Ships' upgrades are sold only at Outfitting Lines, a fifth of the price the operator's, a tenth cheaper at Refit Docks.
- Each tier of Warehousing adds a market's consignment caps again.

## Settled (the user's, 2026-12-24)

A station's operator buys its upgrades, paid in goods delivered to the station as a
[port's](../../../stations.md#port-construction) are:

- **Outfitting Lines:** ships' upgrades are sold only at a station that has them, its operator taking a share of the price. The
  scenarios' highports start with them.
- **Refit Docks:** those upgrades cost less there.
- **Dry Dock:** whole ships are sold there, by [L48](../../01-to-do/ships-and-drives/p7-ft-l48-buying-and-selling-ships.md), which it needs.
- **Warehousing,** a new skill: more space for consigned goods, and so more storage fees.
