# Review: world

Reviewed at `6b08c8d`, 2026-12-12, by Sol at high effort.

Scenario seeding is deterministic, and identity recovery prepares the replacement index before the
world takes the save. Fix the policy departure that can save a delivery job after refuelling has
consumed its entire lot. That snapshot can prevent the host from restarting.

## Findings

### 1. [bug] [high] Refuelling with the last trade tote can make saves fail to load

- **Where:** `source/game/world/src/State.cpp:371` (`LeaveLot`) and `:442` (`Broken(Job)`),
  `source/game/world/src/Identities.cpp:272` (`Prepare`),
  `source/game/policy/src/Policy.cpp:709` (`Context::Go`) and `:1596` (`Buy`),
  `source/game/travel/src/Travel.cpp:579` (`Started`), and
  `source/game/company/src/Company.cpp:997` (`Refuelled`).
- **Now:** A policy can buy one tote of its own drive's pellets as cargo. If the ship opens that tote
  to top up its magazine while starting the delivery cruise, `LeaveLot` resets the job. After the
  successful travel command returns, `Go` writes `ToDestination` onto the reset job. The job has
  no item, destination or totes, and stays in that phase while the journey runs. `Identities::Prepare`
  refuses any snapshot taken in that state. If both retained snapshots were taken during the journey,
  automatic journal recovery runs out of snapshots to try.
- **Better:** Read the job again after starting travel. When the lot is gone, let the accepted
  journey finish before the policy chooses again, with a valid job throughout. Test a policy
  departure that opens the last sealed tote and round-trip the world while the journey is active.
- **Checked:** Traced the reset, phase write and load refusal, including recovery and snapshotting at
  `source/game/host/src/Journal.cpp:372` and `:516`. The shipped trading scenario lists fusion
  pellets at two venues (`data/scenarios/trading.yaml:324` and `:562`). The pellet test at
  `source/game/policy/tests/PolicyTests.cpp:1606` leaves one tote aboard and starts travel manually.
  The all-totes case was traced in source and still needs a runtime regression.
