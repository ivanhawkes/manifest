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

The engine has the parts; Manifest composes some of them for a player.

- **The engine's:** vehicle handling and the one at its helm (`Physics.Handling`, `FlightControls`,
  `Sim::Helm`), input that flies alike from a keyboard, a gamepad and a HOTAS (the input and physics
  suites), and a berth's approach, clamp and release ([docks](../../../../../jettison/docs/docks.md)).
  The retired space sample flew them so, with a flight stage in its smoke run, before the space
  extraction (Jettison's [space extraction](../../../../../jettison/docs/history/space-extraction.md)).
- **Done, S3 (2026-12-10):** handing a ship between the player's hands and its standing policy,
  navigation and journeys, and flying with no window locally: the travel module's `Helm`, `Fly` and
  `Undock`, the helm's lease, and the client's local fast-forward passing nothing at the helm
  ([D-155](../../../decision-ledger.md#d-155), [travel: flying by hand](../../../travel.md#flying-by-hand)).
  The `client_model` suite's test pilot takes the helm at Phestos, undocks, flies out past the
  station's reach and back, asks for a pad with `Travel` and lands on it by hand.
- **Done, S4 (2026-12-10):** the helm in the graphical client, locally: `PilotInput` (the input context
  `helm`, six axes with keyboard, gamepad and HOTAS defaults), `ClientModel::Pilot` (controls sent when
  they change and once a second), the HUD (`helm.rml`) with the clamp's limits met or not, the flight view
  (`HelmView`: proxies, station boxes and the engine's chase and cockpit cameras) and the render test's
  piloting stages ([client: the helm](../../../client.md#the-model)). Real hardware is a manual check.
- **Done, S5 (2026-12-10):** damage for a landing too fast: a contact that began, was no sensor's and
  closed at 2 m/s or more bills each hull in it, its own owner's, as `World::Damage`, which becomes the
  ship's arrears at the venue it docks at ([D-156](../../../decision-ledger.md#d-156), [travel: hard
  contacts](../../../travel.md#hard-contacts)). The `travel` suite drops a ship onto its pad at 1.5 and
  6 m/s and onto another company's hull, and the `client_model` test pilot dives onto the pad at 6 m/s.
- **Done, S7 (2026-12-11), the model:** flying on a server. `Fly` is an ordinary request; one session
  of an actor steers ([D-082](../../../decision-ledger.md#d-082) amended); the server sends a
  `Flight` about twenty times a second while its actor holds a helm, the protocol changed in place at 5
  ([server: flights](../../../server.md#a-sessions-life)); `Travel::AttachSpace` is the physical part
  of `Register`, which the client's predicted world of one station and its ship is made of; the model
  predicts its ship ahead of the server by the lead it measures, capped at 320 ms, at the server's rate,
  and corrects it beyond 5 cm, 2 cm/s or 0.5 degrees ([client: flying on a
  server](../../../client.md#flying-on-a-server)). The `remote` suite: a second session refused `Fly`,
  `Undock` and leaving the helm, and a silent or late pilot never holding the server's steps; the
  `client_model` suite's test pilot flies off a berth, out and back and onto a berth over an in-process
  server 150 ms each way with one message in twenty lost, settled on the server's ship.
- **Done, S7 (2026-12-11), the window:** the graphical client shows the predicted world while the
  player holds the helm over a connection (Jettison `47ad4ee0`'s `Shell::Show` with `App::ShownSteps`):
  the shell's stepper steps it at `Prediction::Seconds` and through `Prediction::Step`, which replace
  `Prediction::Advance`'s own loop; a correction or a join resyncs it; the session's world comes back
  when the helm is left or the Flights stop. *Take the helm* shows over a connection, and the HUD and
  `HelmView` read the predicted world ([client: flying on a server](../../../client.md#flying-on-a-server)).
  The `client_model` suite steps its flights as the shell does, and a prediction only refreshed is
  shown never to run ahead of the server; `client-serve.sh`'s second run takes the helm, reads the HUD
  over the predicted flight and undocks.
- **Left, the berth in the predicted world** (the docks' lift and clamp predicted rather than pulled back
  to, about a metre at worst): not small. A Flight would carry the ship's `Dock::Docking` (its berth by
  number, `fly`, `feature`) and the berth's state (`Dock::Berth`'s `state`, `lapses`, `nearest`);
  `Prediction::Write` would put them on the predicted ship and berth, and take them off for a Flight with
  none; a stage that differs would be a correction; and the clamp's hold on the ship would have to come
  back with `Predictor::Correct` as the rest does. The protocol changes in place.
- **Still to do:** S8 closes the card.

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
