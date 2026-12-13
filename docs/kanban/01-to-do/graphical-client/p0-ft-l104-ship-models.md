---
title: 'Ship models'
description: 'A model for each size of ship that flies'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: null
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
  with room left for [the cabin's instruments](p9-ft-l106-instruments-in-the-cabin.md).
- Each gets a look file (L103) and, where the default's framing does not suit it, a camera file.
- Their cost is measured with 16 ships near, on the GPU and on lavapipe.

**Not in it:** company colours and names on hulls, damage seen on a hull, an interior, and the military hulls.
