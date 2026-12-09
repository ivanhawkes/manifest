---
title: 'Piloting a ship by hand'
description: 'Fly, dock and undock a ship from the client'
date: '2026-12-10'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references: null
---

Fly, dock and undock a ship from the client.

<!--more-->

The player takes the helm of their own ship in `manifest_client` and flies it: out of a station's
reach, about a system, and in to a berth to dock, then out again. **Done when** a player flies a
ship off a berth, about the system and back onto a berth with a keyboard, a gamepad or a HOTAS,
locally and on a server, and a suite flies the same with no window.

## What remains

The engine has the parts; Manifest composes none of them for a player yet.

- **The engine's:** vehicle handling and the one at its helm (`Physics.Handling`, `FlightControls`,
  `Sim::Helm`), input that flies alike from a keyboard, a gamepad and a HOTAS (the input and physics
  suites), and a berth's approach, clamp and release ([docks](../../../../../jettison/docs/docks.md)).
  The retired space sample flew them so, with a flight stage in its smoke run, before the space
  extraction (Jettison's [space extraction](../../../../../jettison/docs/history/space-extraction.md)).
- **Manifest's:** a helm in the client, its input context and a flight view; handing a ship between
  the player's hands and its standing policy, navigation and journeys; how the fast-forward of a
  journey stands with a ship flown in real time.

## Must complete first

Settle with the user before the plan:

- **On a server:** the server steps one world for every player, so a flown ship's controls are
  requests the server runs each step. A real-time variant where two sessions steer wants one
  session per actor ([D-082](../../../decision-ledger.md#d-082)); the latency a player can fly with,
  and whether a server lets a hand-flown ship alone hold back its fast-forward.
- **Collision and docking by hand:** what a hand-flown ship may strike, and whether a berth clamps a
  ship flown in by hand or only one steered onto its approach.

## Why

The user's, 2026-12-10: the space sample let them fly a ship, dock and undock in render_test, and
that went with the sample; Manifest is where it now belongs.
