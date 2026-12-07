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
- **What the world's own traders are for:** filling out the world and keeping it ticking over when few
  players are on, and helping to fulfil the contracts that bring worlds the supplies they need to climb the
  tech tree.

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
  or work, and the job's never does. Someone who looks in twice a day leaves a docked ship about six hours
  on average, so the job should lose more than that at each stop: eight hours to begin with. On a hop of
  minutes between one world's stations that leaves the job about three stops a day, where a player at the
  screen makes dozens.
- **And poorer choices,** since a cruise between worlds takes days and eight hours matter less there: a good
  trade rather than the best, and less than a full hold.
- **The measure:** today's job, slowed to act only when a player looking in twice a day would, stands in for
  the diligent player. Run both from the same start, on short routes and long, and tune until the new job
  earns about half as much on each, a first guess.
- The pauses apply to players' ships and the world's own alike, as everything in the job does.

**Plan:** [Policies](../../../policies.md)
