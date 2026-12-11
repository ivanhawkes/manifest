# Review: content

Reviewed at `875b53b`, 2026-12-11, by Sol at high effort.

The loader uses the SDK's registry and archives, and the suite checks layer precedence and content
identity. The priority is to validate ship supplies in the mode that will use them, so an ordinary
tuning change cannot turn a successful validation into a server abort.

## Findings

### 1. [bug] [high] A supply change can pass validation and abort server start-up

- **Where:** `source/game/content/src/Content.cpp:477` (`CheckDrives`), `:997` (`CheckTuning`),
  `:1413` (`CheckScenarios`), `:1985` (`PelletItem`) and `:2002` (`FindItem`).
  `source/game/company/src/Company.cpp:1583` (`RegisterCommands`).
- **Now:** The checks resolve oxygen, cartridges, reaction mass and drive pellets against the whole
  registry. `FindItem` searches only the mode's selection. An overlay can add a valid oxygen good and
  point `lifeSupport.oxygenItemId` at it while leaving it out of that selection. The validator accepts
  the scenario, then company registration aborts at its verified lookup. The same gap for pellets
  reaches `PelletItem` during refuelling and travel (`Company.cpp:924`,
  `source/game/travel/src/Travel.cpp:574`).
- **Better:** In each hosted scenario's checks, resolve the three shared supplies and the pellet items
  of its starter and grant hulls against its mode's items. Report the scenario, mode, referring field
  and missing ID. Keep the whole-registry unit checks and permit sandbox modes with no hosted scenario
  to omit ship supplies. Test a correctly defined but unselected supply and a selected replacement.
- **Checked:** With the `service-good` overlay under `build/reviews/modules/content/`, the locked
  `manifest-validate` accepted `trading`. The locked `manifest --check-startup` aborted at
  `Company.cpp:1587`. The pellet path was traced in source. The cases at
  `source/game/content/tests/ContentTests.cpp:520` cover missing definitions and wrong units.
- **Effort:** small, in scenario validation and content tests.

