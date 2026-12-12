---
title: 'Development by ranks'
description: 'Regions climb the ages, using up goods'
date: '2026-12-08'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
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

## The fourth trials (2026-12-12)

From the established start, as the third trials, on feature-base 0b4034c: L76's pauses and half lots, L02's
bribes, L04's private ports, households buying from the asks resting on the book, and employers buying a
recipe's inputs only as the live book pays for them. Fifteen days each:

| Run | Ships | Health | Happiness, worst | Regions short | Contracts | Regions up a rank | A company | Totes hauled |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Third trials, b15 | 15 | 98.7 | 75.1, 61 | | 198 | 22 | 657,051 | |
| As it was (s15) | 15 | 62.4 | 50.1, 34 | 21 | 136 | 4 | 605,780 | 4,922 |
| Recipes by runs (f15) | 15 | 60.1 | 50.2, 35 | 22 | 149 | 6 | 656,422 | 4,054 |
| And the data (g15) | 15 | 60.0 | 52.6, 35 | 22 | 133 | 5 | 702,901 | 4,131 |
| Third trials, b30 | 30 | 99.2 | 78.6, 64 | | 277 | 22 | 400,092 | |
| Recipes by runs (f30) | 30 | 70.9 | 56.7, 41 | 17 | 209 | 9 | 557,973 | 10,176 |
| And the data (g30) | 30 | 68.5 | 58.5, 39 | 21 | 187 | 7 | 584,879 | 9,445 |

