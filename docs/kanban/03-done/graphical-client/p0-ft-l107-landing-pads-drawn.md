---
title: 'Landing pads drawn'
description: 'Pads and decks a pilot can judge distance by'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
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

**Built 2026-12-13** ([D-186](../../../decision-ledger.md#d-186), [client: the helm](../../../client.md#the-model)):

- **The deck first**, since a plain one was the complaint: plating in three sizes, so one carries from afar and another
  appears near, storeys, windows and doors in the walls, and a lit line along each drop. The textures are the game's own,
  drawn by a script: Jettison's plating is test content of one small scale, repeating every 8 m.
- **The pads**, with the number, outline, line and arrow, and the marks and lamps that tell their states by shape. The old
  sample's paint was followed; its poles, lamps and floodlights were made again to the layout's berths.
- **A `landing` view**, next after the cockpit in the view button's turn: straight down from under the belly, the nose at the
  top. Nothing else shows a pilot the pad from over it.
- **Two rings about a pad's middle**, 2 m and 0.5 m: the clamps hold a ship whose middle is in the larger, and the smaller is
  still in sight at 1 m, where that view had shown the centre line alone.
- **A landing light** under the ship, its circle closing with the height, for a deck turned from the sun: local lights
  cast no shadow in Jettison.
- **Every berth's state in a Flight**, 88 bytes for 20 berths on one of 1,041.
- **No landing legs.** They were made for the hauler, whose underside was over its hull's box, and went once
  [L104](p0-ft-l104-ship-models.md)'s four models came, each with its lowest point on its box's floor.

**Seen**, in captures on lavapipe at 1280 x 720, of a starter flown by the console's `fly` to its berth at Phestos's highport:

| From | Follow and cockpit | Can it be judged? |
| --- | --- | --- |
| 2 km | the whole cross, its bays of plating, the own pad a white-blue light that blinks | which way and how it lies, yes; how far, by the cross's size once it is known |
| 500 m | bays in rows, the poles, the pads' outlines, the converging edge lights | yes |
| 100 m, 30 m | plates and hatches, the pad's number, the ship's shadow | yes |
| 5 m and less | follow: the pad under the tail, the poles beside; cockpit: the next pad ahead alone | by follow, yes; by the cockpit only how low she is, not where |
| `landing`, 53 m to 1 m | the pad, then its metre grid, then the rings | yes, at every height, until she touches |

With the nose level the cockpit's sill hides all below 8 degrees, so a pad is seen from it only by pointing the nose at it. The
`landing` view keeps the starter's pad whole, its corner marks with it, down to about 9 m, and at 30 m the pad is 30% of the
frame's height: its 10 m cannot fill a view of 60 degrees from there. A freighter's 180 m pad overfills it.

By test: every berth's pad, its place, way and size; the signs, in a world and from a server; the own pad's lamps at 1.9 km;
the plate against a ship at rest; the poles on the deck and 3 m clear of every pad; each hull's `landing` view. The
starter was landed by hand, clamped, and lay on its plate.

**The cost:** the larger station, the drydock, is 714 meshes in 9 looks, so 9 instanced draws a view, and 108 lights, at
most 36 of them lit. The highport took 204 ms a frame on lavapipe (Debug, 90 frames, another lane building) where the plain
boxes took 88 with the old, lighter ship; the drydock, and a GPU, are not timed here.

Not seen: a pad held or taken, a server's station, and a planet's shadow, which the client does not draw: its sun is a fixed
light in the scene. No pinned hash was changed.

For [L108](../../01-to-do/graphical-client/p0-ft-l108-a-working-station.md): `Content::PadPoles` gives the poles' places from a
layout. Boxes added to its decks to make them solid are not to be drawn as decks too.

## Plan

- Built by `HelmView` with the station's decks, from the layout's berths (`Dock::PlatformLayout`), and taken away with
  them. The simulation is not touched, so no pinned hash should move.
- **On a server** a Flight holds the player's own berth and its state alone. The others' states are sent only if that is a
  few bytes; otherwise theirs are shown as plain pads, with no state claimed.
- A station may have dozens of pads: they share models and are drawn as instances, with floodlights only on the pads near
  the ship. The frame's cost is measured at the largest station, on the GPU and lavapipe.
- The plating is a material, not geometry: the engine's `mesh_triplanar` textures a box by its metres with no texture
  coordinates. Coarse detail must carry at 500 m and fine detail appear near the deck, with no shimmer in between.
- The HUD's berth mark ([L105](p0-ft-l105-a-flight-hud.md)) and the pad's number agree.
- Tests: each berth of each layout has one pad at its place, way and size; the lamps for each state; the plate's height
  against a ship at rest. By eye: captures at 2 km, 200 m, 30 m and at rest, in sunlight and in shadow.

**Must complete first:** [L103](p0-ft-l103-thrusters-seen.md), which changes the same view.

**Not in it:** clamps that move, buggies and poles that are collided with, which are
[L108](../../01-to-do/graphical-client/p0-ft-l108-a-working-station.md), next after this; and [L68](../../01-to-do/graphical-client/p9-ft-l68-the-station-dressing.md)'s pad's look as data and
floodlights' shadows past the ship's own.
