---
title: 'The shipyard upgrades screen'
description: 'A ship''s tech tree, its systems bought'
date: '2026-12-24'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references: 
        - p9-ft-l66-shipyard-and-fleet-screens
        - p0-ft-l114-a-regions-development-tree
---

A ship's tech tree in a window of its own, where its company buys the systems it is offered: cargo holds, fuel bunkers,
life support and the algae recycler.

<!--more-->

The user's, 2026-12-24: the skill trees in windows apart from the main one, on a key of their own.

**Done when** a player buys each offered system from the window, alone and on a server, and the main screens are as they were but for the button that opens it.

## Built (2026-12-24)

- [The skill trees' window](../../../client.md#the-skill-trees), `trees.rml`, opened and closed by K, the gamepad's Start or a key
  the player gives it on the controls screen, over any screen or the helm, which come back as they were.
- The tree view that [a region's](p0-ft-l114-a-regions-development-tree.md) uses too, `SkillTree.h`: the
  nodes placed by what they need, their lines, states and pips, with no UI in it.
- The ships' tree: all 26 systems, the four on sale bought a tier at a time for any of the company's ships, with what the next
  tier changes, its price, and why it cannot be bought where it cannot.
- The names and descriptions of the 26 in the four string tables.

## Decided

- The window, its key and its states: [D-205](../../../decision-ledger.md#d-205). Start on the gamepad, as nothing had it.
- A sold system's ranks are its offer's tiers, so one with every tier on sale is complete, though its skill may have more.
- *Open*, the bright frame, is for one that can be bought now. One wanting only credits, a berth or a place in the hull keeps
  its colour and has no padlock, its price under its name, so the few that can be bought stand out; the padlock is for one
  not sold or lacking what it needs first.
- The items' words are in the string tables, not the content's English names, since the client is in four languages.
- A button in the screens' navigation opens it too, labelled with its key, for a player who has not met the key. The admin's
  screen, whose navigation is a short one, has none.
- Icons of 48dp, all of it larger by quarters, to twice, where the frame has room: 72dp at 1440p. Then the rows spread.

**Exit criterion met:** `client_model` buys each of the four systems from the model alone and one over an in-process server, and
finds each refusal said before it is asked for; `client_screens` opens and closes the window by its key over a screen that comes
back on its tab and at the helm, buys from its button, and shows every item in four languages. Looked at on lavapipe at 1920 x
1080 and 2560 x 1440, in English and German, with [L116](p0-ft-l116-icons-for-the-tech-trees.md)'s icons.

Hulls for sale stay [L66](../../01-to-do/graphical-client/p9-ft-l66-shipyard-and-fleet-screens.md)'s, on
[L48](../../02-in-progress/ships-and-drives/p7-ft-l48-buying-and-selling-ships.md).
