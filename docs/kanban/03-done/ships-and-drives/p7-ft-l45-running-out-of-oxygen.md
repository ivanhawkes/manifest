---
title: 'Running out of oxygen'
description: 'What an exhausted ship suffers'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references: null
---

Running out of oxygen: a ship whose oxygen or scrubbing is exhausted suffered nothing.

<!--more-->

**Done when** an exhausted ship meets the chosen consequence, through the fast-forward and a save
alike.

## Settled (the user's, 2026-12-24)

A rescue: the ship is towed to the nearest station, and its company pays a large fee but keeps the ship and its cargo, so it
hurts without wiping a player out.

**Plan:** [Travel: rescues](../../../travel.md#rescues), [D-094](../../../decision-ledger.md#d-094),
[D-209](../../../decision-ledger.md#d-209)

## Built (2026-12-24)

**Done:** a ship off its pad with its oxygen or its scrubbing spent is towed to the nearest station that takes it, and pays
as it docks, to the same hash stepped, passed over by the fast-forward and continued from a save part-way.

- **One system**, `manifest.rescue`, after the helm's and before life support, and one saved field,
  `World::Journey::rescueFee`: a tow is a journey, so the engine's cruise, docks, saves and snapshots serve it as they are.
- **One reading of a ship's air**, `World::AirOf`: the rescue, its fast-forward, the policy's estimate and the client
  use it.
- **A policy** restocks where it is docked and flies nothing its air would not last (`Policy::Route::airLasts`). Until now
  none bought oxygen or cartridges, so every bot would have been rescued after a month.
- **The client's** travel screen warns under five days of air and beside each trip too long for it, says a tow is under way and
  its price, and says what the last one cost, in the four languages. The HUD's days are now the less of oxygen and
  scrubbing.
- **Numbers**, all best guesses: `rescue` in `data/tuning/balance.yaml` (a fee of 50 docking fees, a tow at 0.25 g, 10 days
  of air left); a policy's half-full restock, and its margins of one day and six.

**Left out:** a tug to see; a tow for a ship that is only out of fuel; a rescue in a system where no station will take the
ship and no gate leads out.

**Evidence:** `travel` (`RescueTests.cpp`: oxygen and scrubbing, docked never, no air at the start, the debt, a ship coming in, one
flown by hand, raiders, the tow's pace, fast-forward and a save; `BookingTests.cpp`: a port that denies the company),
`company_expeditions` (out through a pair, its held return given back), `policy` (restocking, the margins, a job after a rescue, forty
days of the scenario's traders with none), `content` (the refusals), `client_model` and `client_screens`. Four fixture
hashes moved for the journey's new field alone: with it unregistered every old pin held.
