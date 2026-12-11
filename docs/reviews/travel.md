# Review: travel

Reviewed at `6b08c8d`, 2026-12-12, by Sol at high effort.

Travel has good coverage of ordinary departures, gate passages and saved journeys. The priority is to make
a second journey possible after the docks give up releasing a ship, since retrying can strand it and charge
it again.

## Findings

### 1. [bug] [high] A stalled departure makes every retry fail after charging the ship

- **Where:** `source/game/travel/src/Travel.cpp:633` and `:675` (`Started`), `:850` (`Advance`),
  and `../jettison/source/engine/dock/src/Docks.cpp:669` (`Docks::Step`).
- **Now:** When the docks give up on a blocked departure, they remove `Docking` and leave `Dock::LetGo`.
  Travel ends the journey with `DepartureStalled`. A new journey from the now undocked ship pays the fee
  and any fuel or tolls due. It enters `Departing` and reads the same marker, so it fails again without
  flying or asking for a berth. Retries, including a return to the station it left, keep charging the ship.
- **Better:** Start a ship with a live `Docking` in `Departing` and one already free in `Clearing`. Only a
  journey waiting for a release should interpret the marker. Keep `LetGo` under the docks' ownership as its
  header specifies. Test a real dock timeout, then retry and reach a berth. Repeat the retry from a save
  taken just after the stall.
- **Checked:** In GDB, expired the berth's progress timer in the hosted retry case at
  `source/game/travel/tests/TravelTests.cpp:954`. One timeout in the SDK produced `DepartureStalled` for the
  journeys started at steps 2 and 4. The retry returned `Succeeded`. Read the marker's lifetime at
  `../jettison/source/engine/dock/include/jettison/dock/Docks.h:156`; the existing retry at
  `TravelTests.cpp:978` covers a refused release that leaves the ship docked.
- **Effort:** small, in the initial journey leg, its step timing and the hosted retry cases.
- **Fixed 2026-12-12** (a journey starts `Departing` only for a ship with a live `Dock::Docking`, one
  already free `Clearing`, so only a journey that waited for the release reads `Dock::LetGo`; the test
  "A ship whose departure stalled travels back to the pads it left, as saved and as loaded" stalls a
  real departure, then retries, unsaved and from a save, and docks, charged once).

### 2. [bug] [medium] Automatic local docking burns fuel for a cruise it skips

- **Where:** `source/game/travel/src/Travel.cpp:438` (`ByHand`), `:546`, `:569` and `:670` (`Started`),
  and `:875` (`Advance`).
- **Now:** A pilot can undock, leave the helm and ask to dock again while still near the station. Admission
  prices and burns a cruise because the helm is empty. The clearing step sees the ship is near enough and
  goes straight to the berth request. An empty tank or magazine can refuse this approach even though the
  ship only needs its ordinary thrusters.
- **Better:** Decide whether the journey needs a cruise independently of who flies the approach. For a ship
  already free and close enough to dock at the destination, admit the local approach with the docking fee
  and no cruise fuel. Use the same approach decision when advancing it. Read the helm when asking for the
  berth so a lease that expires can still hand the approach to the docks, as D-155 requires.
- **Checked:** In GDB, used the profiled starter and moved the helm-release command before the return to
  Phestos in `source/game/travel/tests/TravelTests.cpp:868`. Admission priced 0.134 kg of reaction mass and
  0.001 kg of pellets, then `Ask` ran straight from `Clearing`. The fuel refusal follows from the comparison
  at `Travel.cpp:629`. The existing zero-burn case at `TravelTests.cpp:786` keeps the helm held.
