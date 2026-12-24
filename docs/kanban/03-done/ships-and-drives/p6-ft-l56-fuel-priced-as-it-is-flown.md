---
title: 'Fuel priced as it is flown'
description: 'A journey''s fuel from the profile it flies'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references: null
---

A journey's fuel priced as it is flown: the fuel a cruise burns priced from the profile it flies
with its end speeds, leaving with its frame's velocity and arriving with its target's, and the
drift's acceleration priced as thrust, where today a journey is priced from rest to rest, more than
it burns.

<!--more-->

**Done when** a journey's quoted fuel matches what its cruise burns within a stated tolerance,
through the fast-forward and a save alike, tested in `travel`.

**Plan:** [Travel](../../../travel.md#the-fuel-a-leg-burns), [space](../../../space.md#cruising)

**Built:**

- `Space::SettleCruise` gives what the drive thrusts to fly the course it settles
  (`SettledCruise::pushes`): the profile's own thrust with its end speeds, the drift's, and what turns the
  ship round the course's bends, added as one push in 16 stretches of each of the profile's phases, 64 on a
  course that bends. What they ask past the phase's acceleration is thrust for longer at it.
- `Travel::Burned` prices those pushes, and nothing else prices a cruise: the quote, admission, the
  settlement as a ship clears and a gate's onward cruise settle the course for every drive with a profile.
- `Travel::Estimated` (`Space::EstimateCruise`) solves a cruise to the second, round the bodies its ends
  orbit and with no keepout checked, for a policy's estimate and a journey's cruises past its first gate. A
  job's decision estimates each cruise once.

**Decided** ([D-203](../../../decision-ledger.md#d-203)): a ship admitted with the fuel is never refused as
it clears for a course that settles longer; it flies on what its tanks hold, where it failed
`CruiseRefused`. Best guesses: a policy holds its tanks to 1% more than it estimates
(`kEstimatedFuelShare`), and the counts of stretches.

**What it changed:** matching the velocities of two stations or planets costs fuel at any thrust, so a hop
round one planet costs a ship more, and the slowest burn no longer nears nothing: Phestos to Briseis at 1%
of thrust and 0.1 g takes the starter 109 kg. An override burns a little more than crossing does, so a
policy flying at the most its magazine reaches takes none.

**Left as it was:** the fuel's mass counts at the start. Jettison's transit has the drift's place but not
its acceleration, so `DriftAcceleration` is in Manifest's `Cruise.cpp`.

**Exit criterion met:** in `travel`, four burns from Phestos, three to Briseis and one round the planet, are
each quoted, settled and flown through the fast-forward, and a save of each flown on alike; what the ship's
places say it thrust is within 1% of the fuel settled, and of the quote between planets. The pulse drive is
within 1% and a unit there, and the hauler within 1% in `fixture`.
