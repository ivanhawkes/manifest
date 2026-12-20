# Review: world

Reviewed at `40a81d22`, 2026-12-20, by Sol 6.2 at high effort.

Scenario seeding is deterministic, and recovery prepares the identity index before replacing the
live world. The priority is to count contracted freight in the mass that sets a ship's fuel burn
and range.

## Findings

### 8. [bug] [high] Contracted freight takes hold space but adds no mass to a voyage

**Fixed 2026-12-20.**

- **Where:** `source/game/world/src/State.cpp:858` (`Chartered`),
  `source/game/procurement/src/Freight.cpp:457` (`Collects`), and
  `source/game/travel/src/Travel.cpp:2124` (`TonnesAboard`).
- **Now:** A successful collection records the totes on the freight contract. They occupy the
  ship's hold under D-174, while `TonnesAboard` weighs only the ship's own `Cargo`. A carrier
  with a full hold of freight therefore burns as much as it would with an empty hold. The same
  omission affects journey admission, fuel settlement and the policy's route estimate
  (`Travel.cpp:980`, `:1094`, `:1147` and `source/game/policy/src/Policy.cpp:401`).
  A leg can be admitted on fuel that would fall short with the same goods loaded as ordinary cargo.
- **Better:** Give world one way to read the active freight aboard a ship by item and outstanding
  tote count. Use it for hold space and for cargo mass, weighing freight with the same packed
  density as sealed cargo and summing in a stable order. Keep freight in the contract for delivery
  and ownership. Cover an awarded collection, a leg whose fuel limit distinguishes the loaded
  ship from the empty one, and the mass after a partial delivery and a save round trip.
- **Checked:** `source/game/procurement/tests/ProcurementTests.cpp:2086` collects six totes of tin
  and checks that the carrier's `Cargo` is empty. That is about 4.63 tonnes at the shipped density
  and packing factor (`data/trade-items/metals.yaml:27` and
  `source/game/config/include/manifest/config/SimulationConfig.h:129`). The test changes the
  carrier's dock directly. The travel suite's burn case weighs ordinary cargo
  (`source/game/travel/tests/TravelTests.cpp:1567`). The freight burn was traced in source.
- **Effort:** medium, in world freight reads, travel and their integration tests.

### 5. [structure] [medium] Company recovery rules still live in the identity service

**Fixed 2026-12-20.**

- **Where:** `source/game/world/include/manifest/world/Identities.h:129` (rule setters),
  `source/game/world/src/Identities.cpp:182`, `:619` and `:659` (`Prepare`), and
  `source/game/company/src/Company.cpp:1785` (company registration).
- **Now:** Company registration copies pad classes, a grant list and installed life support into
  the identity service. Changing which grants, fees or reserves a company may keep reaches
  across the module boundary into the service that saves counters and rebuilds the name lookup.
  Projects and tote sizes have already moved to their owning modules' load checks.
- **Better:** Put the authored limits for charges, grants and installed life support in a company
  load check using its existing rules and content. Keep the component rules and the cross-entity
  checks here where they use the staged index. Keep the live `Hold` and `FuelTanks` queries
  available to their existing callers.
- **Checked:** The pinned SDK runs checks registered with `AddLoadCheck` over the staged registry
  before committing (`source/engine/sim/src/SimWorld.cpp:463` in the SDK at `f6642c96`).
  Procurement and trade use this path at `source/game/procurement/src/Procurement.cpp:1541` and
  `source/game/trade/src/Trade.cpp:3144`. The company recovery case in
  `source/game/company/tests/CompanyTests.cpp:1833` covers the authored fee bound.
- **Effort:** medium, in the company registration and load checks and the identity service.

### 9. [dry] [medium] Tender and freight recovery repeat their shared lifecycle and escrow rules

**Fixed 2026-12-20.**

- **Where:** `source/game/world/src/State.cpp:795` and `:868` (the two `Broken` overloads), and
  `source/game/world/src/Identities.cpp:436` and `:474` (the two account checks in `Prepare`).
- **Now:** Each save check spells out the same bid window, close step, award and completion rules.
  Each then checks that an open contract holds its budget, an awarded one holds its price less
  payment and its bond, and a closed one has neither account. D-174 adopts the tender's lifecycle
  for freight, so any shared rule change can leave two kinds of contract recovering differently.
- **Better:** Share the lifecycle validation and the staged escrow check within world, with
  the winner's ID supplied by the caller. Keep project and region links with the tender, and
  shipper, venues, carrier and collection rules with freight. Exercise both contract types
  through open, awarded with partial delivery, and closed saves.
- **Checked:** Read both validation paths, the matching `Live` predicates in
  `source/game/procurement/src/Procurement.cpp:331` and `source/game/procurement/src/Freight.cpp:47`,
  and the existing common payment rule `PaidFor` in `State.cpp:834`. Searched both source trees
  for `TenderState` and `BondAccount` to check ownership of the lifecycle and escrow.
- **Effort:** small, in world and the existing procurement round-trip tests.

## Looked at and sound

- The locked `clang-debug` build passed, including validation of all three scenarios from the
  staged directory and pack. The locked `world` CTest suite passed with `-j 24` in 0.11 seconds.
- The world suite compares seeded state hashes, checks that IDs continue across a load and
  proves that a refused load leaves the live lookup and state intact. The Debug compile database
  has `-ffp-contract=off` for the world code.
- The previous fixes for the last-tote departure, manual unloading, unlisted orders, holding
  keys and the shared-report inventory are present. Capture reads the venue's indexed orders
  once the book has been built, and the cold path after a load has a parity test in the trade suite.
  The cost of repeated live captures across a publication's sessions remains unmeasured.
