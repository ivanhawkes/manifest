---
title: 'Landing pads drawn'
description: 'Pads and decks a pilot can judge distance by'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references:
        - p9-ft-l68-the-station-dressing
        - p0-ft-l103-thrusters-seen
        - p0-ft-l105-a-flight-hud
---

A pilot lands by eye: on a pad that is painted, numbered and lit, over a deck with enough on it to judge distance, height
and speed by.

<!--more-->

Asked for by the user on 2026-12-13, for the two days on flight. Today a station is drawn as bare decks and piers, and
the helm's numbers alone say where its pads are. The user, who has landed by hand: distance is very hard to judge over a
plain, untextured station, and help with it is important. Jettison's space sample drew them, and it went on 2026-11-22: its code is
at `52c1102d^`, `DressStation`, `Paint`, `Floodlights` and `ShowPadStates` in
`source/samples/space/src/Dressing.cpp`.

**Done when**, from the follow camera and the cockpit, in a local world and on a server:

1. **Each pad is drawn where the docks have it,** at its class's size: a plate, its outline, its number, and a line down
   its middle to an arrow showing which way the nose goes, so a ship lined up by eye is within the clamp's limits.
2. **Its lamps show its state:** free, taken, or held for another ship, told apart by more than colour alone.
3. **The player's own pad** blinks, and can be picked out from 2 km and from any other pad.
4. **Height is judged by eye** over the last 30 m: floodlights on the pad and the ship, the ship's shadow on the plate, and
   markings of a known size.
5. **The whole station gives scale.** Its decks, piers and hub have plating in panels of a known size, seams that converge
   with distance, edge lines along each drop, and windows and hatches of a person's size, so closing speed and height are
   felt from 500 m in to touchdown, with the HUD off.
6. **It is what the ship lands on:** a hull resting on its berth touches the plate as drawn, neither sunk in it nor over it.

## Plan

- Built by `HelmView` with the station's decks, from the layout's berths (`Dock::PlatformLayout`), and taken away with
  them. The simulation is not touched, so no pinned hash should move.
- **On a server** a Flight holds the player's own berth and its state alone. The others' states are sent only if that is a
  few bytes; otherwise theirs are shown as plain pads, with no state claimed.
- A station may have dozens of pads: they share models and are drawn as instances, with floodlights only on the pads near
  the ship. The frame's cost is measured at the largest station, on the GPU and lavapipe.
- The plating is a material, not geometry: the engine's `mesh_triplanar` textures a box by its metres with no texture
  coordinates. Coarse detail must carry at 500 m and fine detail appear near the deck, with no shimmer in between.
- The HUD's berth mark ([L105](../../03-done/graphical-client/p0-ft-l105-a-flight-hud.md)) and the pad's number agree.
- Tests: each berth of each layout has one pad at its place, way and size; the lamps for each state; the plate's height
  against a ship at rest. By eye: captures at 2 km, 200 m, 30 m and at rest, in sunlight and in shadow.

**Must complete first:** [L103](../../03-done/graphical-client/p0-ft-l103-thrusters-seen.md), which changes the same view.

**Not in it:** clamps that move, buggies and poles that are collided with, which are
[L108](p0-ft-l108-a-working-station.md), next after this; and [L68](p9-ft-l68-the-station-dressing.md)'s pad's look as data and
floodlights' shadows past the ship's own.
