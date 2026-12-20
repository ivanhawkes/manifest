# Review: travel

Reviewed at `40a81d22`, 2026-12-20, by Astra 6.3 at medium effort.

The suite covers ordinary journeys, fuel settlement and recovery well. The first priority is to let
a ship leave through a gate built during play without aborting the host. Two other gaps let a ship
carry goods without paying for their mass.

## Findings

### 5. [bug] [high] Leaving through a gate built during play can abort the host

**Fixed 2026-12-20.**

- **Where:** `source/game/travel/src/Travel.cpp:160` (`SystemOf`), `:732` (`Near`), `:1315` (`Advance`)
  and `:2187` (`Plan`), and `source/game/space/src/Gates.cpp:173` (`AddSite`).
- **Now:** A rival expedition creates a ring and saves its body in `GateSites`. A return journey can
  find and pay for that ring. Clearing then looks up its body in the original system. The lookup
  fails and `JETTISON_VERIFY` aborts before the distance check, breaking D-166. Skipping the check
  would still leave `ClearOf` without the target it needs to plot a way out of the station.
- **Better:** Resolve the system with `StarSystems::Find(frame, registry)` for admission, clearing
  and onward hops. Give reach, exclusion and course calculations the same bodies. Keep the resolver
  alive for as long as the itinerary borrows its systems.
- **Checked:** Traced the return from Vinland in source. The rival case stops after the outward
  docking at `source/game/company/tests/ExpeditionTests.cpp:1273`. Extend it to fly back using the
  held return, also after loading. See `source/game/space/src/StarSystem.cpp:63`, `Cruise.cpp:895`
  and the same fault in `docs/reviews/space.md` finding 6. The abort was not run.
- **Effort:** medium, in travel, the live system lookup and the expedition tests.

### 6. [bug] [high] Contract freight adds no mass to the ship that carries it

**Fixed 2026-12-20.**

- **Where:** `source/game/travel/src/Travel.cpp:2124` (`TonnesAboard`),
  `source/game/procurement/src/Freight.cpp:457` (`Collects`) and
  `source/game/world/src/State.cpp:858` (`Chartered`).
- **Now:** D-174 freight occupies hold space through the contract. Collection leaves the carrier's
  cargo lots empty. Travel weighs only lots and opened totes for goods, so even a full freight
  load costs no extra fuel. The same ship can fly a leg it could not fly with those goods as cargo.
- **Better:** Share a world query for freight aboard by item and outstanding totes with `Chartered`.
  Add it to the sealed cargo calculation in stable order. Keep ownership and delivery on the contract.
- **Checked:** Traced admission, settlement and onward burns at `Travel.cpp:980`, `:1094` and `:1147`
  and the policy estimate at `source/game/policy/src/Policy.cpp:401`. The six-tote collection at
  `source/game/procurement/tests/ProcurementTests.cpp:2087` moves the ship by changing its dock.
  Compare a real burn with six ordinary totes, then repeat after partial delivery and reload.
  This is the same fault as `docs/reviews/world.md` finding 8.
- **Effort:** medium, across world, travel and the freight tests.

### 7. [bug] [high] A ship can load cargo after paying for an empty departure

**Fixed 2026-12-20.**

- **Where:** `source/game/travel/src/Travel.cpp:980`, `:1051` (`Started`) and `:1296` (`Advance`),
  and `source/game/company/src/Company.cpp:756` (`Moved`) and `:926` (`Exchanged`).
- **Now:** Queue Travel followed by Load for the same ship in one step. Travel weighs the ship,
  takes the fuel and records a departing journey. Load still sees the origin dock and can fill the
  hold before travel releases the pad. A torch keeps the empty burn because `Resettled` returns
  immediately for it. An exchange queued second can likewise start its 600-second service and
  the ship still leaves that step, contrary to the hold in `docs/stations.md:131`.
- **Better:** Treat a ship with an accepted departure as committed for dockside changes. Share that
  check across cargo, freight, upgrades and tank exchange. Keep the physical dock until release
  succeeds so a refused release leaves the ship usable. Allow loading before travel as usual.
- **Checked:** The ledger allows 32 pending requests per actor
  (`source/game/command/include/manifest/command/Request.h:177`). The pinned SDK drains them before
  systems at `source/engine/sim/src/SimWorld.cpp:266`. The helper at
  `source/game/travel/tests/TravelTests.cpp:113` steps after each request. Test both orders with
  two submissions before one step and fuel enough only for the empty ship. Traced in source.
