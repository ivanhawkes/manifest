---
title: 'Auto-trading worse than a player'
description: 'Thinking time, and a check it earns less'
date: '2026-12-07'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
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
  first, until the brokers filled, and 15% at the end. [L50](../../01-to-do/economy/p8-ft-l50-recipe-production.md)'s recipes
  would use them.

**The levers hardly matter** (runs of c31b51e's rules, stopped on 2026-12-09 as later work replaced them). Credits a
company at hour 144 with 30 ships: 38,237 as it was, 40,896 with water made at Brokkr and Jotunheimr, 40,436 with
moongate tolls halved, 41,359 with all tolls halved and 41,742 with both. With both, 20 ships had 55,799 then and 45
had 33,827 at hour 96. Sinks for the metals did far more
([L79](../../01-to-do/economy/p1-ft-l79-development-by-ranks.md#the-first-trials-2026-12-09)).

## Settled and built (2026-12-12)

The lead settled what was proposed for when this was planned, and it was built:

- **Pauses as a wait in the job,** saved with it (`Job::waitUntil`): `autopilot.dockedHours` after its ship docks,
  before it buys, sells or chooses there; `autopilot.choosingHours` after it sells or delivers, before it chooses
  again; and `autopilot.biddingHours` from a tender's publication before it bids on it. A route's seconds count the
  pause at each docking, so a trade is weighed by what it makes an hour with them, and a contract is bid on or taken
  only where it can still be delivered in time. A quiet world passes over a pause.
- **Hours, not minutes:** 5 after docking, 3 before choosing and 1 before a bid, tuned from a first guess of 4 and 2.
  A stop where it sells and chooses again costs it eight hours, one where it only buys five, so short hops make at
  most three or four stops a day.
- **Poorer choices:** any good trade (`autopilot.goodTradeShare`, as before) and half the totes that would make the
  most, rounded up (`autopilot.lotShare`, 0.5). A share of the hold, as proposed, changed nothing: the bots' lots were
  5 to 8 totes of the starter's 160 at the median, so the hold seldom limits a trade, and the share is of the lot.
- **The same for every ship on a policy,** players' and the world's own, until the world's own were set apart
  ([below](#decided-the-users-2026-12-12)).
- **The fixtures** keep pauses of a minute or so and whole lots (the `quick-batches` overlay), so their loops still
  see ships trade. The development fixture, on the shipped tuning, moved its world hash, and Bea buys salt there now:
  Glaukos has sold its soap by then.

[Policies](../../../policies.md#pauses) describes it.

## The runs (2026-12-12)

`manifest-traders --scenario <scenario> --players <n> --hours <h> --every 12` in a new world, each company from
25,000 credits, one run of each. The player is the job as it was (an overlay setting the three pauses to 0 and
`lotShare` to 1) on its policy only in a player's visits, `--visits 10`: from 19:00 to 22:00 and ten minutes at 08:00,
12:00 and 16:00 of each simulated day, the run starting at midnight. A company's earnings are its wealth (its account
and its lot's cost) less the 25,000. Short routes are `stargates`'s, whose trades take hours by moongate and gate;
long ones `trading`'s, whose trades that paid were the cruises of four and a half days between Phestos and Briseis,
the companies' wealth flat for days at a time.

Tuning, each against the player's earnings in the same world (bidding 1 hour throughout):

| After docking, before choosing | Lot | `stargates`, 15 ships, 48 h | Of the player's 70,476 | `trading`, 8 ships, 240 h | Of the player's 18,264 |
| --- | --- | --- | --- | --- | --- |
| 4 h, 2 h | all | 45,942 | 65% | 15,018 | 82% |
| 4 h, 2 h | 0.75 | 38,295 | 54% | 10,547 | 58% |
| 4 h, 2 h | 0.5 | 31,410 | 45% | 11,118 | 61% |
| 5 h, 3 h | 0.5 | 22,491 | 32% | 9,758 | 53% |
| 6 h, 3 h | 0.5 | 17,674 | 25% | | |

Kept at 5, 3 and 0.5. On those:

| World | Ships | Hours | The job | The player | Its share | Lots bought, job and player | Contracts fulfilled and running, job; player |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `stargates` | 5 | 120 | 158,231 | 400,331 | 40% | 47, 93 | 14 and 1; 16 and 4 |
| `stargates` | 15 | 48 | 22,491 | 70,476 | 32% | 60, 125 | 9 and 14; 11 and 14 |
| `stargates` | 15 | 120 | 104,620 | 186,927 | 56% | 137, 286 | 36 and 12; 51 and 13 |
| `stargates` | 30 | 48 | 18,725 | 39,945 | 47% | 111, 224 | 22 and 23; 22 and 24 |
| `trading` | 8 | 240 | 9,758 | 18,264 | 53% | 41, 65 | 4 and 3; 1 and 4 |

- **It delivers what it wins:** no contract defaulted in any run, the job's or the player's.
- **The player's world runs short.** Each pair is two worlds: with 15 ships for five days the player's ships hauled
  3,808 totes to the job's 814, and in the last day the job made 36,729 credits a company to the player's 22,332, from
  markets the player's ships had drained in theirs. The share is highest there.
- **At 6 hours and 3,** 5 ships for 120 hours made 105,285, 26% of the player's.

## Decided (the user's, 2026-12-12)

- **The world's own traders run without the players' handicap,** or with a lighter one of their own, so that they
  keep the world fed as their purpose says: with it, [L79](../../01-to-do/economy/p1-ft-l79-development-by-ranks.md#the-fourth-trials-2026-12-12)'s
  world starved, its ships carrying about a twentieth of what they had. Players' standing policies keep the pauses and
  half lots.
- **The fair measure is in one world:** the stand-in player and the paused job trading side by side from the same
  start, on short and long routes as before, tuned until the job earns at most about half as much.
- **Then L79's 15-day trial again,** to see the world fed.

## The world's own traders (2026-12-12)

Built on the smallest design, a tuning block each and a flag on the policy:

- **Two handicaps:** `autopilot.players` (5, 3 and 1 hours, half lots) and `autopilot.world` (none, whole lots), each
  the three pauses and `lotShare`; `goodTradeShare` and the rest stay one for both.
- **A policy is the world's own** (`World::Policy`'s `worldTrader`, saved) when its owner is the world's as it is set:
  a scenario's NPC traders and a retired player's ships. A player cannot set it.
- **`manifest-traders`** marks its ships the world's own traders, as the world's own companies would be but for buying
  regions, which its established start would set off at once. `--jobs <n>` makes n of them, spread among the rest,
  players' ships on policies, always on, so that with `--visits` the two trade in one world.
- **The pins:** `fixture_alone`'s moved with the saved flag's bytes and with Nia, the overlay's NPC, now unpaused;
  `fixture_development`'s with the bytes alone (each shown by building without the flag, then without its use).

## One world (2026-12-12)

`manifest-traders --scenario <scenario> --players <n> --jobs <n/2> --visits 10` in a new world, each company from
25,000 credits, one run of each: half the ships the stand-in player, today's job on the world's handicap, on only in a
player's visits as before; the other half the job on the players' handicap, always on. Earnings as before.

| Players' handicap | `stargates`, 15 and 15 ships, 120 h: the job | The player | Its share | `trading`, 4 and 4 ships, 720 h: the job | The player | Its share |
| --- | --- | --- | --- | --- | --- | --- |
| 5 h, 3 h, half lots | 49,489 | 179,529 | 28% | 23,940 | 89,042 | 27% |
| 4 h, 2 h, half lots | 64,741 | 154,637 | 42% | 33,720 | 93,980 | 36% |
| 4 h, 2 h, three quarters | 81,711 | 161,984 | 50% | 65,334 | 83,697 | 78% |
| 8 h, 4 h, half lots | | | | 16,022 | 104,229 | 15% |
| 5 h, 3 h, a quarter | | | | 17,802 | 99,614 | 18% |

- **Kept at 5, 3 and half lots:** the job earns 28% of the player on short routes and 27% on long ones. Over 240 hours of
  `trading`, whose few paying trades are cruises of days, it made 7,508 to the player's 11,995 (63%), a share that
  swings with which ship lands which cruise. 4 and 2 hours would bring the short routes to 42%, if a lighter
  handicap is wanted.
- **In one world the job does better than apart:** at 48 hours on `stargates` it made 23% of the player's, where in
  separate worlds it made 32%; the player no longer drains a world of its own.
- **Lots and contracts,** `stargates` at 5 and 3: the job bought 125 lots to the player's 285, and fulfilled 40
  contracts with 9 running, to the player's 34 and 3. No contract defaulted.
- **A stand-in turned on by its command** decides once, in that step, as a player's job: each evening began with a
  five-hour pause after docking, and the job earned 121% of the player's. The tool now turns policies on and off
  between steps.

**Open, for tuning as the game goes:** runs past five days in `stargates`, and whether the world's own traders
need a lighter handicap of their own once players trade beside them.

**Plan:** [Policies](../../../policies.md)
