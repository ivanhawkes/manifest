# Review: space

Reviewed at `875b53b`, 2026-12-11, by Sol at high effort.

Orbital placement, arrival spacing and replay have good coverage. Protect the pilot's controls when
another ship arrives nearby, then make the handover from physics to cruise use one clock boundary.

## Findings

### 1. [bug] [high] A cruise arrival can override the controls of a ship being flown by hand

- **Where:** `source/game/space/src/Cruise.cpp:1151` and `:1283`, `CruiseTravel::Waiting` and `Place`.
  `source/game/travel/src/Travel.cpp:1069`, `Helmed`. `docs/decision-ledger.md:212`, D-155.
- **Now:** A player can take the helm while arriving and land by hand. If the ship is still near where
  its cruise ended, it has `CameOut`, a dynamic body and no steering destination. A second cruise into
  its place puts it on the move-off list and gives it a `Destination`. Fleet ships retain `Ai::Steered`,
  so steering writes over the pilot's accepted controls each step. The helm lease still says the pilot
  is in charge. This breaks D-155's handover for a manual landing.
- **Better:** Exclude ships with `Sim::Helm` from move-off candidates and keep them in arrival clearance
  checks as obstacles. Declare the helm read in the cruise system. Exercise two arrivals at one station
  with the first ship handed to its pilot, and check that the second arrives clear while the pilot's
  commands still move the first ship.
- **Checked:** Traced `Embody` and `Flown` at `source/game/travel/src/Travel.cpp:1524` and `:1111`, and
  `SetFlightControls` and `Steering::Step` at the SDK pin in
  `../jettison/source/engine/physics/src/PhysicsWorld.cpp:1184` and
  `../jettison/source/engine/ai/src/Steering.cpp:539` and `:770`. The passing move-off case
  (`source/game/space/tests/CruiseTests.cpp:1174`) exercises an unpiloted ship. The piloted case was
  traced in source and needs a regression run.
- **Effort:** small, in the cruise system and a handover test.