**Fixed 2026-12-11** (each scenario's checks require its mode to select the tuning's oxygen, cartridge and reaction mass and the starter's and each grant's pellets, naming the scenario, field, mode and item; the content suite's new case refuses an unselected supply and loads a selected replacement, and failed before the fix).

### 2. [resilience] [medium] The validator accepts market timings the host refuses

- **Where:** `source/game/content/src/Content.cpp:789` and `:1062` (`CheckTuning`),
  `source/game/trade/src/Trade.cpp:376` and `:2323` (market rules and `SalesWindowSteps`),
  `source/game/world/src/Periods.cpp:17` (`PeriodsOf`) and `source/game/host/src/Start.cpp:256` (`Validate`).
- **Now:** The content check accepts a positive far report delay of 1,500 seconds with the shipped
  600-second report delay. Trade rejects it because the far delay must contain a whole number of
  reports. Turn length, order life and the sales window also have fixed-step requirements that are
  first enforced during world registration. The pack build runs the validator on every scenario and
  cannot catch these failures, despite the start-up guarantee at `docs/content.md:32` and `:526`.
- **Better:** Share the conversion of economy and market timings to steps between the validator and
  world registration. Give it the host's fixed step when validating packaged content, and the world's
  step when registering it. Test both entry points with the same off-cadence delay and with a valid
  change to the cadence.
- **Checked:** With the `report-clock` overlay under `build/reviews/modules/content/`, the locked
  `manifest-validate` accepted `trading`, and `manifest --check-startup` exited 1 in the world phase
  with the 1,500- and 600-second values. The cases at `source/game/trade/tests/TradeTests.cpp:616`
  cover refusals at registration. `source/apps/manifest/CMakeLists.txt:59` shows the pack check.
- **Effort:** medium, across tuning validation, host registration and the validator tests.

**Fixed 2026-12-11** (`World::MarketStepsOf` beside `PeriodsOf` converts the market's timings, Trade registers with both at the world's step and `Host::Validate` runs both at `Host::kFixedStep`, refusing in the world phase as a session does; the host suite's 1,500-over-600-second case failed before the fix, and both it and trade's take 300-second reports).

### 3. [bug] [medium] Same-named bodies in different systems share cached journeys

- **Where:** `source/game/content/src/Content.cpp:699` (`RoutesOf`) and `:1894` (`RouteTo`),
  `source/game/space/src/StarSystem.cpp:104` (`Resolve`), and
  `source/game/travel/src/Travel.cpp:1435` (`Plan`).
- **Now:** Body names are resolved within a system, but the route key contains only the origin body's
  name and the destination venue. Two systems with a moon of the same name outside the scenario's
  named planet list can each contribute a route to one venue. The second route is appended to the
  first. A journey from the second moon looks for the first system's gate in the second system and
  returns `NoCourse`. Each system's own body list passes its uniqueness check.
- **Better:** Key the route by origin system, origin body and destination venue. Use the same key in
  `RouteTo` after resolving the origin body to its parent where appropriate. Test two systems with a
  shared body name and routes to a venue in a third. Assert that both routes begin in their own systems.
- **Checked:** Traced both inserts, the lookup and the gate's frame check at `Travel.cpp:1462`.
  The hosted case at `source/game/travel/tests/TravelTests.cpp:379` uses distinct origin body names.
  The duplicate-name journey was traced in source and needs a regression run.
- **Effort:** small, in the route table and a route test.

**Fixed 2026-12-11** (`ContentSet::routes` is keyed by the origin system, its body and the venue, in `RoutesOf` and `RouteTo`; the content suite's case of a moon of one name in Tiryns and Undina, routed to Kaupangr, failed before the fix with both routes in one entry).

### 4. [structure] [medium] A scenario can finish validation before its galaxy has been checked

- **Where:** `source/game/content/src/Content.cpp:610` (`CheckDocks`), `:624` (`ResolvedSystem`),
  `:1433` and `:1509` (`CheckScenarios`), and `:1880` (`Build`).
- **Now:** The dock pass resolves every star system and discards it. The scenario pass resolves copies
  again, and validates a galaxy only if it has lanes. Building the selected scenario repeats both
  operations. A lane-free scenario's galaxy fields, such as its system positions, are first checked
  when it is selected. Then a galaxy error escapes without the scenario path and layers that the
  scenario checker supplies. This contradicts the whole-set contract at `docs/content.md:426`.
- **Better:** Resolve each system once. Use one preparation path to check and resolve each scenario's
  galaxy, including a galaxy with no lanes. Feed the selected scenario's prepared systems and galaxy
  into `ContentSet` and build its routes there. Test a lane-free scenario's diagnostic while another
  scenario is selected.
- **Checked:** Compared the three resolution sites and the position and rate checks at
  `source/game/space/src/Galaxy.cpp:48`. Existing cases cover broken system references and lane
  endpoints at `source/game/content/tests/ContentTests.cpp:964` and `:1024`.
- **Effort:** medium, in content loading, scenario assembly and its suite.

**Fixed 2026-12-11** (`CheckDocks` returns the systems it resolves, `CheckScenarios` builds every scenario's galaxy from them, lanes or none, reporting under `galaxy` with the scenario's path, and `Build` takes the selected one's; the content suite's case of governance's negative toll, with stargates and with governance selected, failed before the fix).

### 5. [dry] [medium] Validation reconstructs the registry's layer history from disk

- **Where:** `source/game/content/src/Content.cpp:128` (`Checker::Require`),
  `../jettison/source/engine/sim/src/DefinitionRegistry.cpp:95` (`LoadWith`), and
  `../jettison/source/engine/vfs/src/FileSystem.cpp:505` (`ReadPatched`), checked at the SDK pin.
- **Now:** To name a broken record's sources, Manifest reads both paths again and reconstructs the
  topmost whole file and surviving patches. The VFS already selected those exact layers when the
  registry loaded the record. During ordinary edits to a loose overlay the second read can describe
  a different version of the stack or replace the original validation error with a read failure.
- **Better:** Retain the small list of source paths and mounts with each loaded registry record. Use
  it in `Checker` to explain the record actually checked. This also removes the need to pass a second
  file-system argument to the content loader. Keep the replacement-and-repatch case as a check of the
  reported sources.
- **Checked:** Read both selection paths and the registry's `Files` accessor at
  `../jettison/source/engine/sim/include/jettison/sim/DefinitionRegistry.h:114`. Searched `ReadLayers`
  and `ReadPatched` in both trees. `source/game/content/tests/ContentTests.cpp:1278` checks precedence
  with stable files. The change between reads was traced in source. The VFS review also noted the
  duplicated selection in `../jettison/docs/reviews/vfs.md:193`.
- **Effort:** medium, in the SDK registry, its Manifest callers and the layer-reporting test.

**Fixed 2026-12-11** (with Jettison `cdebd54c`'s `DefinitionRegistry::Sources`: `Checker` names a record's layers from the registry, `ReadLayers` is gone from content, and `LoadContent` and `LoadScenario` take the registry alone, its file system being the one it read).

## Looked at and sound

- The locked `clang-debug` build passed, validating all three scenarios from the directory and pack
  and comparing their manifests. The locked `content` CTest suite passed with `-j 24` in 17.2 seconds.
- The content suite checks a replacement followed by another patch, including the exclusion of
  shadowed layers from the diagnostic.
- The staged pack and directory have canonical manifests. Price text, selection order and even an
  unselected definition affect identity, and the suite checks the first difference in both directions.
- Definition names are walked in sorted registry order. Mode selections preserve their authored order
  and the returned set owns its values independently of the temporary registry.
