---
title: 'Development by ranks'
description: 'Regions climb the ages, using up goods'
date: '2026-12-08'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies:
        - p8-ft-l50-recipe-production
    references: null
---

A region develops its agriculture, irrigation, water treatment and the rest rank by rank, each rank using up
goods that traders bring, and keeping it up using more.

<!--more-->

**Done when** a region served by traders climbs from its first rank to its last with no player, one that is not
served stays alive where it is, and a 15-day run ends with copper, tin, iron and steel still being used.

## Decided (the user's, 2026-12-08)

- **The economy needs sinks.** Building up a region's infrastructure uses metals, less what is recycled.
- **Wider needs, not single tools:** the shaduf and the ard plough are gone, for agriculture and irrigation with
  resource sinks over several ranks. Lumber and herbalism are gone from the tree.
- **Every region can survive, and develop through each age, while traders serve it.**
- **Most planets make or recycle most of their water.** Water recycling and desalination plants are wanted. For now
  the mining colonies' market rows make 89% of theirs; the plants replace that.
- **Too much rests on low-grade metals,** copper and tin, and too little on iron and steel.

## A draft, for the user to mark up

Five ranks, each built from goods of its own ages or earlier, so no region needs what only a later age makes:

| Development | 1: Copper, Bronze | 2: Iron to Medieval | 3: Pre-industrial, Industrial | 4: Post-industrial, Information | 5: AI onwards | What it gives |
| --- | --- | --- | --- | --- | --- | --- |
| Agriculture | Timber, tools | Iron, tools | Steel, machinery, potash | Machinery, DAP, plastics | Robots, electronics | More food |
| Irrigation | Timber, clay, bricks | Bricks, lead, cement | Steel, cement, machinery | Plastics, steel, copper wire | Electronics, robots | More food; less lost to bad land |
| Water treatment | Clay, charcoal | Bricks, lead, lime | Cement, steel, chlorine | Steel, titanium, plastics (desalination) | Graphene, electronics | Its own water, up to nearly all recycled |
| Mining | Timber, copper | Iron, timber | Steel, mining drills | Steel, machinery, diesel | Robots, steel | More ore and minerals |
| Smelting and recycling | Bricks, charcoal, copper | Iron, bricks | Steel, coke, machinery | Graphite, copper wire, steel | Robots, electronics | More metal; more scrap back |
| Buildings and roads | Timber, bricks, bronze | Iron, cement, bricks | Steel, cement, screws | Steel, copper wire, plastics | Steel, titanium, electronics | Happiness; room for more people |

- **Building a rank** is a public project: the region's treasury tenders the goods and traders bring them
  ([governance](../../../governance.md#projects-and-the-queue)).
- **Keeping it up** uses a little of the same goods every day. Smelting and recycling gives back a share of the
  metals, from 30% at its first rank to 90% at its last.
- **A rank not kept up works less well and is never lost,** so a region left alone slips and does not die.
- **The `stargates` world** starts at rank 4 with iron and steel made and used there, its ruined regions lower.
