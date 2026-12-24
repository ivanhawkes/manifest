---
title: 'Station upgrades'
description: 'A station''s own tech tree, by its operator'
date: '2026-12-24'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references: 
        - p0-ft-l113-the-shipyard-upgrades-screen
---

A station's own tech tree, bought by whoever operates it, and its window among the skill trees'
([L113](../graphical-client/p0-ft-l113-the-shipyard-upgrades-screen.md)).

<!--more-->

## Built (2026-12-24)

- A private port's takings, which nothing ever paid out, go to its company as each day ends
  ([stations](../../../stations.md#port-construction)).
- The yards' tree has Outfitting Lines at its root and the new Warehousing; four offers are a station's, priced in goods, and a
  scenario's venue authors what its station starts with.
- `Manifest.Company.UpgradeStation` buys a tier with goods the operator's company holds at the station; the upgrades are the
  station's whoever runs it next, in the snapshot for every player, and in the console's `port upgrade` and `port sites`
  ([station upgrades](../../../stations.md#station-upgrades), [D-206](../../../decision-ledger.md#d-206)).
- Ships' upgrades are sold only at Outfitting Lines, a tenth cheaper at Refit Docks. The operator posts their share with the
  station's fees, 20% of the list price until they do, from 5.0% to 35.0% by 0.1%, and a lower one makes the upgrade cheaper
  there; a price that has moved since the buyer saw it is refused ([companies](../../../companies.md#upgrades)).
- Each tier of Warehousing adds a market's consignment caps again.
- The Stations window, the skill trees' third ([client](../../../client.md#the-skill-trees)): the stations the player operates
  and those their ships are docked at, each upgrade's goods as held and needed, its refusals in words, and the operator's
  share by a slider and buttons, on the `stations` screen too. The Ships window shows the docked station's price, its operator's
  share and the Refit Docks' discount, and says when a station has no Outfitting Lines.

## Settled (the user's, 2026-12-24)

A station's operator buys its upgrades, paid in goods delivered to the station as a
[port's](../../../stations.md#port-construction) are:

- **Outfitting Lines:** ships' upgrades are sold only at a station that has them, its operator taking a share of the price. The
  scenarios' highports start with them.
- **Refit Docks:** those upgrades cost less there.
- **Dry Dock:** whole ships are sold there, by [L48](../../02-in-progress/ships-and-drives/p7-ft-l48-buying-and-selling-ships.md), which it needs.
- **Warehousing,** a new skill: more space for consigned goods, and so more storage fees.
- **The share** is the operator's to set, 20% by default, from 5.0% to 35.0% in steps of 0.1%; a lower one is a lower price. It
  is of the list price; the other 80% stays fixed and leaves the economy.

## Exit criterion

Met: an operator buys their station's upgrades from its window with goods from its warehouse and sets their share, any other
player docked there sees what it has, and the ships' window prices by the station (`company`, `content`, `console`,
`client_model`, `client_screens`, `data`). A Dry Dock sells nothing until
[L48](../../02-in-progress/ships-and-drives/p7-ft-l48-buying-and-selling-ships.md).
