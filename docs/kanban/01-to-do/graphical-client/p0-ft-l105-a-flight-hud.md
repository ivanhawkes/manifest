---
title: 'A flight HUD'
description: 'Optional, what a pilot reads as they fly'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references:
        - p0-ft-l102-hull-damage-shown-to-the-pilot
        - p0-ft-l103-thrusters-seen
        - p9-ft-l106-instruments-in-the-cabin
---

At the helm, an optional head-up display shows what a pilot reads as they fly, laid over the view and not in a panel.

<!--more-->

Asked for by the user on 2026-12-13. Today the helm has a panel of text: speed, throttle, flight assist, the berth's
measures and the buttons.

**Done when** the HUD can be turned on and off by a key, a gamepad button and a setting that is kept, each remappable;
it reads in all four languages, in every view, at 16:9 and 21:9; and each reading below is right in a local world and
on a server.

| Reading | Where it comes from |
| --- | --- |
| Speed against the station, and the closing speed | Tracked (`HelmReadout`) |
| Which way the ship is drifting, marked in the view | Its velocity against the station |
| Throttle asked for, and the thrust fired on each axis | The throttle's setpoint; `Physics::Thrust` |
| Gravity equivalent, in g | The thrust fired times the hull's acceleration: up to about 3 g ahead and 1.5 g each other way |
| Engine heat | Not simulated. It shows the warmth L103 works out for the nozzles' glow, and affects nothing |
| Shield strength | Not simulated: a hull's rating in MW only, which nothing drains. Shown for a hull that has one, marked as a rating; the starter has none |
| Hull: what its repairs stand at, and the warning of a hard landing | [L102](../../03-done/graphical-client/p0-ft-l102-hull-damage-shown-to-the-pilot.md), delivered with this |
| Height over the deck, or whatever is under the ship, and how fast it is closing | A ray down from the ship, with or without a berth held |
| Reaction mass, fuel pellets and days of oxygen | Tracked |
| Flight assist, and the station flown by | Tracked |
| The berth's distance, its bearing as a mark in the view, and the clamp's limits | Tracked |

**Must complete first:** L101, whose live key names change the same screen; L103 for the engine heat.

## Plan

- One set of readings, `HelmReadout`, feeds the HUD, the panel and, later, the cabin's instruments, so none works a
  number out for itself.
- The HUD is quiet: a reading that is at rest is dim, and one that needs the pilot is bright. What is not simulated is
  never shown as if it were.
- The panel's buttons stay, in a smaller panel; its readings move to the HUD, and come back to the panel while the HUD is
  off, so nothing is lost by turning it off.
- Marks in the view are placed by the camera each frame, and go to the edge, as an arrow, for what is out of sight.
- Each key shown is live (L101).

**Not in it:** shields or engine heat that do anything, targets and weapons, and a layout the player arranges.
