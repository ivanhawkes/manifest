---
title: 'Auto-trading worse than a player'
description: 'Thinking time, and a check it earns less'
date: '2026-12-07'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references: null
---

A ship trading on its own must always do worse than a diligent player trading sensibly, so leaving it to
trade is a convenience and never an advantage.

<!--more-->

**Done when** a company on a standing policy earns clearly less than a player trading sensibly from the same
start, measured over a long run, and still delivers the contracts it wins.

## Decided (the user's, 2026-12-07; [D-129](../../../decision-ledger.md#d-129))

- **Always worse than a diligent player,** in efficiency and in effect.
- **Why:** as it stands it is too efficient, and gives players no reason to actually play.
- **It takes time to think.** Auto-trading waits where a player would sit and form a strategy: after landing,
  while deciding which trades to make, and at other such moments.
- **The player it is tuned against plays three hours a day or less,** and may look in remotely for a few
  minutes at a time during the day to keep trades moving. The game is not meant to be a job. Whoever plays
  more than that has an advantage, which is accepted.
- **Bots test the balance before people play:** auto-trading companies run the game with no active players, so
  play and the economy can be balanced to a degree beforehand.
- **Tuned as the game goes,** not settled once.
- **What the world's own traders are for:** filling out the world and keeping it ticking over when few
  players are on, and helping to fulfil the contracts that bring worlds the supplies they need to climb the
  tech tree.

## Decided (the user's, 2026-12-08)

- **Not always the best trade:** any making half the best one's earnings an hour will do
  (`autopilot.goodTradeShare`). Built.
- **At most 4 ships on autopilot making for one good at a station at once** (`haulersPerGood`), which a busy
  station can raise. Built.
- **It cuts its losses:** stuck with a lot for two hours, it sells for what the lot will fetch. Built.
- **A bigger `stargates` world, about five times:** people, production, demand and stock, the `trading` world
  left alone. Built (`economyScale` in `data/scenario-additions/stargates.yaml`), each
  broker starting with a billion credits (`brokerTreasury`), so that its cash never cuts its bids short, gold's
  aside. Sixty ships had bought the world before it
  empty within twelve hours: it trades about 250,000 credits of goods a day, gold aside, and a berth costs
  a starter 530 a day.
- **Staggered supply:** a new world's first batches start part done, each by a different share, so goods come in
  through the day. Built (`Trade::Stagger`).
