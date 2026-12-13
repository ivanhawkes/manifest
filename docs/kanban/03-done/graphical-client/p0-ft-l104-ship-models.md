---
title: 'Ship models'
description: 'A model for each size of ship that flies'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
    due: null
    dependencies: null
    references:
        - p0-ft-l103-thrusters-seen
        - p9-ft-l67-a-bodys-look-as-data
        - p0-ft-l95-helm-views-and-typed-settings
---

Each ship that flies is drawn as a ship of its own size and shape, the player's and everyone else's.

<!--more-->

Asked for by the user on 2026-12-13: two days on the flight controls and systems looking and feeling good. Today the
flown ship is `hauler-a`, a demonstration model scaled to its hull's length, and every other ship is an orange box. The
starter is 9.8 m long and 1.8 m high, so a hauler scaled to it does not match the box it collides by, and a hull seems
to touch, or to miss, where it does not.

**Done when** each hull the trading world flies is drawn by a model that fills its collision box, from the docks, the
helm's views and another player's ship; its ports are where its nozzles are modelled; and each model has been seen by
the user.

**Built 2026-12-13** ([D-185](../../../decision-ledger.md#d-185),
[client: the helm](../../../client.md#the-model)). The user saw the models that day: "Canopy glass is properly
transparent. The models look great!"

- **`scripts/make-ship-models.py`** makes all four, byte for byte the same each run, with the seven library materials they
  share (at most six a ship) and their look files, so a port is where its nozzle is modelled. It reads each hull's size
  from `data/docks/hulls` and refuses a ship that does not fill its box to 0.1 mm.

  | Hull | Model | Triangles | Engines, jets |
  | --- | --- | --- | --- |
  | `hull-lone-trader-starter` | `starter-a` | 59,082 | 2, 14 |
  | `hull-trader-long-haul` | `trader-long-haul-a` | 79,690 | 2, 14 |
  | `hull-freighter-medium` | `freighter-medium-a` | 79,832 | 3, 14 |
  | `hull-pulse-carrier` | `pulse-carrier-a` | 79,354 | 5, 14: its pulse plate, and four bells for the docks |

- **The glass is a mesh of its own.** Jettison draws a mesh by meshlets only when all of it is opaque, so a pane in the
  hull's mesh kept the whole ship off them: twenty ships draw 1,367,000 triangles by index and 402,000 by
  meshlets (1080p, lavapipe). It is a single sheet, since the glass program draws both sides and a closed pane tints twice.
- **Seats:** the starter has a camera file, its seat in the canopy, from which nothing of the ship is before the pilot but
  the windscreen's posts; its braking jets are on the nacelles, behind the eye, so their puffs are not seen from it, and need not
  be: the [HUD](p0-ft-l105-a-flight-hud.md) shows the thrust there.
  The medium freighter has one too, the default's seat being in its bridge's roof. The trader and the carrier keep the
  default's, which is just ahead of their bridges' windows.
- **Any other hull is drawn as the pulse carrier**, the default look, scaled evenly to its length: the nearest by length of
  the four for 11 of the 21, and within 26% of their beams. The plan's nearest by length for each, fitted to its box,
  a look file cannot say: it is the whole look of one hull, and scales by length alone. It would take a copy of the
  ports for each hull, or a new field; no scenario gives anyone those hulls, so neither was made. The seven under 26 m,
  nearer the starter, would be drawn at 40% of their beam, and wait until a scenario gives one out.
- **The steel is 0.4 metal, not all metal**: with only the sun to mirror, bare metal was nearly black in the engine, which
  Blender's pictures did not show.

Checked: the four models' box, closed shells, normals, faces that fight and each nozzle open with nothing in its exhaust,
by a checker run beside the work and not kept, since at 150 lines it is no small option of the models' script, which
itself refuses only a wrong box; `client_model` (which ports each look fires, and each model's length its
hull's), `client_screens`, `client_smoke`, `client_serve` and `mod`; and by eye, in offscreen captures on lavapipe, the
starter on its pad, climbing, full ahead, braking, yawing and pitching from the follow, cockpit and fixed views, the
freighter full ahead, and the other two on a pad, all before the steel was changed.

**What twenty cost**, five of each and a sky, no plumes or station, in Jettison's `render_test` (Release, 1920 x 1080, 300 frames,
medians of three runs, 2026-12-13, other lanes building):

| | By meshlets | By index |
| --- | --- | --- |
| RTX 5060 Ti | 0.90 ms a frame | 1.71 ms |
| RTX 5070 Ti | 0.49 ms | 0.90 ms |
| lavapipe, 3 frames | 713 ms | 1,971 ms |

## Not done

- Another player's ship is drawn by its look (`client_screens`), but no picture of one has been taken.
- In the sun's light alone, a bridge's inside is nearly black.

## Plan

- **Four models**, for the hulls in play: the starter (9.8 x 6.4 x 1.8 m), the long-haul trader (56 x 28 x 14), the
  medium freighter (120 x 40 x 25) and the pulse carrier (280 x 76 x 56), each built to its box. Any other hull takes
  the nearest by length, fitted to its own box.
- **Built in Blender by script**, headless, as `scripts/make-demo-models.py` made the hauler, so each is made again the
  same. Jettison has no finished ships to take: its space sample's were boxes and cylinders, at `52c1102d^` in
  `source/samples/space/src/Dressing.cpp`. Their four silhouettes are the starting point: a shuttle, a cab and pods, a
  container spine, and a long round hull.
- **Each has** a canopy or a bridge with glass, its main nozzles, fourteen or so jet ports, and panel detail at a scale
  that shows its size. The nozzles' inner cones are L103's parts, not the hull's model.
- **The starter comes first** and has the most care, since every player flies it: its pilot's eye is in a real canopy,
  with room left for [the cabin's instruments](../../01-to-do/graphical-client/p9-ft-l106-instruments-in-the-cabin.md).
- Each gets a look file (L103) and, where the default's framing does not suit it, a camera file.
- Their cost is measured with 16 ships near, on the GPU and on lavapipe.

**Not in it:** company colours and names on hulls, damage seen on a hull, an interior, and the military hulls.
