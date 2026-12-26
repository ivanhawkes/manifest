---
title: 'The traders tool slows past day 19'
description: 'Bots estimate months of cruising again and again'
date: '2026-12-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-26'
    due: null
    dependencies: null
    references: null
---

The bots' run, `manifest-traders`, all but stops in a debug build from about day 19 of the `stargates` world.

<!--more-->

Found by [L49](p7-ft-l49-the-physical-chain.md)'s trial of a monopoly, which had to end there, and
seen on the code before it too: each ship estimates journeys of months at the lowest burn, over and over. That is what
was seen, not a profile's answer.

## Built (2026-12-26)

**The cause** was not the months at the lowest burn themselves but who asked for them. A ship flown at the most thrust its
tanks can lands all but dry, and at a station that sells no pellets it stays. Blocked, it looks for a trade every turn, a
minute, and each look estimated about 580 cruises: every route, at each thrust listed and the least, to find none it could
start. From day 19 of twelve bots in `trading`, the run [L49](p7-ft-l49-the-physical-chain.md)'s trial was, Ship2 sat at
Hlidskjalf with 2 g of its 12.5 kg.

**The fix** is in the policies' pricing (`Policy.cpp`), for every caller that has no use for a route it cannot fly:

- tanks that cover no burn at all, less than a gram and its margin, refuse a leg with no cruise estimated;
- a route is priced no further than the first leg its tanks cannot fly; and
- a ship that reaches no venue at any thrust a trade is weighed at weighs no trade.

**Evidence.** Cruises estimated a day, twelve bots in `trading`, the same in debug and release:

| Day | Before | After |
| --- | --- | --- |
| 1 | 4,571 | 4,571 |
| 5 | 8,379 | 8,379 |
| 10, the busiest of the first eighteen | 18,765 | 18,765 |
| 19 | 35,824 | 35,511 |
| 20, one ship dry | 648,306 | 12,173 |
| 21 | 831,449 | 126 |
| 22, a second ship short with 3 g for half the day | 1,275,540 | 45,869 |
| 23 to 29 | not run | 0 to 8,909 |
| 30 | not run | 12,086 |
| 31 to 40, eight ships dry and more | not run | 0 to 5,352 |

The world's state hash is the old code's at the end of each day to day 22, and a run saved at day 18 and loaded has the
hash of the unbroken one each day to day 28. The debug tool ran on to day 40.

**Tests:** `policy` bounds the cruises a held ship's looks estimate, none when dry, and has the estimate refuse each leg
it skips; the old code fails it at 2,210 for five looks. `policy` and every `fixture` suite pass in release, and
`policy`, `space`, `travel` and the gate's `fixture` suites in debug, with no pinned hash moved.

## Decided

- **Nothing is kept between looks.** An estimate depends on where the planets are at that step: all 648,306 of day 20's
  differed, so one kept to be exact would not have been asked for again, and one kept longer would be another answer.
- **No journey is left out for being long,** which would have changed what ships choose.

## Not done or checked

- **Bots strand for good.** By day 38 nine of the twelve bots were out of pellets, by day 44 all twelve, still so on day 50, with some
  30,000 to 200,000 credits each, at stations that sell none. A run of a month or more therefore judges a world whose
  haulers have stopped. Not part of this card, and it needs one of its own.
- **`stargates` past day 7.** The card named that world, but the slowdown was reproduced in `trading`. In `stargates` three ships' first
  seven days and fifteen established ships' first day print what the old code prints, with no ship dry; a day takes too long
  there to have gone further. A ship there that has fuel but finds no trade still prices some 150 cruises a look, as it did
  on day 1.
- **Wall time,** debug, the other lanes stopped (two frame captures ran on, 2026-12-26): day 1 took 9.7 s, day 22 30.4 s,
  day 32 4.3 s, day 37 10.0 s and day 38 8.1 s. The code before did not finish day 22 in 40 s.
- A dry ship's look still weighs each tender's sources, some 150 legs refused without an estimate, by day 50.

## Why

A run of a month or more is how a monopoly, a policy script's earnings and the regions' health are judged
([the balance script](../../../../scripts/balance.sh)). Release runs of five days are not held up by it.