- **Effort:** medium, in policy departure, world job accounting and the policy save test.
**Fixed 2026-12-12** (`Context::Go` leaves a job whose lot the departure's refuel opened in `Choosing`, and a choosing job waits out a journey under way, in `Decide` and `RunNext`; the policy test "A policy whose departure opens its lot's last tote for the magazine chooses after the journey" failed with the load refusal before the fix).

### 2. [bug] [medium] Manual unloading can leave a policy trying to sell goods it no longer carries

- **Where:** `source/game/world/src/State.cpp:371` (`LeaveLot`),
  `source/game/company/src/Company.cpp:735` (`Moved`), `:846` (`Refilled`) and `:881` (`Replaced`),
  `source/game/procurement/src/Procurement.cpp:654` (`Delivers`), and
  `source/game/policy/src/Policy.cpp:106` (`Sets`) and `:1607` (`Sell`).
- **Now:** A player can switch off the policy, unload its cargo at a berth and switch it on again.
  The successful unload only changes `Cargo` and `Stock`. The policy resumes with the same lot and
  may keep retrying to unload more than the hold contains. Manual contract deliveries and opening
  sealed totes for life support also leave the job's count and cost intact. Pellet refuelling
  already subtracts tracked totes after accounting for the spare ones of that item.
- **Better:** Use the remaining sealed count to reconcile the job after permanent cargo removals.
  Share the accounting with pellet refuelling and preserve the distinction between a permanent
  removal and the temporary unload during a policy sale or seizure. Test unloading part and all of
  an automated lot with the policy disabled and then resuming it.
- **Checked:** Traced the public unload handler at `Company.cpp:1634`, the policy toggle and the
  `InsufficientStock` branch. `source/game/policy/tests/PolicyTests.cpp:1606` covers the corresponding
  pellet case. The manual path was checked in source.
- **Effort:** medium, across world, company and policy cargo accounting.
**Fixed 2026-12-12** (`World::ReconcileLot` cuts a job's lot to the sealed totes of its item aboard, spare totes first; the policy runs it before each ship's decisions and pellet refuelling uses it in place of its own count; the world test "A job's lot is cut to the sealed totes aboard, the spare ones the first to go" and the policy test "A lot unloaded by hand while its policy is off leaves the job, all of it or part", which failed without the policy's call).

### 3. [bug] [medium] Market reports hide accepted orders in goods a venue does not list

- **Where:** `source/game/world/src/Markets.cpp:26` (`Capture`) and `:117` (`MarketsFor`),
  `source/game/trade/src/Trade.cpp:952` (`Placed`) and `:2374` (`Capture`), and
  `source/apps/client/src/ClientModel.cpp:552` (the market screen) and `:791` (`Sell`).
- **Now:** The command accepts a bid for any scenario item at any scenario venue. A report starts
  with the venue's authored rows and skips orders for other goods. A tin bid at Kaupangr is absent
  from both the live book shown to another player docked there and the delayed books. The graphical
  market builds its sellable rows from those reports, so the bid cannot be filled from that screen.
- **Better:** If traders may open a market for a new good, add its orders and sales to the live and
  delayed captures in stable order. If authored rows define the tradable pairs, check the pair in
  `Placed` and handle existing off-list orders. Exercise the same order through admission, the live
  report and the delayed reports.
- **Checked:** Read the scenario selection and Kaupangr rows in `data/scenarios/trading.yaml:23`
  and `:195`, and both capture callers. This gap in D-133's reports is also in
  `docs/reviews/trade.md` finding 4.
- **Effort:** medium, in trade admission or capture and the market tests. The rule needs a decision.
**Fixed 2026-12-12** (by trade finding 4, `60d8fcb` on feature-base, the brief's `ade4bb6` before its rebase: `Place` refuses an item the venue's market does not list, so the authored rows define the tradable pairs and every order admitted is one the live and delayed reports show; the trade test "A refused order writes nothing a trade would" refuses Phestos's unlisted tin).

### 4. [speed] [medium] Each reader rebuilds the same live market from the whole order book

- **Where:** `source/game/world/src/Markets.cpp:12` (`Capture`) and `:96` (`MarketsFor`),
  `source/game/trade/src/Trade.cpp:56` (`Markets`) and `:95` (`Listing`),
  `source/game/query/src/Query.cpp:94` (`Observe`), and
  `source/game/remote/src/Server.cpp:433` (`SendSnapshots` callback).
- **Now:** Live and delayed capture walk every resting order, search the venue's lines for each
  matching item and walk its sales. The server repeats this work for each session viewing the same
  docked market during a publication. Matching already keeps a venue-and-item order index.
- **Better:** Expose const reads of that index to capture and rebuild it before the first read after
  load. Reuse a venue's live capture within a completed snapshot publication, applying each fleet's
  visibility when building its view. Let policies capture at the point of decision, where an
  earlier ship can already have changed the book in the same step.
- **Checked:** Traced the server's per-session call and the policy call at
  `source/game/policy/src/Policy.cpp:585`. This shares the traversal in `docs/reviews/trade.md`
  finding 5. L01 records publication times for whole snapshots. Capture's share is unmeasured.
- **Effort:** medium, in the world and trade book boundary, query, server and their tests.
**Fixed 2026-12-12** in part (the whole-book scan, by trade finding 5, `bdb86fd` on feature-base, the brief's `cc037d1` before its rebase: `World::Books` indexes the book by venue and item, rebuilt on first read after a load, and `Capture` reads its venue's orders from it). **Kept 2026-12-12** (reusing a venue's live capture across a publication's sessions: a capture now walks only its venue's own orders, the reuse would thread a cache through `Query::Observe`, `World::MarketsFor` and the server for a cost L01 has not measured, and policies already capture at their decision; revisit when publication timings show capture's share).

### 5. [structure] [medium] The identity service owns save rules that the feature modules already hold

- **Where:** `source/game/world/include/manifest/world/Identities.h:86` and `:140` (rule setters),
  `source/game/world/src/Identities.cpp:113` (`CheckProject`) and `:152` (`Prepare`),
  `source/game/company/src/Company.cpp:1553`, `source/game/trade/src/Trade.cpp:341`, and
  `source/game/procurement/src/Procurement.cpp:1252` (`Register`).
- **Now:** The service that saves the ID counters and rebuilds the identity index also takes copies
  of the project inputs, tote sizes, installed life support, grant names and fee limits so it can
  apply each feature's load rules. Procurement copies `plan.needs` into a second map, and trade
  copies `unitsPerTote` from its rules. Adding a content-dependent check can require changes to
  both the owner and the identity service's public interface.
- **Better:** Register the content-dependent checks in company, trade and procurement through
  `SimWorld::AddLoadCheck`, capturing their existing rules and reading the staged registry. Start
  with projects and tote sizes. Keep the saved counters, index preparation and identity checks
  with the identity service. Keep the live hold and tank lookups available to their callers.
- **Checked:** At the SDK pin, `source/engine/sim/include/jettison/sim/SimWorld.h:370` declares the
  hook and `source/engine/sim/src/SimWorld.cpp:437` runs it before committing. The SDK's
  `source/engine/transit/src/Passage.cpp:144` uses it with the rules its runtime system already owns.
- **Effort:** medium, in world and the three feature registration and recovery paths.
**Fixed 2026-12-12** (in part, as the review proposes to start: projects and tote sizes are now procurement's and trade's own load checks (`SimWorld::AddLoadCheck`) at registration, over their existing rules; `Identities` loses `SetProjects`, `SetTotes`, `ProjectNeeds` and `CheckProject`, and `docs/world.md` says which rules are a module's load check. Holds, fuel tanks, life support, grants and charges stay setters for now: `Hold` and `FuelTanks` are live lookups callers use, and moving the rest is a later step of the same shape. The procurement test "A save whose project holds or has worked what it may not does not load" and the company test "A save past content's bounds on fees, opened totes or a tax carry does not load" pass through the new checks).

### 6. [dry] [medium] Five modules repeat the key for looking up warehouse holdings

- **Where:** `source/game/world/src/State.cpp:29` (`Broken(Stock)`) and `:305` (`Find`),
  `source/game/trade/src/Trade.cpp:514` (the ledger's `Find`),
  `source/game/company/src/Company.cpp:716` (`HoldingKey`), `:756` (`Moved`) and `:942` (`Refuelled`),
  `source/game/procurement/src/Procurement.cpp:679` (`Delivers`), and
  `source/game/query/src/Query.cpp:187` (`Held`).
- **Now:** Every holding is ordered by venue and item. Validation, insertion and exact lookup each
  spell that key again. The world and query reads walk the sorted vector linearly. Even read-only
  callers must choose between duplicate searches with different interfaces.
- **Better:** Own the holding key in world. Project it to a pair of string views for ledger, cargo
  and delivery insertion with `lower_bound` and exact lookup with the SDK's `Core::FindSorted`.
  Give stock and snapshot readers one exact lookup over a span of holdings. Test the same item at
  two venues and a missing item whose insertion belongs between existing entries.
- **Checked:** Searched `HoldingKey`, `std::tie` on venue and item, and the two-field comparisons in
  both source trees. Read the listed lookups and the SDK's `Core::FindSorted` at the pin.
- **Effort:** small, across the stock readers, writers and their existing tests.
**Fixed 2026-12-12** (with query finding 2: `World::HoldingKey` and `World::KeyOf` own the key; `World::Find` is the one exact lookup over a span of holdings, by `Core::FindSorted`, which stock, the policy, trade and the query's `Held` call; trade's ledger, company's load, unload and refuel and procurement's delivery find their insertion place by `lower_bound` on `KeyOf`; the world test "A region's director, a ship's owner, and what a cargo, a stock and facilities hold" covers the same item at two venues and a missing one's place between them).

### 7. [docs] [medium] The save inventory describes the former ownership of market reports

- **Where:** `docs/world.md:74`, `:115` and `:166`, `source/game/world/src/World.cpp:35`
  (`RegisterWorld`), `source/game/trade/src/Trade.cpp:2591` (`Publish`), and
  `source/game/host/tests/HostTests.cpp:208` (the inventory test).
- **Now:** The guide puts `Reports` on every principal despite D-131's single shared set on its own
  entity. The region row omits `Fines`, the registration count says 32 where the tested list has 39,
  and the recovery guide points to the former `Identities::Load` entry point. This is the inventory
  contributors are told to extend when adding saved state.
- **Better:** Describe the shared report entity, add `Fines` to the region row and link registration
  order to the host inventory test. Describe recovery as `Prepare` followed by `Commit`, naming
  which rules are local to a component and which depend on other entities or content.
- **Checked:** Compared the table with the registration and the host's exact component list, then
  traced the report entity's creation and the staged load at the SDK pin.
- **Effort:** small, in `docs/world.md`.
**Fixed 2026-12-12** (`docs/world.md`: the shared `Reports` entity has its own inventory row and the principal's lost it, the region row has `Fines`, registration points to the host suite's pinned list instead of a count, and a load is `Identities::Prepare` then `Commit`, with the rules local to a component, across entities, given by setters and as a module's load check each named; the stale `Identities::Load` in a procurement comment went too).

## Looked at and sound

- The `clang-debug` build and the `world` CTest suite passed through `../jettison/scripts/heavy.sh`.
  The suite ran with `-j 24` and passed in 0.10 seconds.
- The world suite compares initial state hashes, proves counters continue across a load, and checks
  that a refused load preserves the live state and lookup. The SDK commits only after preparation.
- World translation units compile with `-ffp-contract=off`. Host validation and registration share
  the step conversions. The trade suite covers report delay, sales expiry and save round-trips.
