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

## Decided (the user's, 2026-12-10)

- **Latency:** flying holds up to 320 ms between a player and the server, the most a good connection
  across the world gives (a player in Australia on a server in Europe). The server steps one world for
  every player, so a flown ship's controls are requests the server runs each step, and the client
  predicts its own ship between them; one session per actor as a real-time variant wants
  ([D-082](../../../decision-ledger.md#d-082)).
- **No ship holds the world back:** a hand-flown ship never slows the world's fast-forward for the
  other players. Where its controls arrive late, or the world runs ahead of it, the server's ship is
  the truth and the player's is pulled back to it (rubber-banded).
- **Docking:** a berth clamps only a ship on its approach. A player may fly in as fast as they dare
  ("hot-dog" a landing); a ship that meets its berth or the station too fast is damaged, and its
  repair is a large bill.

## Why

The user's, 2026-12-10: the space sample let them fly a ship, dock and undock in render_test, and
that went with the sample; Manifest is where it now belongs.
