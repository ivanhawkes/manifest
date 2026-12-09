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

- **These six developments, and five ranks** (the table below, accepted).
- **Stagnation, not regression:** a rank whose upkeep is not paid is never lost, only works less well.

## The ranks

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
- **The `stargates` world** starts at rank 4 with iron and steel made and used there, its ruined regions lower.

## How to build it

1. **Ranks in a region's `World::Knowledge`,** by skill, saved. A rank is a tuning project that raises its skill a
   rank, so the queue, tenders and traders serve it as they do Bronze; an AI governor queues its region's next.
   **Built 2026-12-08** (D-139); the ranks' own projects come with step 5's data.
2. **Recipes (L50):** a market row names the recipe its batches work. The employer buys the inputs at its venue,
   from what it has earned, and a batch starts only with them, as it does only with its wages.
   **Built 2026-12-08** ([recipes](../../../economy.md#recipes)); no shipped row names one until step 5.
3. **Upkeep** is bought by the employer the same way, each day, less what is recycled. How well each rank is kept
   up scales what it gives, down to a floor in `balance.yaml`.
4. **What a rank gives** scales the rows of its goods; water treatment replaces the colonies' market rows of water.
   **Steps 3 and 4 built 2026-12-08** ([ranks](../../../economy.md#ranks)). Population does not change in the
   game, so buildings and roads will raise happiness alone.
5. **The `stargates` world's data:** starting ranks, iron ore, coke, iron and steel. Then 15-day runs.
   **The data is in (2026-12-09), a first guess;** the runs are to be read. It parts from the table above where a good
   would not pay to haul: timber, clay, bricks, cement, lime, coke and plastics sell at 18 to 90 credits a tote, so
   the builders find those where they build, and the ranks use tools, iron, steel, machinery, copper and its wire,
   titanium, robots and electronics (`projects` in `balance.yaml`). Iron comes smelted from the mines, and recipes
   make the rest: iron to steel, steel to tools and machinery, machinery to robots, copper to wire, wire and tin to
   electronics, which four advanced regions' households buy.

## The first trials (2026-12-09)

On b4cfebc, 15 ships for 108 hours and 30 for 60, both stopped there:

- **The chains work.** With 15 ships, totes made and used by then: iron 400 and 417, steel 444 and 210, copper 77 and
  43, copper wire 48 and 40, tin 22 and 6, electronics 100 and 98.
- **Ships earn far more:** 206,227 credits a company at hour 108, against 102,504 after 15 days before the ranks.
- **Fewer ships feed people less well.** With 15, health averaged 88 at hour 108, 8 regions of 22 short; with 30, 97
  at hour 60. The rich goods draw the ships from the food. To watch.
- **Most of the ranks' tenders went untaken,** 32 of the first 36, each more than one small company could buy or a
  broker's ladder showed; and the three gold colonies paid no upkeep, keeping back the wages of a gold batch they
  could never fund. Both fixed in 99c2d9b.
- **A contract a day each is all the companies take,** and a rank took about eight, so 15 ships would have needed 11
  days to raise every region once; at hour 84 none had risen. Each rank now takes half the goods, and upkeep uses them
  again over 60 days instead of 120.

**Balance runs start from a world well under way** (the user's, 2026-12-09), players having made their mark on it:
`manifest-traders --established <bps>` gives the companies 50,000 to 500,000 credits and makes Bot1 a magnate, who
governs the Phestos Highlands, owns a freighter and a pulse carrier, and scales the fares of Phestos's gates.

## The second trials (2026-12-09)

- **The world made no more than it used,** 189 t of food a day for 190, and 4 to 5% too little medicine and soap. With 15
  ships health fell to 77 in a week, the worst region to 38: sickness slowed the making, which made more sickness.
  Salt did not pay to haul, and the ruined regions made 75% of their water. The `stargates` world now makes 1.2 times
  as much of every need's goods (`needsScale`), and salt costs four times as much.
- **Gate fares, 30 ships for 72 hours:** Bot1's at three times took 289,000 credits at the two gates out of Phestos, for
  146,000 at once, with traffic there down about a third. The others earned as much, 322,224 credits a company for 325,168.
  The magnate's own balance fell in both. To look into.
- **No region had risen a rank** by hour 72, with 50 contracts done. To look into.

## The third trials (2026-12-09)

- **Regions rise.** With 15 ships and the household goods ([L80](p1-ft-l80-happiness-of-its-own.md)), none had by hour 120, and
  16 of 22 had their first new rank by hour 240, with 123 contracts done. With 30 ships, 5 had by hour 144.
- **The magnate loses to berth fees.** Over those 240 hours Bot1's pulse carrier never left its pad and paid 1.69 million
  credits, 7,000 an hour; the freighter was docked 176 of them, for 421,000 in berths and 257,000 in docking. The gates'
  tolls brought in 237,000. The bot does not use the carrier; whether a big ship pays when it is used is still open.
- **At day 15** every region but Hvammr and Bifrost had risen, 192 contracts done, health 98.7, and Bifrost had let its upkeep slip
  (91%). The Briseis Coast's and the Phestos Highlands' employers had fallen from 5 million credits to 0.3 and 0.5, paying
  out more in wages than they sold, while their households held 7 to 8. Runs l15 (30 days) and e15 (those two nearly broke from the
  start) are to show what follows.
- **Why the two went broke:** each makes its yards' pulse units, 50,000 a day at `economyScale`, 225,000 credits of wages for fuel
  no one buys. Nearly broke from the start (e15), they went on feeding their people, health 100 at day 5, but spent
  everything on wages and none on upkeep, down to 33%. An employer now
  makes no more of what does not sell ([D-144](../../../decision-ledger.md#d-144), the user's), and
  the yards make 2,000 a day (`pulseUnitsPerDay`).
- **Fewer ships, at day 15:** 5 ships leave 13 regions of 22 short, health at 86 and the saddest region at 40.
  With 10, at day 14, 6 are short and health is 97.
- **60 ships are too many for this world** (c60, 7 days, the build before D-144): health 99.6, no region short and every
  region up a rank, but the companies made nothing after day 1, 289,149 credits each, with 19 ships blocked at a typical
  reading and up to 44. 10 to 30 ships suit it; a server of 50 to 60 players needs a bigger world, about twice the people
  and goods as a first guess.
- **30 ships against 15, at day 15** (b30 and b15, the first basic income): 277 contracts done for 198, every region up
  a rank and ten of them by half of one, health 99.2 for 98.7, happiness 78.6 for 75.1 and the saddest region 64 for 61.
  The companies hold 400,092 credits each for 657,051, with 11 ships blocked at the end for 3. Twice the ships build the
  regions about 40% faster, and each earns about 60% as much.
