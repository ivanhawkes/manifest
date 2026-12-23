---
title: 'Icons for the tech trees'
description: 'A start and a developed picture for each'
date: '2026-12-24'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references:
        - p0-ft-l113-the-shipyard-upgrades-screen
        - p0-ft-l114-a-regions-development-tree
---

A small picture for each item of the skill trees' windows, and a second for its developed form.

<!--more-->

The user's, 2026-12-24: an icon for each skill and tech tree item, made for what the item does, with one for its start and
one for its end and overlays for its level between, taking its ideas from other games' trees.

**Done when** every item the ships' and regions' windows show has both pictures, told apart at 48 pixels, and an item
added without them is caught.

## Built (2026-12-24)

- 142 pictures, two each for 71 items: the 26 ship systems, the four shipyard skills (for the stations' tree to come), the
  21 skills a region's project teaches or raises, and the 20 kinds of facility. They are in
  `mods/manifest/ui/manifest/icons/`, 96 x 96 pixels with palettes of 64 colours, 194 KiB in all.
- `scripts/make-tech-icons.py` draws them all as SVG through Inkscape, the same to the byte each run, refuses a picture drawn
  past its margin, and writes contact sheets to judge them by.
- The contract, the style and how to add one: [the tech trees' icons](../../../client.md#the-tech-trees-icons).

## Decided

- Two pictures an item, and nothing between baked in ([D-207](../../../decision-ledger.md#d-207)): the window draws the
  frame, padlock, rank and progress over them.
- None for the ages, or the law, piracy, lane, survey, trade, service and habitat trees, which no window shows.
- A family has one accent. Two families may be near in hue, as sensors' mauve and computers' pink are, so an item is known
  by its shape, not its colour.
- A factory is a saw-toothed hall with what it makes before it, so that the six of them read as one kind.

**Exit criterion met:** `data` finds both pictures at 96 x 96 for every item, taken from the package's skills, projects and
facility kinds, and failed with one taken away. The set was looked at beside its names at 48, 64 and 128 pixels, in colour
and in grey, over five rounds. It has not been seen in the windows, which are
L113's and L114's.
