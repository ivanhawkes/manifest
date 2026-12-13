---
title: 'A working station'
description: 'Clamps that move, buggies, solid light poles'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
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
([L107](p0-ft-l107-landing-pads-drawn.md)). It adds things of a known size, and things that move, to judge distance by.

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

**Built 2026-12-13** ([D-187](../../../decision-ledger.md#d-187), [client: the helm](../../../client.md#the-model)), in one commit:

- **Clamps.** Four to a pad, open beside where its largest hull would lie, closing on the ship the docks hold and opening as they
  let it go; held already on a ship docked when it is first seen, in a local world and on a server. They are posed in code,
  after the engine's clip, which is test content. They bite where the ship's look file says (`grip`): the docks' own grips
  (`Docks::FindClampGrips`) are on the hull's box, and three of the four models are narrower there than their boxes.
- **Poles.** `Content::WithPoles` adds their boxes to each layout as `Travel::AttachSpace` gives it to the docks, which a server
  and the world its client predicts both go through. The wider head under a pole's lamp is drawn and not solid.
- **Buggies.** Four to a pier, on a road round its pads. They stand beside a pad and never drive on one, so none has to get out of
  a ship's way; on a pad much larger than its ship they stand well short of it. Cargo is aboard at once, so for four minutes
  after it they bring crates or take them, whether or not a helm was held as it moved. The first laden one comes within
  about a minute and a quarter, since it loads at the bay. Other companies' cargo is not shown.

**The poles change how ships fly, a little, and moved three pinned hashes** in `source/test/FixtureTests.cpp`. With the one line that
adds the poles taken out, all three have their old values; replay, load and ledger agree with it in.

| Fixture | What differs in its save |
| --- | --- |
| `fixture_governance` | 37 bytes of 191,402: times one step apart, and what follows from them |
| `fixture_alone` | 281 bytes of 968,919: times 47 or 48 steps apart, 0.8 s, and what follows from them |
| `fixture_development` | its size, 203,262 to 204,905 bytes: a delay changed the order its traders act in, so it went on to another world |

The docks flew the largest hull of its class to every berth that takes ships at both stations, 40, and the starter to 38, all but
the two shuttle berths, with the poles and without: 76 landings and all 78 departures took the same steps, and two landings,
the largest destroyer's at Highport's berths 4 and 8, took 3 and 1 more. The likely reason is that the docks brake for what a
ship's shape, swept along its way, would meet (`Ai::Steering::ShapeLimited`), which was read and not traced.

**By test:** the clamps at each stage, in a world and from a server; the buggies' ways clear of every pad, pole and drop at both
stations, their calls and their crates; each berth landed on and left with no contact over its deck; a pole flown into at 6 m/s
on its own and in a client's prediction, stopped, and the first billed 16,000 credits. **Seen**, on lavapipe: a starter held and let
go, a pole hit by hand at 5.9 m/s and billed 15,257 credits, buggies calling, and one bringing crates.

**Not measured:** the cost of the new parts in a frame, which the GPU's timing of the stations will show, and the physics step's with
its poles.

**Not in it:** people on foot, poles that bend or break, and buggies that decide how fast cargo is loaded.

**Timed 2026-12-13** at `bdc5dcc0`, the Release client off-screen at 1920 x 1080 over Phestos's highport, 3,600 frames, three
runs each that agree within 0.02 ms:

| The GPU's time a frame | RTX 5060 Ti | RTX 5070 Ti |
| --- | --- | --- |
| Docked, the length of the pier in view | 2.2 ms | 1.2 ms |
| 53 m up, drifting along the pier | 1.8 ms | 1.0 ms |

The sun's shadows and the opaque pass are about a third each. A whole frame, the CPU's part with it, is 2.6 to 2.8 ms. The
drydock, and a station with many ships docked, are not timed.