- **Volumes, not cargoes:** everyone sees how many totes ships bought and sold of each good at each market, and
  autopilots lean to what has been trading less. No ship's cargo is known to another. Built
  (`autopilot.volumeWeight`, [D-133](../../../decision-ledger.md#d-133)).

## The balance runs (2026-12-08)

Sixty ships for 48 hours in the bigger world, each setting run once:

- **The two settings matter little:** companies ended at 19,188 credits with every ship taking the best trade and
  no cap, 20,216 to 22,505 with the others, from 25,000. Kept at 0.5 and 4.
- **Ships flood the stations they sell at.** The cap counts only ships on their way to buy. Half the lots
  bought were for a station another ship was already taking the same good to, and trades estimated to make
  14,722 credits a ship lost 4,200.
- **Trade comes in daily waves,** ships idle from about 12 hours after each batch lands.
- **With staggered supply, volumes and the shorter delays,** one run each, from 25,000 credits:

  | Ships | World | After 48 h, before | After 48 h, now | Second day, before | Second day, now |
  | --- | --- | --- | --- | --- | --- |
  | 30 | 5 times | 29,435 | 30,540 | -3,382 | -1,524 |
  | 60 | 5 times | 20,832 | 23,008 | -2,768 | -1,106 |
  | 60 | 10 times | 27,778 | 29,269 | -2,252 | -2,009 |
  | 120 | 5 times | 21,317 | 22,652 | -1,733 | -618 |

  The waves are gone: 43, 43, 43 and 52 lots bought in the second day's quarters, against 117, 37, 30 and 24.
  Volumes are a smaller part of it: without them 60 ships ended at 22,402 and 30 at 29,324. At a weight of 1
  they hardly cut the lots sent where another ship was taking the same good (44% to 42%), at 2 to 34% but with
  fewer lots and no better a second day. Kept at 1.
- **Why trades estimated at a profit lost money,** from a log of every credit of the 60-ship run. The lots bought
  promised 10,081 credits a ship, and each company ended 1,992 down:

  | | Credits a ship |
  | --- | --- |
  | Lots sold for less than expected, 1,985 of it cutting losses | -3,538 |
  | Fees and tolls of empty flights to a source, 145 of some 400 buying nothing | -3,273 |
  | A whole tote of fusion pellets bought to top up a few grams, by 40 of the 60 | -3,146 |
  | Fees and tolls past the estimate, lots taken on elsewhere | -871 |
  | Berths | -595 |

  By what a lot promised of its cost, the average made: under 2%, -469; 2% to 5%, -279; 5% to 10%, -228; 10% to
  20%, 641. Two thirds of the trades promised under 10%. Fixed: the least margins
  ([D-135](../../../decision-ledger.md#d-135)), refuels that buy a tote only for a magazine half empty, and tolls
  counted in a lot's floor.
- **Empty flights are left as they are.** In the first hours of a 30-ship and a 60-ship run on these rules, 132 of
  266 flights to a source found the trade no longer worth making. The good was never sold out, but its price
  had risen in 125. In 42 no ship had bought it since the flight began, so the report was old or the station had
  used some; in 40 a ship already on its way had bought it; in 50 only ships docked there or nearer. Counting
  what ships on their way mean to buy could avoid the 40 at most, a few hundred credits a ship in 48 hours, and
  a player meets the same market.
- **Tenders stopped the fleet.** In a 15-day run of 15 ships health fell to 6% while companies reached 101,393
  credits: short regions put out relief tenders, nearly every ship bid on the same one, and all but one waited
  docked up to a day for nothing. A ship now trades on while its bid stands
  ([policies](../../../policies.md#contracts)).
- How many ships the world keeps busy: [L12](../space/p2-ft-l12-a-generated-frontier.md).

## The 15-day runs (2026-12-08)

What 15, 30 and 60 ships did in the bigger world, and 60 in one of ten times, on the rules of 2e641a6:

- **The world makes what it uses:** food 945 tonnes a day against 950, water 60,907 totes against 60,800, salt
  level; medical supplies and soap some 5% short, made up from stock for months. Food reached everyone.
- **Brokkr and Jotunheimr die of thirst.** They make no water, use 960 totes a day each and have no source on
  their planet. A hold of it costs about 130 credits and sells for about 450 to 520 when they are parched; the
  moongate takes 223 to 297 and the dock 60, so the trip about breaks even, less coming back.
- **Health is all or nothing.** It recovers at 3 points an hour in a turn with every need met, and loses 1.3 in
  one with no water, so a region with a third of its water or more stays healthy, and one with less falls to
  nothing. Skalholt, Straumfjordr and Uppsalir live so on 77%.
- **Tolls take half of what trade makes:** 47% of it with 15 ships, 57% with 30 and 59% with 60.
- **Trade dries up:** 30 ships' trades made 203,324 credits a day between them in the first five days, 150,587 in
  the next and 142,635 in the last. Nobody uses copper, tin, lime or scrubber cartridges: they made 31% of it at
  first, until the brokers filled, and 15% at the end. [L50](../economy/p8-ft-l50-recipe-production.md)'s recipes
  would use them.

**The levers hardly matter** (runs of c31b51e's rules, stopped on 2026-12-09 as later work replaced them). Credits a
company at hour 144 with 30 ships: 38,237 as it was, 40,896 with water made at Brokkr and Jotunheimr, 40,436 with
moongate tolls halved, 41,359 with all tolls halved and 41,742 with both. With both, 20 ships had 55,799 then and 45
had 33,827 at hour 96. Sinks for the metals did far more
([L79](../economy/p1-ft-l79-development-by-ranks.md#the-first-trials-2026-12-09)).

## Where it stands

The job is the best trader in the game ([policies](../../../policies.md#choosing-a-trade)). It weighs every
pair of venues it has reports of, every item and several thrusts, takes the count of totes that makes the
most and the trade that makes the most an hour, and acts in the step it docks. Nobody at a screen does that
day and night.

## Proposed, to settle when this is planned

- **Pauses as a wait in the job,** saved with it, their lengths in `data/tuning/balance.yaml`: after docking,
  before choosing a trade, before a bid. Counted in the route's seconds, so that a contract is bid on only if it
  can still be delivered in time.
- **Hours, not minutes.** The server runs in real time, so a player's ship waits at the dock while they sleep
  or work, and the job's never does. The player above, with one evening of three hours and three short
  visits in the day, leaves a ship that lands at any hour waiting about three hours on average. The job
  should lose twice that at each stop: six hours to begin with, so at most four stops a day on the short
  hops between one world's stations, where a player's evening alone makes many.
- **And poorer choices,** since a cruise between worlds takes days and six hours matter less there: a good
  trade rather than the best, and less than a full hold.
- **The measure:** today's job, allowed to act only in those visits, stands in for the player. Run both from
  the same start, on short routes and long, and tune until the new job earns at most about half as much on
  each, a first guess.
- The pauses apply to players' ships and the world's own alike, as everything in the job does.

**Plan:** [Policies](../../../policies.md)
