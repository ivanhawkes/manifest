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
- **Staggered supply:** every batch starts together and takes about a day, so new stock lands at once. To build.

## The balance runs (2026-12-08)

Sixty ships for 48 hours in the bigger world, each setting run once:

- **The two settings matter little:** companies ended at 19,188 credits with every ship taking the best trade and
  no cap, 20,216 to 22,505 with the others, from 25,000. Kept at 0.5 and 4.
- **Ships flood the stations they sell at.** The cap counts only ships on their way to buy. Half the lots
  bought were for a station another ship was already taking the same good to, and trades estimated to make
  14,722 credits a ship lost 4,200. Proposed: count the lots already on their way against a station's bids.
- **Trade comes in daily waves,** ships idle from about 12 hours after each batch lands.
- How many ships the world keeps busy: [L12](../space/p2-ft-l12-a-generated-frontier.md).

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
