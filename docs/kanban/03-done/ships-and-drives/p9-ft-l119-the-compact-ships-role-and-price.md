---
title: 'The compact ship''s role and price'
description: 'A personal shuttle, sold and flown'
date: '2026-12-24'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references: null
---

The compact ship, `HullCompactSingle`, complete, on sale at a dry dock and flown. Split from
[L48](p7-ft-l48-buying-and-selling-ships.md), which sells every hull with a price.

<!--more-->

## Built (2026-12-24)

The hull's mass, tanks, magazine, cartridges, endurance, fittings and price, in `data/ships/hulls.yaml`; no code. What each is, beside
the starter's, and what its trips burn are in the [ships plan](../../../ships-plan.md#the-compact-ship).

## Settled

Its role, the user's, 2026-12-24: "The compact is a small personal shuttle for moving people back and forth from planets, short
trips between planets, cruising along living 'van life', smuggling small amounts of contraband without being easy to detect,
exploration on a budget." Its size, 32 totes, one occupant and torch stand
([D-044](../../../decision-ledger.md#d-044)). The numbers are best guesses, to be balanced late in development.

What the role still needs: people who pay for a ride,
[L121](../../01-to-do/ships-and-drives/p9-ft-l121-passengers-who-pay-a-fare.md). Searches for contraband are a card of their own.

## Exit criterion

Met: a player buys one, sells the starter, and the client flies it to another station and docks (`client_model`); it makes every
trip the starter makes on less than 42% of the fuel, and through a stargate and back on its tanks (`company`).

**Plan:** [Ships plan](../../../ships-plan.md#the-compact-ship)
