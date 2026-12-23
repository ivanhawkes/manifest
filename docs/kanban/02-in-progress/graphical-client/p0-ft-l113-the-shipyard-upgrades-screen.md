---
title: 'The shipyard upgrades screen'
description: 'A ship''s tech tree, its systems bought'
date: '2026-12-24'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references: 
        - p9-ft-l66-shipyard-and-fleet-screens
        - p0-ft-l114-a-regions-development-tree
---

A ship's tech tree in a window of its own, where its company buys the systems it is offered: cargo holds, fuel bunkers,
life support and the algae recycler.

<!--more-->

## What remains

Today an [upgrade](../../../companies.md#upgrades) is bought from the console alone (`fit`). The skill trees have a set of
windows apart from the main one (the user's, 2026-12-24), opened and closed with a key of their own, `K` by default, which
the player can change on the controls screen; this is the first of them,
[a region's](p0-ft-l114-a-regions-development-tree.md) the second. A node shows what it does, its tier, its price, and why it cannot be
bought where it cannot. A skill no offer sells is shown as not yet for sale, not hidden.

**Done when** a player buys each offered system from the window, alone and on a server, and the main screens are as they were.

Hulls for sale stay [L66](../../01-to-do/graphical-client/p9-ft-l66-shipyard-and-fleet-screens.md)'s, on
[L48](../../01-to-do/ships-and-drives/p7-ft-l48-buying-and-selling-ships.md).

## Why

The offers are in the game and a player of the graphical client cannot reach them.
