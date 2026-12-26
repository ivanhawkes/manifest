---
title: 'Ships out of pellets'
description: 'Fuel at every station, and brought to a stuck ship'
date: '2026-12-26'
author: Ivan Hawkes
params:
    completionDate: '2026-12-26'
    due: null
    dependencies:
        - p7-is-l131-the-traders-tool-slows-past-day-19
    references: null
---

Fuel at every station, and brought to a stuck ship.

<!--more-->

Found by [L131](p7-is-l131-the-traders-tool-slows-past-day-19.md): all twelve bots of a `trading` run sat dry by day
44, for good. The user's rulings, 2026-12-26, are in [D-224](../../../decision-ledger.md#d-224).

## The cause

A station's maker sells to its broker at no less than its wages, 0.45 of the base price. A good no market row wants
was priced at the bottom of the clamp, 0.2 of the base price, and there a broker's best bid at a bare shelf is at most
0.448 of it. So the two totes of pellets a refinery started with were sold once and never replaced. The makers held
the rest: by day 45 of `governance`, 1,242 totes of wheat and 20,478 of water, above bare shelves and hungry people.

## Built

- **Refineries** make 8 kg of pellets a day, not 2, and hold eight totes, not two; every other station with a market
  keeps [a reserve](../../../travel.md#pellets-at-every-station) of two, in `trading`, `governance` and `stargates`.
- **The price clamp's least** is 0.25, not 0.2 (`kMinPriceFactor`): it moves only goods with next to no demand laid
  out.
- **[Fuel brought](../../../travel.md#fuel-brought-to-a-ship)** to a docked ship (`Travel::CallFuel`), and a job that
  blocks [stranded](../../../policies.md#blocked-jobs-and-retries) calls for it.
- **On the screens:** the warning beside a trip, the call's button and *Fuel wanted* on the market's *Tenders* tab
  ([client](../../../client.md#screens)), in the four languages; `refuel <ship> call` in the console.

## Before and after

Twelve bots, `trading`, 45 days. Dry is under 50 g of pellets and nowhere to go. A seed is another draw of the bots'
choices.

| | Dry on day 30 | On day 44 | Trades | Credits a company | Pellets hauled |
| --- | --- | --- | --- | --- | --- |
| Before | 8 | 12 | 545 | 84,428 | 0 |
| Before, second seed | 8 | 11 | 575 | 73,766 | 0 |
| After | 0 | 0 | 902 | 98,293 | 16 |
| After, second seed | 0 | 0 | 858 | 97,297 | 13 |
| After, third seed | 0 | 0 | 859 | 92,700 | 13 |

- **No reserve was ever bare** on the hour, in 10,810 looks a seed, and no bot needed a call: the first run with calls
  built is the same, line for line, as without. A save of the old world's day 20, one ship already dry, was run on to
  day 46 with them: no ship was dry at any hour. Without calls three were by day 25.
- **`stargates`,** 15 bots, 5 days: 897 trades against 887, 0 dry in both, and 346,873 credits a company against
  373,916. A ship is now charged for pellets from its first trip, where one that had never bought any reckoned them
  free, so bots fly between planets at half thrust, 5.1 days rather than 4.5.
- **`governance`,** 3 bots, 45 days: health 63.1 against 40.4, and nothing a maker holds is off its shelf at the end.
  It is still short of salt, soap and medicine.
- **Automatic trading stays the worse.** Four of twelve ships on players' standing policies, 45 days, two seeds:
  28,749 and 34,921 credits a company, from 25,000, against 133,218 and 130,105 for the world's own traders beside
  them, who wait as little as a diligent player. Before, 57,465 and 39,832 against 110,272 and 106,787, with all
  twelve dry at the end: they flew on the fuel they started with. Now each buys a tote around day 23, half a small
  company's credits, and goes on earning.

## The same fault in other goods

The `trade` suite now holds every good a station makes, in all three scenarios, to a bid at or over its maker's wages
at a bare shelf. Before the clamp moved it failed these. All are plainly the one mistake and the one number mends them
all.

| Scenario | Fuels | Other goods |
| --- | --- | --- |
| `trading` | Fusion pellets (0.68 of the wages), reaction mass, deuterium pellets, pulse units (0.996) | None |
| `stargates` | The same (pellets 0.91) | High-bandwidth memory, polysilicon (0.91), quartz (0.97), phosphorus (0.98), coal (0.99), nitrogen (0.996) |
| `governance` | The same but pulse units (pellets 0.68) | Beans, lentils (0.985), oats (0.993), barley (0.995), chickpeas, peas, wheat, drinking water (0.996) |

## Decided

- **Calls cost more than any station's pellets,** for every hull (`travel`), and none is free: a company that owes may
  call, since refusing would leave its ship stuck, and owes each call whole. It keeps one docking fee, or it could not
  use the fuel.
- **A ship hand-flown** burns no fuel, so it lands wherever its pilot can reach and calls there; past its air the tug
  takes it to a station ([D-209](../../../decision-ledger.md#d-209)).
- **Old saves** load. A reserve then starts empty and bids, and is filled as traders bring pellets. A hosted world
  refuses to open under other content, as it does for any change ([D-111](../../../decision-ledger.md#d-111)).
- **[L128](p8-ft-l128-industry-on-the-ground.md)** moved none of these numbers: refineries work from the land, and no
  region has a fusion plant yet. One would draw 0.3 totes a day from its station's reserve.
- **Six pinned hashes moved** with the prices (`fixture`, `fixture_alone`, `fixture_governance`,
  `fixture_development`, `company`'s over `governance`, which has its old value with the old data), and `fixture_burn`'s light lot flies at half thrust.

## Exit criterion

Met: over three seeds of 45 days no bot is left without fuel, against eleven and twelve of twelve before.

## Not checked

- An automatic ship with little money pays for its first tote what it earned in up to three weeks of these runs.
  Whether that is too hard on a new player is for the balance pass.
- The five days of `stargates` are too few to see a ship run dry. How often a player calls, and whether *Fuel wanted*
  is noticed, is for play.
- The words in French, German and Japanese are first drafts.