**Fixed 2026-12-11** (`CruiseTravel::Waiting` passes over a ship at a pilot's helm, which arrivals still come out clear of as an occupant, and the cruise system declares the helm read; `CruiseTests` flies two arrivals at Pell with the first piloted, steering attached).

### 2. [bug] [medium] A hosted cruise advances two steps of motion on its first update

- **Where:** `source/game/space/src/Cruise.cpp:1033`, `:1074` and `:1258`, `Start` and `Place`.
  `source/game/travel/src/Travel.cpp:878` and `:1638`, `Advance` and its system order.
  `docs/decision-ledger.md:198`, D-127.
- **Now:** Travel launches after physics and cruise placement have run. The ship's position and velocity
  belong to the end of the step. `Start` uses the step's beginning for its course, carrier and end
  velocities. On the next tick `Underway` advances two steps from that position in one. At the departure
  speed of the Phestos to Briseis fixture, the extra step is about 600 m. The first visible displacement
  breaks the continuous handover in D-127, even though the rest of the cruise tracks the saved course.
- **Better:** Use the boundary that supplied the ship's pose for both planning and `departureStep`.
  Keep commands applied before physics on the current boundary, and give hosted launches the next one.
  Use that same time for fuel settlement at launch. Compare displacement with departure velocity across
  the first cruise tick, then compare stepped and fast-forwarded saves from that boundary.
- **Checked:** GDB on the hosted profile case (`source/game/travel/tests/TravelTests.cpp:1075`) saw
  `departureStep` 4124 and the first placement at 4126, with departure velocity about 36 km/s relative
  to the star. The test samples velocity after passing the first 600 ticks (`:1123`). The module's
  after-physics test (`source/game/space/tests/CruiseTests.cpp:623`) checks reach and acceptance. Both
  cases passed. The traces are in `build/reviews/modules/space/`.
- **Effort:** medium, across cruise start, travel's settlement and the departure and replay cases.

**Fixed 2026-12-11** (`CruiseTravel::Prepare` counts the course, its checks and `departureStep` from the step the ship's pose belongs to, the next for a cruise started after physics, so a hosted cruise's first update moves it one step; `CruiseTests` checks the first step against the departure velocity and a fast-forwarded world against a stepped one from that boundary, and five pinned state hashes in `fixture`, `fixture_alone`, `fixture_governance` and `fixture_development` moved, as hosted cruises now set out a step later).

### 3. [dry] [medium] A crossing cruise solves the same course twice at launch

- **Where:** `source/game/travel/src/Travel.cpp:104`, `:663` and `:878`, `Settle`, `Resettled` and
  `Advance`. `source/game/space/src/Cruise.cpp:1057`, `CruiseTravel::Start` calls `SettleCruise` again.
- **Now:** At the end of clearing, `Resettled` plots and samples the crossing course to adjust the fuel
  burned. `Start` immediately takes the same pose, velocity, drive, target and clock and repeats the
  orbit sampling, pathfinding and keepout checks. The first result is discarded after pricing. Fuel and
  job totals have already been adjusted when `Start` runs its remaining admission checks.
- **Better:** Let `space` prepare a checked departure and return the course and drive metres together.
  Let `travel` check the fuel change against that result, then start from the prepared course and apply
  the fuel change. Use the same preparation for the direct cruise command. Keep the earlier estimate
  at journey admission, when the ship can still be docked and the actual departure pose is unknown.
- **Checked:** Compared the two settle calls and the intervening writes at `Travel.cpp:684` to `:700`.
  `rg -n 'SettleCruise\(' source ../jettison/source` found the two production call sites and their tests.
  The separate fuel model change on L56 can use the prepared course too. Runtime cost remains to be measured.
- **Effort:** medium, across cruise admission, travel's fuel accounting and the crossing cases.

**Fixed 2026-12-11** (`CruiseTravel::Start` is `Prepare`, which checks and settles a cruise without writing, and `Launch`; travel's clearing prepares once through `Fleet::Cruises`, settles the fuel against that course and launches it, so no fuel is moved before a refusal; admission keeps its estimate).

### 4. [speed] [medium] Empty gate queues rebuild lane exits on every live step

- **Where:** `source/game/space/src/Gates.cpp:190`, `:304` and `:356`, `TollThrough`, `Serve` and `Step`.
  `source/game/space/src/Galaxy.cpp:136`, `Exits` and `ExitThrough`.
- **Now:** Every running step looks up a toll for each gate before the slot helper checks whether it
  is free and has a waiting ship. Each lookup scans the galaxy and allocates a vector of exits for
  that gate's system. In `stargates`, 40 gates and 20 lanes give 800 lane visits on a live tick with
  empty queues, before counting vector allocations. That work scales with the whole map while a ship
  is flying near any one station.
- **Better:** Check that a gate is free and its queue has a waiter before pricing the lane. In
  `ExitThrough`, scan the lane ends for the requested jump point and return it directly using `ExitOf`.
  Keep `Exits` for callers that need the whole list. Compare a live step's gate cost before and after.
- **Checked:** Read `Transit::Serve` in
  `../jettison/source/engine/transit/include/jettison/transit/Slot.h:142` and counted the lanes in
  `data/scenario-additions/stargates.yaml:192`. The count describes the code's work per tick, with wall
  time unmeasured. The gate suite exercises empty queues, lapse and promotion of the next ship.
- **Effort:** small, in the slot caller and the galaxy's single-exit lookup.

**Fixed 2026-12-11** (`Gates::Serve` returns before pricing a gate that is held or has no ship waiting, and `ExitThrough` scans the lane ends for the jump point and builds no exit list; wall time unmeasured, as the lanes were busy).

### 5. [docs] [medium] The guides omit hosted moongates and the gate step

- **Where:** `docs/space.md:23`, `:114` and `:190`, the lane contract and gate order.
  `docs/architecture.md:167` and `:192`, the hosted step and its systems.
  `source/game/space/include/manifest/space/Galaxy.h:102`, the `Resolve` contract.
- **Now:** The space guide tells content authors that lane ends must belong to different systems. The
  canonical step table omits gates, and its text says the host never attaches them. A reader following
  either guide would miss live moongates and the gate system that runs between cruise and travel.
- **Better:** Describe the within-system lane and its per-AU duration and fare under D-132. Distinguish
  the route's nominal passage from the live transit duration and the journey's prepaid fare. Add the
  gates to the step table after cruise and before travel, and align the space diagram with that order.
- **Checked:** `source/game/space/src/Galaxy.cpp:93` permits same-system lanes when configured, and
  `source/game/travel/src/Travel.cpp:1475` prices them during journey planning. `Gates::Attach` at
  `source/game/space/src/Gates.cpp:76` and travel's registration at `Travel.cpp:1576` and `:1638`
  establish the order. Hosted cases for the step order and the same-system passage are in
  `source/game/travel/tests/TravelTests.cpp:345` and `:482`.
- **Effort:** small, in the guides and the public galaxy contract.

**Fixed 2026-12-11** (the space guide's lane contract and `Galaxy.h`'s `Resolve` admit a moongates' lane within one system and separate its nominal passage, its journey's prepaid fare and its live transit; the step table and the space diagram put `gates` after `cruise` and before travel, and the glossary's gate and lane entries no longer say the host has no gates or every lane joins two systems).

## Looked at and sound

- The locked `clang-debug` build and `space` CTest suite passed, with 93 doctest cases in the suite.
- Single-body and whole-system orbit evaluation agree bit for bit in the fixture. Lane and cruise
  cases compare saves across stepped and fast-forwarded travel and cover restoring an in-flight ship.
- Arrival placement covers simultaneous arrivals and ships already there. The gate cases cover queues,
  clearance expiry and a ship losing the funds it had when cleared.
- The production route search uses Jettison's graph API. The toll rule has a planned consumer in the
  gate expedition work, and its current hook is exercised by the gate suite.
