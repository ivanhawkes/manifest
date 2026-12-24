---
title: 'The physical chain'
description: 'Extraction, transport and handling charges'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-25'
    due: null
    dependencies:
        - p1-ft-l06-resource-concessions-and-colonies
    references: null
---

The physical chain: the ends of the chain from a planet's ground to its consumers.

<!--more-->

Extraction beyond [L06](../corporate-power/p1-ft-l06-resource-concessions-and-colonies.md)'s
concessions, with reserves apart from rates; surface and orbital transport jobs between an
operation, a station's warehouse and local delivery; and warehouse handling charges at load-out and
receipt. Every leg checks capacity, time and ownership and saves its progress; no leg makes or
duplicates goods. **Done when** extracted goods reach a consumer through every leg, each charge paid
once to its operator, and the chain survives a save.

## Must complete first

[L06](../corporate-power/p1-ft-l06-resource-concessions-and-colonies.md) for the extraction rules.
Settle the transport jobs' capacity, timing and cost, and each handling charge's rate, basis and
payer.

## Built (2026-12-25)

- **The haul** (`Trade.cpp`, `Haul`; `World/Haulage.cpp`). An hourly round of each station's shuttles: up, what employers
  make from the land and what [extraction projects](../../../economy.md#extraction) mine; down, what people buy. A tote takes
  one to two hours. Goods on the ground and on their way are saved with their owner (`World::Hauled`), the round's figures on
  the market (`World::Haulage`).
- **Handling** (`World::PayHandling`) at each load and unload by a ship, a tender's, a freight's and a port's delivery
  included; the policies count it before they choose a trade, and unload only what the bids will take.
- **Reserves.** An employer digs what its region's `deposits` name, apart from its rate, and stops when it is gone.
- **Seen and set.** Both rates in `SetFees`, the console's `fees` and the client's `stations` screen in the four languages,
  with the last round's totes there, in the query, over the protocol and in `observe`.
- **The trial tool.** `manifest-traders --monopoly` has a player hold one station's haul and handling
  ([the balance check](../../../build-and-gates.md#the-balance-check)).

How it works: [the haul](../../../economy.md#the-haul), [fees](../../../stations.md#fees-by-fee-class).

**Split off:** industry on the ground, a recipe's inputs and outputs, a rank's upkeep, a plant's fuel and a project's goods,
[L128](../../01-to-do/economy/p8-ft-l128-industry-on-the-ground.md). They still change hands at the station.

## Decided ([D-220](../../../decision-ledger.md#d-220))

Best guesses, open to the owner's change (`balance.yaml`, `haulage`): who runs a leg, its room, time and cost, each charge's
rate, basis and payer, what an empty reserve does, and that neither a broke owner nor a broke operator strands a region.

- **How no scenario stalls.** The legs come with every station, so no scenario authors any. People start with three hours of
  each need, as brokers start with stock, and have twice the room their market is laid out for. Cassiopea's employer had a
  deposit of 0 while it dug tin; it now has 480 totes.
- **People buy by what their store lacks,** not by a need's pressure alone: what they buy takes hours to come, and they ran
  short before their price rose.
- **A station that seizes cargo handles it at its own cost.** Charged, a ship that could not pay owed more after each day's try.

## What a monopoly over a leg does

From a run of twelve bots in `trading`, debug, `--monopoly VenueKaupangr`: the same player holds Phestos's station at the
tuning's rates, or at the most a leg may charge. Phestos Highlands, 25,000 people, after 14 days:

| | Tuning's rates | Haul at 20% | Handling at 5% |
| --- | --- | --- | --- |
| The station's account | 48,238 | 212,855 | 63,663 |
| Essentials on sale, brought down, over base | 0.794 | 0.984 | 0.754 |
| All goods at the station, over base | 1.020 | 1.020 | 1.041 |
| The employer's funds | 628,000 | 500,000 | 611,000 |
| The people's funds | 5,367,000 | 5,331,000 | 5,371,000 |
| Happiness there | 61 | 60 | 60 |
| Totes the bots carried, everywhere | 2,628 | 2,628 | 2,525 |

- **The haul cannot be avoided, so its owner takes over four times as much.** The station's own price does not move: people pay
  24% more for the same goods at their door. Over three quarters of the extra comes from the region's employer.
- **Handling can be avoided.** Ships take their goods elsewhere, so ten times the rate brings in a third more; the bots carried
  4% less and the station's goods were 2% dearer.
- **Both at once, by day 17:** 266,925 credits against 57,920, the employer down to 421,000 from 599,000, happiness 56 against 59.
- **No one went short for it,** as people and employers are carried whatever they can pay. What an employer run dry does to its
  region was not reached: past day 19 this world is too slow to run in debug, before L49 too, as each ship estimates journeys
  of months at the lowest burn over and over.

Against the tool from before L49, two weeks in, the world is as well off or better: health 83.9 against 82.6, and as many regions
short, 8 of 12.

## Exit criterion

Met. What is mined or made goes up, is sold, carried, sold again, brought down and used: `trade` has the haul both ways, a
charge paid once, full shuttles, a broke employer, people short where there is no room, an emptied reserve, and a save on the way
each way carrying on alike; `company` a project's goods waiting for a company's money and for room, and each load's charge;
`procurement` a tender's and a freight's. In `fixture_prices` two traders' eight days conserve every credit and every tote,
less what is used and plus what is made, day by day. `fixture`'s day on the stepping thread alone is the same as over threads.

Five pinned world hashes moved, each for two reasons: bytes, the new fields of `Fees`, `Production` and `Pantry` and the
market's `Haulage`; and wished state, the stores people start with, the charges, Cassiopea's tin and, past the first hour, goods
waiting for the haul. For `company`'s save-and-replay case it was proved: with the fields unregistered and the stores, the
handling and the tin off, its old pin held, and with only the fields unregistered it did not. The other four (`fixture`,
`fixture_alone`, `fixture_governance`, `fixture_development`) run past an hour's round, which cannot be switched off, so for
them the two reasons are read from the code.

**Plan:** [Economy plan](../../../economy-and-development-plan.md#the-physical-chain-no-task-yet)
