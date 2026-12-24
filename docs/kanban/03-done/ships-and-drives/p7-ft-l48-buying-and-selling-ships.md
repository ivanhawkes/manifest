---
title: 'Buying and selling ships'
description: 'A shipyard at a venue'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references: null
---

A shipyard at a venue, with the hulls it sells and their prices, a ship bought from the company's
account and one sold back. The compact ship's purpose and price are
[L119](../../01-to-do/ships-and-drives/p9-ft-l119-the-compact-ships-role-and-price.md)'s.

<!--more-->

## Built (2026-12-24)

- `Manifest.Company.BuyShip` buys a hull with a price at any station with a [dry dock](../../../stations.md#station-upgrades), at the
  station's posted share as an upgrade is, the price quoted refused once it has moved
  ([buying a ship](../../../companies.md#buying-a-ship)).
- `Manifest.Company.SellShip` sells one docked there back, the first way a ship leaves a world
  ([selling a ship](../../../companies.md#selling-a-ship)). A held return through a stargate pair is given back, and a closed freight
  keeps the sold ship's ID as its record.
- A company's ships are listed in the order they were issued, so `Ship10` comes after `Ship9`.
- The console's `ship buy` and `ship sell` ([console](../../../console.md)), and the Dry Dock in the Stations window
  ([client](../../../client.md#the-skill-trees)), which asks before it sells.

## Settled

[D-208](../../../decision-ledger.md#d-208). Which venues: those with a Dry Dock. Which hulls: those of the game mode with a price in
`hulls.yaml`. The numbers, first guesses to be balanced late in development: 60,000 credits for the starter, 400,000 for the medium
freighter and 6,000,000 for the pulse carrier; half of the list price back; six ships a company may buy up to.

## Exit criterion

Met: a player buys a hull a venue sells, pays its price and sells a ship back, the same stepped, fast-forwarded, saved, loaded and
replayed (`company`, `travel`, `world`, `remote`, `policy`, `content`, `console`, `client_model`, `client_screens`).

**Plan:** [Ships plan](../../../ships-plan.md#the-compact-ship)
