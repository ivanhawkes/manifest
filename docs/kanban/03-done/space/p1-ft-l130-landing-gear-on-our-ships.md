---
title: 'Landing gear on our ships'
description: 'Legs that fold, worked by pilot or docks'
date: '2026-12-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-25'
    due: null
    dependencies: null
    references: null
---

A ship that lands on legs folds them in flight and puts them out to land, worked by its pilot or by the docks.

<!--more-->

The starter, the long-haul trader and the medium freighter are drawn with their legs out, moulded into the hull, wherever
they fly. The engine has had a vehicle's moving parts since Jettison's
[J20](../../../../../jettison/docs/kanban/03-done/audio-and-animation/p4-ft-j20-a-vehicles-own-rigs.md).

Settled by the user, 2026-12-25:

- **The pilot works the gear** of a ship flown by hand, with a key, a button of the pad and a control in the cabin. The
  docks work it on any ship they fly, auto-docking included.
- **The clamps will not take a ship whose gear is not out.** It lies on its belly, undocked, with a warning on the docking
  page, until its pilot lifts off a little and puts the gear out. There is no bill but a hard contact's.

## What to build

1. **The models.** Each ship's legs are pieces of their own on bones, with a `gear` clip from stowed to out. With the gear out each ship looks as it does now. The script
   that makes the model writes the gear's definition too: its seconds, its feet and the hull without them.
2. **The gear in the world.** `AttachSpace` attaches Jettison's `Physics::VehicleParts`, and a ship made with
   `Embody` has its hull's parts; one parked has its gear out. A ship's body is its hull without legs, with the feet added
   while they are out, so a ship on its belly lies on its belly. A hull with no gear defined, the pulse carrier among them,
   docks as before.
3. **Who works it.** A `Manifest.Travel.Gear` command from the company at the helm. The docks' ships put the gear out on
   the way down to the berth and fold it once clear of it; the clamp's rule (Jettison's J133) is that the gear is out.
4. **Over a connection.** The gear is in a `Flight`, for the ship flown and those near it, and the client predicts its own.
5. **In the cabin.** The control, its key and pad button, the gear's state on the docking page and the gear-up warning, in
   four languages; the sound of it as the pilot hears it through the hull.

**Done when** each of the three ships is seen to fold its gear and put it out, in the world and over a connection; a ship
brought down gear up is not clamped, and is once its pilot lifts off and puts the gear out; every ship the docks fly lands
and leaves as before; the gear is the same after a save part way through its travel; and the control works by pointer, key
and pad.

## Built

Recorded as [D-221](../../../decision-ledger.md#d-221); how it works is in [travel](../../../travel.md#landing-gear) and
[the client](../../../client.md#the-landing-gear).

- **No wells and no doors.** Each pad or skid travels straight up to the belly and its strut shortens into the hull, so
  nothing passes through the starter's cabin or the freighter's containers. Folding legs would need room those hulls do
  not have.
- **2.5, 4 and 6 seconds** for the starter, the trader and the freighter: best guesses, in `make-ship-models.py`.
- **N, and the gamepad's PS button.** Every other button of a gamepad was taken, so the lamps gave theirs up and are
  turned by T, a HOTAS or their switch. L is the shell's, for the saves.
- **The lever follows the gear,** not the press, so it shows a refusal and the docks' own work.
- **The docks' ships touch down on feet now,** where a box met the deck, which ends a landing or a cruise a step sooner or
  later. Five pinned hashes moved for that and for the parts a save now holds. The policy suite's lot in transit met
  raiders at its new step, so it is run with none.
- **In Jettison** ([J133](../../../../../jettison/docs/kanban/03-done/simulation/p1-ft-j133-a-clamp-a-game-may-refuse.md)): the clamp's
  rule, the order of `parts` against `spatial` and `steering`, and `App::PoseParts` for a streamed vehicle.

**Met:** the gear is worked by key, pad and a click on its lever, and is shown on the ship's model (`client_screens`); a
ship brought down gear up is not clamped, and is once the gear is out, and the gear goes on from a save part way
(`travel`); over a connection the prediction keeps to the server's gear and a ship near by is seen to draw its own up
(`client_model`). The starter was seen in the game, on lavapipe, with its gear out and up; the trader and the freighter
only as models in Blender. No gamepad was held, and no one has listened to the sound.

**Feature docs:** [travel](../../../travel.md#flying-by-hand) and [the client](../../../client.md).
