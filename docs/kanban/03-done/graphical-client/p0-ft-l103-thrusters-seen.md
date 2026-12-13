---
title: 'Thrusters seen'
description: 'Plumes, jets and nozzles that glow warm'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
    due: null
    dependencies: null
    references:
        - p9-ft-l69-a-nozzles-glow
        - p9-ft-l71-thruster-ports-from-a-hull
        - p0-ft-l81-piloting-a-ship-by-hand
        - p0-ft-l95-helm-views-and-typed-settings
---

A ship shows what its thrusters fire: a plume at each main engine, a puff at each manoeuvring jet, and nozzles that
glow as they warm and fade as they cool.

<!--more-->

Asked for by the user on 2026-12-13, after flying the helm. Jettison's space sample had all of it (its [thrusters
seen](../../../../../jettison/docs/kanban/03-done/foundation/p2-ft-ph13e-thrusters-seen.md)), and it went with the
sample on 2026-11-22, left for this client to take up. The client has never drawn it.

**Done when**, at the helm in a local world and on a server:

1. **The main engines** show a plume as dense as they fire ahead.
2. **The manoeuvring jets** that push or turn the ship the way it is going fire a puff each, and no others: braking,
   a strafe, a lift, a pitch, a yaw and a roll each light their own.
3. **The nozzles** glow dimly at rest, warm as they fire and cool more slowly, so engines just shut down still
   show warm.
4. **What fired is shown, not what was asked:** a ship holding its speed shows no plume and its nozzles cool, whatever
   its throttle.
5. **Other ships in sight** show theirs too, so a ship the docks or an autopilot fly is seen to manoeuvre.

This card takes in [L69](p9-ft-l69-a-nozzles-glow.md) and [L71](p9-ft-l71-thruster-ports-from-a-hull.md), which close
with it.

**Built 2026-12-13, the criterion met** ([D-185](../../../decision-ledger.md#d-185), [client: the helm](../../../client.md#the-model)):

- **Look files**: `mods/manifest/looks/default.yaml`, the hauler with two engines and fourteen jets, and a hull's own in
  its place. Read and refused as the camera files are, by the one reader (`HullFile.h`).
- **Ports**: one part each, a nozzle's inside (`models/ships/nozzle`, made by `scripts/make-demo-models.py`) and its
  emitter, so each warms alone and the hull's model never glows. The glow goes as the square of the warmth, so it cools
  through red.
- **No drag and no stretch on the exhaust**, against the original: both work on a particle's speed in the station's frame,
  which is mostly the ship's, and at 130 m/s they swept the braking puffs back over the hull until none was seen.
- **Other ships** are drawn by their look too, so as haulers and no longer as boxes, inside which the default's ports
  would have been hidden.
- **A server's ships**: `ShipMotion` carries the thrust and the turn in 127ths, as a `Fly` does. A Flight goes from
  543 to 591 bytes with no ship near and from 3,535 to 4,063 with sixteen: 33 a ship, 6 of them the values.
- **A ship clamped to a berth fires nothing seen** (`Travel::Fired`). Jettison's `Flight.h` says a clamped ship has no
  `Thrust`, but the flight model works one out from what its pilot asks, so the rule is the game's.
- **The engines' warmth**, 0 to 1, is `HelmReadout::engineWarmth`, for L105.

Points 1 to 4 of the criterion are met by `client_model` (which ports fire, warming and cooling, look files, a server's ship
climbing, turning, coasting and docked), `client_screens` (a ship's ports in a scene) and by eye, in offscreen captures
on lavapipe of the ship at rest, ahead, braking, strafing, lifting, yawing and cooling from the follow, side and cockpit
views: only the braking puffs are seen from the cockpit, low on either side of the nose. Pitch and roll were checked by
their ports only, not captured. No pinned hash was changed.

Point 5 was met last. A capture with sixteen made-up ships ahead, placed as a server's are, showed none of them, and found a
fault older than this card (L84's): the station orbits some 600 m a step, and a streamed ship was drawn at its place in
the system's frame, so hundreds of metres off the station as shown. It is now placed in the station's axes
(`Prediction::Near`); `client_model` and `client_screens` see it on its berth, and a second capture shows all sixteen
from the follow view, their engines and jets firing. Two ships of a real server have not been captured.

**The cost with sixteen ships near** was measured on lavapipe only, a Debug build at 1280 x 720 beside another lane's client:
88 ms a frame with none, 643 ms with sixteen haulers at rest, 621 ms with all sixteen firing. Firing costs nothing that
shows beside the ships themselves, whose cost on a GPU is [L104](p0-ft-l104-ship-models.md)'s: under a millisecond for twenty. The
plumes of sixteen have not been timed on a GPU.

[L69](p9-ft-l69-a-nozzles-glow.md) and [L71](p9-ft-l71-thruster-ports-from-a-hull.md) closed with this card.

## What there is to build on

- **The original**, in Jettison's history at `52c1102d^`: `ThrusterPort`, `ShipThrusters`, `PortFiring` and
  `ShowThrust` in `source/samples/space/src/Dressing.h` and `.cpp`, with `DressingTests.cpp`. Its values: a glow of
  3% at rest, warming over 1 second and cooling over 2.5; nothing shown under 2% of thrust; 220 plume and 120 jet
  particles a second at full.
- **The thrust:** `Physics::Thrust`, written each step by the flight model and shown in snapshots, the share of each
  axis's thrust fired. It is not saved or hashed, so no pinned hash should move.
- **The engine's particles**, and **a draw's own glow** (`emissiveScale`, Jettison's J27). The original showed its glow
  in eight steps to save making a model for each; J27 lets it be smooth.

## Plan

- Port the original's functions into the client beside `HelmView`, not into the engine: what a ship's ports are is the
  game's. Nothing in the simulation changes.
- Place the ports by data for each hull, in a look file beside its cameras' ([D-180](../../../decision-ledger.md#d-180)),
  in shares of its length: the model it is drawn as, and each port's place, the way its exhaust goes, its radius and
  whether it is an engine or a jet. A default serves a hull that has none. The first is fitted to `hauler-a`;
  [L104](p0-ft-l104-ship-models.md) brings the rest with its models.
- **The glow is apart from the model** (the user's, 2026-12-13): each nozzle's inner cone is a part of its own, with its own
  `emissiveScale`, so one engine or jet warms alone and the hull's model never glows. `hauler-a` has its nozzles in a
  material of their own, but the model is one draw, which would warm them all together.
- Other ships are plain boxes until L104, and take the default ports. A local world has their thrust; a server's
  `ShipMotion` does not carry it, so it gains it in a few bytes a ship, the Flight's size measured before and after.
- Particles are left in the frame of the station flown by, so a plume trails behind and does not turn with the ship.
- The plume is checked from the cockpit and each fixed view, where it must not fill the screen, and its cost is measured
  on the GPU and lavapipe with 16 ships near.
- Tests: the original's cases for which ports fire and how a glow warms and cools, the ports' data read and refused, and
  a server's ships firing as a local world's do. By eye: captures of each axis fired, and of nozzles cooling.

**Not in it:** a plume during a cruise, which no one at the helm sees, a light cast on the hull by the plume, and
sound. The other ships' models are L104's.
