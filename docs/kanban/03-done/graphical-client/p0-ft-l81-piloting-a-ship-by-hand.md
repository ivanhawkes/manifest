---
title: 'Piloting a ship by hand'
description: 'Fly, dock and undock a ship from the client'
date: '2026-12-10'
author: Ivan Hawkes
params:
    completionDate: '2026-12-11'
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

**Done 2026-12-11**: a player flies their own ship off a berth, about a system and back onto a berth
by keyboard, gamepad or HOTAS, locally and on a server, and suites fly the same with no window. The
exit criterion is met by `client_model`'s test pilot, locally (off a pad at Phestos, out past the
station's reach and back, landed by hand and clamped) and over an in-process server at 150 ms each way
with one message in twenty lost (off a berth, out and back, onto a berth, settled within 4e-8 m of the
server's ship); real hardware is a manual check, since GLFW's null platform has no joysticks.

Built in eight stages:

- **Jettison:** prediction by rewind and replay (`Sim::Predictor`, `SimWorld::StartAt`, a drawn
  correction that fades; rollback moved from Deferred to In in its scope); the helm taken and left
  without behaviour trees (`Ai::Helm::Attach`); simulated latency, jitter and loss for a client
  (`Net::ClientConfig`, `Net::DelayLine`); the shell showing a world the game steps itself
  (`Shell::Show` with `App::ShownSteps`); `Dock::FlyApproach` handing an approach to a pilot and
  back; the clamp's limits public; a landing no longer pushed into its deck by another ship's
  separation; a `--run` line timed by the run.
- **Manifest:** the helm handed between a player and the standing policy, with `Helm`, `Fly` and
  `Undock` and a five-second lease ([D-155](../../../decision-ledger.md#d-155)); the helm in the client
  (`PilotInput`, the HUD with the clamp's limits, `HelmView` and the chase and cockpit cameras, the
  smoke run's piloting stages); a hard contact billed as repair arrears
  ([D-156](../../../decision-ledger.md#d-156)); flying on a server: `Fly` an ordinary request, one
  steering session per actor ([D-082](../../../decision-ledger.md#d-082) amended), a `Flight` about
  twenty times a second, the client's predicted world of its station and ship shown by the shell, ships
  near it drawn from the stream ([client: flying on a server](../../../client.md#flying-on-a-server)).

Left for [L84](../../01-to-do/graphical-client/p2-ft-l84-the-berth-in-a-flights-prediction.md): the
docks' lift and clamp predicted on the client rather than pulled back to the server's ship.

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
