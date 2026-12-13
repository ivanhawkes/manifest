---
title: 'A flight HUD'
description: 'Optional, what a pilot reads as they fly'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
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
| Hull: what its repairs stand at, and the warning of a hard landing | [L102](p0-ft-l102-hull-damage-shown-to-the-pilot.md), delivered with this |
| Height over the deck, or whatever is under the ship, and how fast it is closing | A ray down from the ship, with or without a berth held |
| Reaction mass, fuel pellets and days of oxygen | Tracked |
| Flight assist, and the station flown by | Tracked |
| The berth's distance, its bearing as a mark in the view, and the clamp's limits | Tracked |

**Done 2026-12-13.** Built as [the HUD](../../../client.md#the-hud)
describes it: `hud.rml` over `HelmReadout`, its marks placed by `HudMarks`, and the helm's panel with its buttons alone
while the HUD is on. Decided on the way:

- **Defaults:** H, the d-pad's right, and no joystick button; on from the start. Neither input was on anything.
- **The height** reads 250 m down and is large in the last 30. Its rate is along the surface's normal, not the ship's own
  axis: upright they are one, and leaning, the normal's is what a contact is billed for, so the warning shows the same
  number. The hard-landing warning now follows what is below the ship, with or without a berth.
- **A ship clamped or resting** shows no gravity: what its thrusters fire, if anything, moves nothing.
- **Ships streamed near** are placed on the station as the predicted world has it, as the view draws them.
- **Engine heat** is a bar from its left with no figure: it affects nothing.
- **Shields** show the hull's own rating, without the systems a company fits, which the snapshot does not resolve.
- **The HUD gives way to a screen** shown over the view, and the panel has the readings then.
- `fly` in the console holds the helm's controls, for captures, which have no gamepad.

The criterion is met by `client_model` (each reading in a local world, over the deck, another ship and nothing; the height and
the warning in the world a server's client predicts, and over a ship streamed to it; the stores and the shields; the marks'
places, arrows and slack), `client_screens` (on and off, every group apart in four languages at 16:9 and 21:9) and
`client_serve` (the HUD read on a server). At rest a frame allocates nothing in the UI; in motion, as much as the panel did.

## What remains

- The user's check in flight, with a PS5 pad and on a lit planet's side.