- **The chains died** (s15): no steel was made in fifteen days, the iron mines slowed on day 8 and stopped on day 10 for
  want of buyers ([D-144](../../../decision-ledger.md#d-144)), and no electronics were made. A broker's ladder shows half
  its target stock, and the steel mills' 74-tote batches wanted 37 iron where Thingvellir's showed 28, so no
  batch could start. An employer now buys for fewer of its batch's runs, down to one, as the asks supply them
  and the bids pay for them, and starts a batch with the whole runs it holds (be85df1,
  [recipes](../../../economy.md#recipes)); nothing it buys is more than the bids there pay for, as before.
- **Iron does not pay to haul** (f15): a few hundred credits a tote, and no ship on a policy carried any in fifteen
  days, so the mills made steel only from the iron their venues started with. With 30 ships some did (f30). The mills
  now stand at the mines, Brokkr and Gimle, which feed them their own iron, and the machinery makers' brokers want 200
  totes of steel. Electronics did not pay at Noatun and Uppsalir: their wire and tin cost more than a run of 25 fetched,
  and the wire broker there showed four totes of the five a run takes. They are now made at half the rate, 2,000
  units a day where households want some 2,400, with deeper brokers (e230318). First guesses.
- **The metals at day 15**, made and used a day (g15; g30): iron 100 and 20; 100 and 37. Steel 74 and 70; 74 and 23.
  Copper 22 and 8; 0 and 13. Copper wire 16 and 1; 16 and 1. Tin 4 and none, used a tote on the days a run of
  electronics starts, the last on day 14 in both. Electronics none and 12; none and 17, made on 4 days of the 15 with
  15 ships and 7 with 30. Each is still used.
- **The world starves.** Health falls from day 4 in every run, to 60 at day 15 with 15 ships and 69 to 71 with 30:
  nearly every region goes without soap (Hygiene), salt and medicine, and 14 of 22 without enough staple food. The
  ships on policies carry some 300 totes a day where the first trials' carried some 6,000. With L76's pauses and half
  lots off (the settings of L76's player, n2, on these changes), 15 ships had carried 11,775 by hour 48 and no region was
  short, against 384 and 4 short with them. So the world's essentials rest on hauling that the world's own ships no
  longer do; [L76](../players-tools/p1-ft-l76-auto-trading-worse-than-a-player.md) is the user's, and
  this is for them to weigh: more ships to a world, essentials made nearer where they are used, or the world's own
  traders apart from the players'.
- **Regions hardly rise:** most rank-4 regions' tenders for their fifth ranks stood open or untaken at the end, and
  the three undeveloped ones stayed at rank 1, alive at health 53 to 60.

## The fifth trials (2026-12-12)

The world's own traders without the players' pauses and half lots
([L76](../players-tools/p1-ft-l76-auto-trading-worse-than-a-player.md#the-worlds-own-traders-2026-12-12)): the
fourth trials' start and fifteen days, `manifest-traders`'s ships now standing in for them (x15):

| Run | Ships | Health | Happiness, worst | Regions short | Contracts | Regions up a rank | A company | Totes hauled |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Third trials, b15 | 15 | 98.7 | 75.1, 61 | | 198 | 22 | 657,051 | |
| Fourth trials, s15 | 15 | 62.4 | 50.1, 34 | 21 | 136 | 4 | 605,780 | 4,922 |
| The world's own traders (x15) | 15 | 98.8 | 76.3, 60 | 3 | 203 | 21 | 640,176 | 94,053 |

- **The world is fed again.** Health stays at 99 to 98.8 throughout (99.1 at day 5, 98.9 at day 10), one region short at
  most until day 15's three; the ships carry some 6,300 totes a day where the fourth trials' carried some 300. The
  shortages left are drinking water in the rank-3 regions (a fifth to a quarter of it unmet at Uppsalir, Skalholt,
  Straumfjordr and the Phestos Steppe, health 97) and a little salt; nothing starved, so nothing more was changed.
- **The metals at day 15,** made and used: iron 100 and 77, steel 148 and 204, copper 22 and 12, copper wire 16 and 11,
  tin 6 and 2, electronics 50 and 23, made every third day. Each is still used.
- **Regions rise:** every region but Skalholt is up at least a sixth of a rank, the rank-4 ones mostly at their fifth
  ranks' buildings and irrigation, and 17 tenders stand open. The three undeveloped regions are at 1.17 to 1.67.
- **With 30 ships** the run was stopped at hour 60, the machine busy: health 99.7, one region short, 51 contracts.

## The climb (2026-12-12)

**What paces it** is the queue. A region works one project at a time, the lowest rank first; each takes a day of
bids, then its two days of work once its goods are in. Six developments from rank 1 to 5 are 24 projects, at least
72 days. Fifteen days hold four or five of them, a sixth to two thirds of a rank across the six, which is what the
trials showed. A region reaching the AI age in about three months suits a world that runs for months, so the
shipped pace is kept.

**What stopped it** in the test worlds tried on the way, none of them the shipped balance's doing:

- **Upkeep.** A rank kept below `climbKept` holds back the next. Where no trader stocks the region's broker with
  the upkeep's goods, how well a rank is kept falls in days: with Cassiopea making them for Glaukos, Jorvik's tools
  ran out on day 17 and agriculture's first rank was kept at 0.05 by day 30.
- **Ladders.** A tender is taken only where one station's asks hold all its totes, and a broker shows half its
  target stock: construction's 50 totes of steel want a broker holding 100.
- **The traders' capital.** Docked with nothing to haul, two traders paying berths fell from 25,000 credits to 0 in
  135 days, and construction's third rank, 50 totes of steel and their bond, stood untaken from day 25.
- **Money and buyers**, recorded in [L89](../../01-to-do/economy/p1-ft-l89-a-climb-paid-for-and-kept-going.md): a poor region's treasury
  cannot pay for the climb, and a trader that buys a region stops its climb.

**Built:** `fixture_climb` (labelled `balance`, about 18 s), on the `climb` scenario of the test overlay
`source/test/overlays/climb`: one station, Jorvik, where Glaukos South makes what both regions need and the
ranks' goods, and Glaukos East, an AI council's, starts at the first rank of the six. The shipped tuning is
untouched. Its two traders start with 150,000 credits each, under the three times a region's price at which one
buys it, and East with 20 million. With no player, East climbs to the fifth rank of all six in 85 days, every
contract a trader's, every rank kept up.

**Done when, met:** the climb is `fixture_climb`'s. A region not served stays alive where it is (the fourth trials'
three undeveloped regions at health 53 to 60), and a 15-day run ends with copper, tin, iron and steel still used
(the fifth trials); nothing they rest on changed.
