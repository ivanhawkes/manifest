---
title: 'A poor region''s income'
description: 'A poor region lives on what it earns'
date: '2026-12-12'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
    due: null
    dependencies:
        - p1-ft-l89-a-climb-paid-for-and-kept-going
    references: null
---

A poor region lives on what it earns.

<!--more-->

**Done when** an undeveloped `stargates` region that has climbed, served by traders, keeps its treasury at its
governor's reserve with the wage tax under a quarter; or the user decides otherwise.

## What remains

Found while closing [L89](p1-ft-l89-a-climb-paid-for-and-kept-going.md) (2026-12-12). In
`fixture_climb`'s world, Glaukos East made like Briseis Shoals (50,000 people, 5 credits each, the climb grant of
[D-172](../../../decision-ledger.md#d-172)) climbs to the fifth rank in 85 days, and then its treasury runs down
anyway: from 0.7 million on day 90 to 0.3 million on day 120, when the wage tax reached its most, half the wages,
and its happiness fell from 84 to 38 by day 200. Its wages do not pay for its people's essentials and the goods they want, so the basic
income its governor pays them is a standing cost its wage tax cannot meet. The test world's East makes only rice and
copper; whether a `stargates` region, which makes cloth and tools, does the same is to be read in a trial with
traders. Ways: what an undeveloped region makes and is paid for it, or what its ranks add to its wages.

## Why

The user's rule (L79): every region can survive, and develop through each age, while traders serve it.

- **Basic income for essentials.** The AI's basic income now rises only while some class cannot afford the optional
  goods it wants (`Trade::Wanting`, L89): a region that wants none never raises it, even if its people cannot afford
  the essentials. Raise it then too.

## What was built (2026-12-13)

- **The basic income spends the treasury's spare, not its reserve.** It was capped at what the whole treasury could
  pay for 30 days, so it spent the reserve the wage tax steers to, and the wage tax then rose a point a day to half
  the wages: `fixture_climb`'s Glaukos East's treasury fell from 0.65 million on day 91 to 0.14 million on day 150. An
  AI governor now pays it only from what its treasury holds over its commitments (`Trade::Steer`), and the same
  region keeps 0.94 million of its million's reserve to day 150, its wage tax at 10% through the climb.
- **The basic income rises for the essentials too** (`Trade::Wanting`): while the region's people together hold
  less than a day of their essentials at its venue's asks, as well as while a class cannot afford what it wants.
  Together, since those who can pay for those who cannot (`Trade::PayTogether`).
- **Proved** in the `trade` suite (a miserable region wanting nothing, its people penniless and its treasury rich, raises
  it a step; with their funds, or with its treasury under its reserve, none) and in `fixture_climb`, its first case
  now run to day 150 with the treasury kept over nine tenths of the reserve after the climb.

**Decided:** [D-175](../../../decision-ledger.md#d-175), best guesses for the user's review.

**Pins:** none moved; the suites the economy reaches passed as they were.

## Why the climb world's region still cannot live on its wages

With the treasury kept, the wage tax still rises after the climb, from 10% on day 110 to 46% on day 150, and the
households' 1.2 million runs down by some 13,000 credits a day to 0.25 million, happiness falling from 83 to 37. Its
wages, some 14,000 credits a day for 50,000 people whose essentials cost some 20,000, are only what its own people
buy of its rice and copper: no one else in that world wants them, so its employer holds five batches of each unsold
and makes no more ([D-144](../../../decision-ledger.md#d-144)), and the ranks' added output is never made. The relief
tenders for the salt, soap and medicine Jorvik runs short of are what the treasury still pays. A region that exports
nothing cannot pay for what it imports; neither the wage share nor what the ranks add changes that. Tried on the
way and not kept: a second station across the system wanting East's rice and copper. The two traders hauled to it
and served none of the climb's tenders, so East never rose a rank; and its employer, selling at the higher bids,
went from 1 million to 2.4 million while its people's funds ran out, its wages fixed at 45% of the base price
whatever the goods fetched.

## The trial (2026-12-13)

`stargates` with 15 of the world's own ships from the established start, the three undeveloped regions started at
the fifth rank of all six developments with a million in their treasuries, their reserves, for 60 hours (stopped
there, 38 minutes): each kept its treasury over its reserve with the wage tax at 10%, Briseis Shoals' from 1,000k to
1,024k, its households from 1,250k to 1,289k, health 100 and happiness 98; no basic income was paid, its people
working at their full rate. Their employers fell, Shoals' from 941k to 896k and Circe Hvammr's from 943k to 850k,
paying their ranks' upkeep. The world: health 99.4, happiness 93.3, 15,472 totes hauled.

## Closed (2026-12-13)

The 60-hour trial meets the Done-when: the three climbed regions kept their treasuries over their reserves with the
wage tax at 10%. The rest is the user's:

- **Wages stay fixed as prices rise** (the user's, 2026-12-13): real companies don't share profits with their
  employees as their prices increase; wages have to be forced up, by strikes or a higher legal minimum wage. Those
  are [L93](../../01-to-do/economy/p2-ft-l93-strikes-and-a-minimum-wage.md).
- **A region whose goods nobody else buys** stagnates (it never dies) until a trader opens a route for them:
  gameplay, not a fault (the user's, 2026-12-13). The climb world's East is that region.
- **A longer reading of a climbed `stargates` region**, weeks rather than hours, goes with the seven-day soak
  ([L74](../../01-to-do/hosting-and-recovery/p3-ft-l74-the-seven-day-soak.md)).
