---
title: 'A working station'
description: 'Clamps that move, buggies, solid light poles'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references:
        - p0-ft-l107-landing-pads-drawn
        - p9-ft-l68-the-station-dressing
        - p0-ft-l102-hull-damage-shown-to-the-pilot
---

A station is seen at work: clamps close on a ship as it lands, buggies run about the decks, and the pads' light poles are
there to be hit.

<!--more-->

Asked for by the user on 2026-12-13, beside the pads and the deck's surface
([L107](../../03-done/graphical-client/p0-ft-l107-landing-pads-drawn.md)). It adds things of a known size, and things that move, to judge distance by.

**Done when**, in a local world and on a server:

1. **Clamps:** each pad's four stand open, close on the hull where it is gripped as the docks clamp it, and open as it is
   let go. A ship docked before the pilot came is seen held already.
2. **Buggies** drive the station's roads between its bays and the pads, keep off a pad a ship is coming to or leaving,
   and serve a docked ship, carrying crates while its cargo is loaded or unloaded.
3. **Light poles are solid:** a ship that hits one stops or bounces, and is billed as for any hard contact
   ([D-156](../../../decision-ledger.md#d-156)). A landing within the clamp's limits never touches one, and the docks and the
   autopilot never hit one.

## What there is to build on

- **The space sample's code**, in Jettison's history at `52c1102d^`, `source/samples/space/src/Dressing.cpp`: `Clamps`,
  `FitClamps`, `PlayClamps`, `Floodlights`, `MakeBuggyProxy`, `ShowBuggyLoads`, `Door` and the roads' lines.
- **Clamps:** the engine still has their clip (`source/test/content/animations/pad-clamp.clip.yaml`) and works out where
  each grips a hull (`Docks::FindClampGrips`).
- **Buggies:** nothing is left in the engine. They were the simulation's, with roads and bays in a station's layout, and
  were retired on 2026-11-22.
- **Poles** were only ever drawn, and flown through. A station collides as its decks and piers
  (`Dock::DeckShape`), which have no poles.

## Plan

- **Must complete first:** L107, whose pads and floodlights these join.
- **In three commits,** the clamps first, then the poles, then the buggies.
- **Buggies are for show:** presentation's alone, worked out from the world's clock and what is docked, so nothing is
  saved, hashed or sent, and two players see much the same. They are not collided with, and one under a landing ship gets
  out of the way. Cargo moves as it does today, and the buggies follow it.
- **Poles need nothing new of the engine:** a thin box among a layout's decks is already collided with, counted in a pad's
  headroom and flown round by the docks. Jettison's dock suite proves it (2026-12-13): a pad's largest hull lands and
  leaves between poles 3 m out from its edges, from four sides, and a skiff flown into one at 6 m/s is stopped. Manifest
  adds the boxes to each layout as its content is loaded, from the one function that says where to draw them, so what is
  seen is what is hit; every layout's pads are then flown to and from in its own tests.
- **The server and the client's prediction** build the same shape. A pinned hash may move with the poles: show that it is
  the shape alone before moving one.
- Their cost is measured at the largest station, on the GPU and lavapipe, and the physics step's with its poles.
- Tests: clamps open and closed for each stage, buggies never on a pad in use, every berth of every layout landed on and
  left by the docks with its largest hull and no contact, and a pole hit at 6 m/s billed.

**Not in it:** people on foot, poles that bend or break, and buggies that decide how fast cargo is loaded.
