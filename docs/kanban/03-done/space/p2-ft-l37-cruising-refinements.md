---
title: 'Cruising refinements'
description: 'End speeds, frames'' velocities and drift'
date: '2026-11-28'
author: Ivan Hawkes
params:
    completionDate: '2026-11-28'
    due: null
    dependencies: null
    references: null
---

Cruising refinements.

<!--more-->

**Done 2026-11-28**: a cruise leaves with its frame's and its own velocity and arrives with its
target frame's, relative to its carrier, on Jettison's end speeds where the profile meets them and a
drift for the rest (a crossing drive drifts it all; the power law still eases), retiring W22b's
motion blend, its re-plotting and `Cruising::departureBody`/`arrivalBody` (now
`departureVelocity`/`arrivalVelocity`); bodies in the way placed where the ship passes nearest them
as flown (`kPassSamples`, 64, closer at the ends); turns bent round on 16-point curves; a cruise to
a ship (`Cruise::targetShip`, 1 km off, re-aimed each step, broken off if lost);
`Space::BreakOffCruise` (`CruiseBrokenOff`, `NotCruising`); a ship that came out at rest
(`Space::CameOut`) moved 250 m off by the next arrival in its place (D-127). Each tested in `space`
(98 cases). Pins moved: company by bytes (the new component, proven by reverting its registration),
fixture_alone by CameOut, fixture, fixture_governance and fixture_development by CameOut and the
bodies' placement (proven by reverting both); flight's held. All 69 Debug suites pass. With the pin
move to Jettison de530e8 (requires by identifier, the client in the tools' palette).
