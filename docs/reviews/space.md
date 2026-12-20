# Review: space

Reviewed at `40a81d22`, 2026-12-20, by Sol 6.2 at high effort.

Orbital placement, cruise handover and saved transits have good coverage. The priority is to make
hosted journeys use the same resolved star system as cruising, so a gate built during play can be
used for departure as well as arrival.

## Findings

### 6. [bug] [high] A journey leaving through a gate built during play can abort the host

**Fixed 2026-12-20.**

- **Where:** `source/game/travel/src/Travel.cpp:160`, `:732` and `:1300`, `SystemOf`, `Near` and
  `Advance`; `source/game/space/src/Gates.cpp:173`, `AddSite`;
  `source/game/space/src/Cruise.cpp:895` and `:1016`, `ClearOf` and `Prepare`.
- **Now:** A hosted journey can plan and pay for a route through a gate added to `GateSites`. Once
  it reaches `Clearing`, `FindGate` finds the ring and `Near` looks up its body in the authored
  system alone. The lookup fails and `JETTISON_VERIFY` aborts, regardless of distance to the ring.
  This can happen on a return through the added end of a rival pair, contrary to D-166. `ClearOf`
  also needs the added body to plan the flight out of the departure station.
- **Better:** Resolve the live system through `StarSystems::Find(frame, registry)` for journey
  admission and clearing, including reach, course estimates and exclusion spheres. Keep the same
  view through onward hops. Exercise a trip to Vinland and back through the rival pair, and a
  hosted journey that leaves through a hauled moongate. Check docking and the prepaid charges.
- **Checked:** Traced the assertion and the independent runtime lookup at
  `source/game/space/src/StarSystem.cpp:63`. The rival fixture reaches Vinland and checks the held
  return at `source/game/company/tests/ExpeditionTests.cpp:1259`, then ends. The hauled-moongate
  fixture applies `EnterLane` directly at `:2299`. The failing hosted departure was traced in
  source and still needs a regression run.
- **Effort:** medium, across the live system lookup, journey planning and the expedition fixtures.

### 7. [bug] [medium] An outage can start after clearance and the gate still sends the ship

**Fixed 2026-12-20.**

- **Where:** `source/game/company/src/Expeditions.cpp:526`, `Outaged`;
  `source/game/space/src/Gates.cpp:321` and `:386`, `Send` and `Step`;
  `source/game/travel/src/Travel.cpp:1186` and `:2320`, `Pass` and `AttachSpace`.
- **Now:** A sponsor takes a pair out of service while a cleared ship is steering into its ring.
  `Outaged` sets the deadline. Travel pauses its own logic but leaves the gate's claim and the
  ship's steering destination in place. The gate sees the next contact and sends the ship, with
  no hosted rule to stop the crossing. D-165 requires the ship to wait through the outage with
  the fare, supplies and protected return it already paid for.
- **Better:** Give the gate system a service check by gate, backed by the pair's saved deadline.
  Pause clearance and send while the pair is closed, and have travel hold the ship and resume
  its approach when service returns. Keep the existing admission and its payments through the wait.
- **Checked:** The gates run before travel (`docs/architecture.md:171`). The outage fixture at
  `source/game/company/tests/ExpeditionTests.cpp:1002` closes the pair before the ship reaches the
  gate. Extend it to close after `Transit::held` and the ring destination are set. Check that the
  ship stays in its system until reopening, crosses once, and pays once, including after a reload.
  The late closure was traced in source.
- **Effort:** medium, in gate service, the hosted approach and the outage fixture.

### 8. [bug] [medium] A ship that cruises to a gate orbiting a station cannot get clearance there

**Fixed 2026-12-20.**

- **Where:** `source/game/space/src/Cruise.cpp:80`, `ArrivalFrame`;
  `source/game/space/src/Lanes.cpp:174`, `Arrive`;
  `source/game/space/src/Gates.cpp:44` and `:152`, `AtGate` and `MakeGate`.
- **Now:** A cruise or lane arrival at a jump point that orbits a station puts the ship in the
  station's local frame. The ring lives in the jump point's local frame. `RequestTransit` therefore
  refuses the ship with `NotAtGate`, even at the ring, and physics keeps the bodies in separate worlds.
  This affects the station-orbiting layout used by Halcyon in the space fixtures.
- **Better:** Use one rule for the ring's local frame and both kinds of arrival. Keep the ring on
  the jump point's rails in the station's local frame, so ships can fly between the ring and the
  station. Account for the saved frame of existing rings. Test a cruise to Halcyon Gate followed
  by clearance, steering through it and an arrival at the far end.
- **Checked:** `source/game/space/tests/CruiseTests.cpp:327` puts the ship in `Ostra Highport`.
  `source/game/space/tests/GatesTests.cpp:145` creates test ships in `Halcyon Gate`.
  The pinned SDK keys each physics world by system and local frame in
  `../jettison/source/engine/physics/src/PhysicsWorld.cpp:385` and `:967`. The combined trip needs a
  regression run.
- **Effort:** medium, across gate frame placement, arrivals and saved gates.

### 9. [speed] [medium] Gravity places every station and gate on each live step

**Fixed 2026-12-20.**

- **Where:** `source/game/space/src/StarSystemFrame.cpp:64` and `:106`, `GravityAt` and `Position`.
- **Now:** The frame places bodies on demand for rails. Gravity separately allocates a vector
  and evaluates the whole system before selecting the bodies that pull. In Tiryns, that is 36
  body positions for six wells on each physics step that needs gravity. Rails already place the
  live stations and gates through the frame cache, without needing the gravity calculation's copy.
- **Better:** Store the indices of the bodies that pull in body order when making the frame. Build
  the gravity field from their positions in the existing time cache, evaluating ancestors as
  needed. Keep the field's positions owned by the returned callable and keep the sum in body order.
- **Checked:** Counted the bodies and wells in `data/systems/system-tiryns.yaml:9` and traced the
  per-step field lookup at `../jettison/source/engine/physics/src/PhysicsWorld.cpp:2131` and `:2238`,
  with the same call at the SDK pin. Wall time is unmeasured. Compare a live `stargates` run and
  check identical gravity, orbital placement and replay hashes.
- **Effort:** small, in the star system frame and its gravity checks.

## Looked at and sound

- The locked `clang-debug` build and `space` CTest suite passed. All 98 doctest cases passed.
- The last record's five fixes are present. The arrival test preserves the pilot's controls, and the
  after-physics launch test checks displacement over the first step and matches fast-forwarded saves.
  Hosted launch uses the course prepared for settlement. Empty gate queues skip pricing, single exits
  are looked up directly, and the guides show same-system lanes and gates in the hosted step order.
- Single-body and whole-system orbit positions agree to the bit. Lane and cruise fixtures cover saved
  transits, stepped and fast-forwarded placement, and simultaneous arrivals clear of each other.
