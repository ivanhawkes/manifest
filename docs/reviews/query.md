# Review: query

Reviewed at `6b08c8d`, 2026-12-12, by Sol at high effort.

The snapshots own their data and give the server, console and local client a common view of the completed
step. The first change worth making is to count the actor's regions once when pricing all the regions for
sale.

## Findings

### 1. [speed] [medium] Each region for sale makes the query recount the actor's entire portfolio

- **Where:** `source/game/query/src/Query.cpp:105` and `:135` (`Observe`),
  `source/game/world/src/World.cpp:188` (`GovernedBy`) and `:199` (`RegionPrice`).
- **Now:** Every saleable region's quote walks all regions and resolves their governors to compute the
  same actor's portfolio multiplier. A snapshot of R regions with A regions for sale performs A full
  portfolio scans. The server does this for each session due a view, and the local client does it on
  refresh.
- **Better:** Let the world pricing calculation take the actor's governed count for bulk quote callers.
  Compute it once per snapshot, keep its calculation and the pricing rule in world, and keep `Buy`
  quoting against current state when it runs. The NPC purchase candidate loop can reuse its count too.
- **Checked:** Traced `source/game/remote/src/Server.cpp:433`,
  `source/apps/client/src/ClientModel.cpp:406`, `source/game/company/src/Company.cpp:569`, and
  `source/game/policy/src/Policy.cpp:1972`. The scan count follows from the loops. Timing is unmeasured.
  `source/game/company/tests/CompanyTests.cpp:1831` exercises the higher second quote through `Buy`.
- **Effort:** small, across query, world pricing and the NPC purchase loop.
**Fixed 2026-12-12** (`World::RegionPrice` takes the principal's governed count; `Observe` counts it once a snapshot and the NPC purchase once a company, while `Company::Buy` counts it as it runs; the company test "A company buys the rights of a region the AI runs at its price, a governor's next dearer" quotes the dearer second region through `Observe`).

### 2. [dry] [medium] Snapshot and simulation warehouse reads spell the same holding key separately

- **Where:** `source/game/query/src/Query.cpp:187` (`Held`), `source/game/world/src/State.cpp:29`
  (`Broken(Stock)`) and `:305` (`Find`), `source/game/trade/src/Trade.cpp:514` (ledger `Find`),
  `source/game/company/src/Company.cpp:716` (`HoldingKey`), `:756` (`Moved`) and `:942` (`Refuelled`),
  and `source/game/procurement/src/Procurement.cpp:679` (`Delivers`).
- **Now:** The market screen reads the available stock for each displayed good through `Held`, which
  walks all the company's holdings until the venue and item match. World has a second linear lookup
  over the same rows, while validation and inserts separately spell the key that orders those rows.
- **Better:** Put the venue-and-item key in world and give the exact lookup a span of holdings so stock
  and snapshots can share it. Use the SDK's `Core::FindSorted` and use the same key for insertion
  positions. Keep the query's available-only result for the market screen.
- **Checked:** Read the key comparisons and searched `HoldingKey`, `std::tie` on venue and item, and
  the two-field comparisons in both repositories. Read `Core::FindSorted` at the pinned SDK. This is
  the query side of `docs/reviews/world.md` finding 6. `source/apps/client/src/ClientModel.cpp:572`
  is the game's caller.
- **Effort:** small, across the shared stock lookup, its readers and the existing writer tests.
**Fixed 2026-12-12** (with world finding 6, the same change: `Held` reads `World::Find` over the snapshot's holdings, the available-only result kept).

### 3. [tests] [medium] The fine tests can pass if the snapshot loses the debt or pardon

- **Where:** `source/game/query/src/Query.cpp:120` and `:136` (`Observe`),
  `source/game/travel/tests/TravelTests.cpp:1731` (forgiveness), and
  `source/game/remote/tests/RemoteTests.cpp:127` (snapshot archive round trip).
- **Now:** The travel test checks the balances and pardon in the registry. The query's governor test
  has no fines, and the archive round trip has no region. Dropping a debt from the governor's view or
  omitting public pardons from the wire would leave those checks passing. The governor's client uses
  the debt list to offer forgiveness.
- **Better:** Use the existing travel case to check the governor's, a second player's and the
  administrator's region views before and after forgiveness. Check that the debt is visible only to
  the governor and administrator, then disappears and leaves a public pardon. Include both populated
  fields in the remote archive round trip.
- **Checked:** Read the travel case, `source/game/query/tests/QueryTests.cpp:220`, the fine controls
  test at `source/apps/client/tests/ScreensTests.cpp:173`, the client's projection at
  `source/apps/client/src/ClientModel.cpp:535`, and the registrations at
  `source/game/remote/src/Protocol.cpp:77` and `:94`. Both fields are present in the current code.
- **Effort:** small, in the travel and remote suites.
**Fixed 2026-12-12** (the travel test "A player governor forgives what a company owes its region of its fines, and it is kept" checks the region's view to the governor, the Administrator and a second player before and after forgiveness, the debt seen by the first two alone and the pardon by all; the remote test "a snapshot crosses the wire whole, its policies, jobs, bids, tenders and fines with the rest" round-trips a region with both fields populated).

### 4. [docs] [medium] The query contract describes the old market coverage and overstates delivery cadence

- **Where:** `source/game/query/include/manifest/query/Query.h:174` (`Snapshot`), `docs/world.md:340`
  and `:345` (Queries), and `docs/server.md:113` (Replies and snapshots).
- **Now:** The query contract describes markets as the player's own reports with some venues unknown.
  D-131 and D-133 give a provisioned player the shared reports for every market, selected by fleet
  location, with live books at their docks. The world guide also says each session receives a
  snapshot after each step. The server asks for publication after a step and limits the delivery rate.
- **Better:** Describe the market part as the shared published set with live substitutions, linking
  the trading guide for the two delays. Distinguish the step a snapshot represents from the server's
  delivery cadence, linking the server guide for the latter.
- **Checked:** Read `source/game/query/src/Query.cpp:92`, `source/game/world/src/Markets.cpp:79`,
  `source/game/trade/src/Trade.cpp:2591`, `source/game/remote/src/Server.cpp:66` and `:433`, and
  `docs/trading.md:190`. The specialist guides already describe the settled behaviour.
- **Effort:** small, in `Query.h` and the hosted-world guide.
**Fixed 2026-12-12** (`Query.h`'s `Snapshot` and `docs/world.md` (the snapshot concept, the `markets` row and the paragraph after the table) describe the one published set with live substitutions, linking trading for the delays, and tell the step a snapshot is of from the server's delivery cadence, linking the server guide; `docs/server.md` points to the hosted world's table instead of restating it; the same stale "own reports" went from `docs/policies.md` and the console's header comment).

## Looked at and sound

The Clang Debug build and the `query` suite passed. The suite checks that observation leaves the state
hash alone and that cargo in an earlier snapshot survives a later unload. I traced the company, bid and
tender filters through the procurement and remote callers. Watched tenders add public terms while sealed
bids stay with their own company and the administrator. The region purchase test quotes through the same
pricing rule that the command uses.