- **Effort:** medium, in dockside command checks and hosted tests.

### 8. [bug] [medium] Changing a booking in flight can skip or double the docking fee

**Fixed 2026-12-20.**

- **Where:** `source/game/travel/src/Travel.cpp:870` (`Started`), `:1213` (`Ask`), `:1246` (`TakeDocking`),
  `:1640` (`BookingMade`) and `:1717` (`Cancelled`), and `source/game/world/src/World.cpp:338` (`Close`).
- **Now:** Start booked and cancel during cruise. The cap comes back in full and an otherwise
  admitted ship docks free. Missing the window has the same effect. Start unbooked and book
  during cruise instead and the venue takes both the departure fee and the booking's docking fee.
  Each end consults the current booking independently. Neither knows how the other paid.
- **Better:** Record the fee arrangement on the journey. Keep a single payment when a booking
  changes. For a cancelled or missed booking, require ordinary paid admission before continuing
  unbooked. For a late booking, either credit the fee already paid or decline it for this visit.
  Preserve D-158's refunds and D-100's price at departure.
- **Checked:** Traced both orders through `World::Admits` at `World.cpp:288`. The cancellation and
  missed-window cases at `source/game/travel/tests/BookingTests.cpp:455` and `:467` stay home.
  Repeat in cruise, including a save before arrival, and check both accounts and the cap.
- **Effort:** medium, in admission, saved journey state and booking tests.

### 9. [bug] [medium] A paid visit can admit a second landing after the owner denies access

**Fixed 2026-12-20.**

- **Where:** `source/game/travel/src/Travel.cpp:101` (`Booked`), `:1246` (`TakeDocking`) and `:1857`
  (`Undocked`), `source/game/company/src/Company.cpp:1469` (`Sweep`) and
  `source/game/world/src/World.cpp:302` (`Admits`).
- **Now:** Undock after a booked landing and ask to dock again before the hour ends. The first
  visit is still open and marked docked. It overrides a new denial, retains queue priority and
  waives the new docking fee. Once the ship lands again the hourly sweep cannot see that it left.
- **Better:** End the visit on successful release through either departure path. If the refund
  must wait for the hour, mark the visit finished immediately and settle it at the usual time.
  Keep the visit on a refused release.
- **Checked:** Traced the local return in source. The departure at
  `source/game/travel/tests/BookingTests.cpp:388` stays away through the next sweep. Repeat with
  a manual lift and immediate return, with and without a new denial and across a save.
- **Effort:** small if settled on release, in travel and the hourly booking sweep.

### 10. [speed] [medium] Clearing searches every platform before checking whether it is near

**Fixed 2026-12-20.**

- **Where:** `source/game/travel/src/Travel.cpp:1334` (`Advance`) and `:2172` (`StationOf`),
  and `source/game/content/src/Content.cpp:2388` (`FindVenue`).
- **Now:** Each venue in a clearing pass triggers a linear search for the venue already in hand
  and a scan for its platform, even in another system or out of reach. A full pass over the 12
  stations in `data/scenarios/trading.yaml:198` makes 78 venue comparisons and visits 78 platforms
  just for these lookups. The work repeats for each clearing ship.
- **Better:** Skip other systems and test the body's reach first. Resolve a platform only for a
  nearby body, skipping unbuilt sites and keeping scenario order where reaches overlap.
- **Checked:** Counted the two searches in source for a full pass with all 12 platforms. Wall
  time is unmeasured. Compare lookup counts and state hashes with several ships clearing together.
- **Effort:** small, confined to the clearing loop and a check for unbuilt ports.

## Looked at and sound

- The locked `clang-debug` build passed. The locked `travel` CTest suite passed with `-j 24` in
  52.88 seconds, with all 52 cases and 250,021 assertions passing.
- All four earlier fixes are present. A free ship skips the stale release marker, a local approach
  works on empty tanks with the helm left, clearing shares one orbital evaluation across the scan,
  and provisioning asks the docks for a free berth.
- Saved cruises and lane passages agree with uninterrupted journeys in the covered cases. The suite
  also checks extra fuel and refunds on crossing drives, repair bills for both hulls and helm expiry.