- **Effort:** medium, in journey admission and advancement, with a hosted return on empty cruise tanks.
- **Fixed 2026-12-12** (`Travel::Local`, the station in the ship's system and within its reach, decides
  the cruise at admission and in `Clearing` alike, whoever holds the helm; `Ask` already reads the helm
  as it asks for the pad. The test "Travel within a station's reach is an approach with no cruise,
  whoever flies it; past, a cruise" returns a ship with the helm left on empty tanks, the docks flying it in).

### 3. [speed] [medium] Clearing recalculates the system's orbits for each station it checks

- **Where:** `source/game/travel/src/Travel.cpp:899` (`Advance`) and `:1537` (`StationOf`),
  `source/game/space/src/Cruise.cpp:882` (`ClearOf`) and `:1048` (`CruiseTravel::Prepare`).
- **Now:** Each clearing tick looks up venues one by one. `ClearOf` allocates and evaluates the whole
  system before testing the distance to each station, and plots a course even when travel will keep the
  steering destination it already has. In `trading`, a full pass checks 12 stations against 21 body
  positions each, or 252 body visits before cruise preparation, for one ship in one tick.
- **Better:** Share the station reach test with cruise preparation. Scan the relevant stations using
  positions at the end of physics, with at most one system evaluation. Compute a steering course only
  for a nearby station when the ship needs one. Preserve the choice of station if reaches overlap.
- **Checked:** Counted the venues at `data/scenarios/trading.yaml:193` and bodies at
  `data/systems/system-alba.yaml:11`, and traced allocation and orbit evaluation at
  `source/game/space/src/StarSystem.cpp:179`. Timing is unmeasured. Compare live clearing cost and the
  stepped and fast-forwarded outcomes when more than one ship clears at once.
- **Effort:** medium, in the `space` reach query and its travel caller.
- **Fixed 2026-12-12** (`Space::WithinReach` is the one reach test, used by `ClearOf` and
  `CruiseTravel::Prepare`; `Clearing` evaluates the system once where physics left it, scans the venues
  in the scenario's order as before, and plans a flight out with `ClearOf` only for a ship in reach
  without a destination. The flight's step evaluates the system a second time, in `ClearOf`. No pin
  moved; the `space` and `travel` suites and every fixture pass unchanged).

### 4. [dry] [medium] Provisioning and arrival choose a free pad with separate copies of the same rule

- **Where:** `source/game/travel/src/Travel.cpp:1621` (`Fleet::FreePad`) and
  `../jettison/source/engine/dock/src/Docks.cpp:739` (`Docks::FreeBerthFor`).
- **Now:** Both walk the platform's pads, exclude display pads and choose the lowest-ranked compatible
  free pad, breaking ties by pad number. Manifest uses its copy to provision starters and grant hulls.
  The SDK uses its own to give a pad to an arriving ship, adding its requested feature where applicable.
  A change to pad ranking or eligibility can therefore make the two ways of placing the same hull disagree.
- **Better:** Let the SDK's selection take a platform and a vehicle definition, with the current feature
  filter for queue service. Have Manifest resolve its venue and hull ID and use the same selection before
  it creates the ship. Keep authored layout compatibility checks in `Content::PadFits`, which answers
  whether a hull can ever dock there.
- **Checked:** `rg -n 'FreePad|FreeBerthFor' source ../jettison/source` found the two implementations and
  their callers. Compared the filters and rank tie-break at the SDK pin, and read the provisioning and
  grant calls at `source/game/company/src/Company.cpp:397` and `:447`. The hosted cases check the starter's
  pad and the choice of pad class for other hulls.
- **Effort:** small, in Jettison's docks API and Manifest's provisioning path.
- **Fixed 2026-12-12** (Jettison `90a1a966` makes `Docks::FreeBerth` public, the rule `FreeBerthFor` now
  calls; `Fleet::FreePad` resolves the station and hull and asks it, with `Content::PadFits` kept for
  the authored layouts. The hosted cases on the starter's pad and other hulls' pad classes pass
  unchanged, as do the provisioning fixtures).

## Looked at and sound

- The locked `clang-debug` build and the locked `travel` CTest suite passed. The suite took 36.85 seconds.
- The hosted cases cover a full pad queue, an approach handed to a pilot and back to the docks, lease
  expiry, hard contacts billed to both hulls, and unpaid repairs holding a docked ship.
- The suite checks the system order and compares saved and unsaved travel mid-cruise and mid-lane.
  Crossing fuel is checked against the prepared course, including further charges and refunds.
- Fare scales and ownership survive a save. The suite checks prepaid tolls and tax, fine payments and
  debt, and a governor's pardon of one region's share. L56 tracks pricing fuel from the speeds flown.
