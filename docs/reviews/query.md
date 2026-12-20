# Review: query

Reviewed at `40a81d22`, 2026-12-20, by Astra 6.3 at medium effort.

Snapshots own their data and keep the actor's private records separate from public reports.
The first fix belongs in the console, where the list of freight open for bids also shows closed work.

## Findings

### 5. [bug] [medium] The console lists cancelled and awarded freight as bidding opportunities

**Fixed 2026-12-20.**

- **Where:** `source/game/query/src/Query.cpp:279` (`Observe`) and
  `source/tools/console/ManifestConsole.cpp:557` (`DescribeFreightAt`), `:1262` and `:2611`.
- **Now:** D-179 gives the shipper and carrier their contracts in any retained state. The console
  filters that combined snapshot by origin alone for `freight list <venue>`. After Ada cancels
  a post, the local list still includes it because the administrator sees every company. A connected
  Ada sees it too. D-179 and `docs/console.md:299` promise only contracts open for bids.
- **Better:** Require both the watched origin and `World::TenderState::Open` in `DescribeFreightAt`.
  Keep the full history in `Observe`. Extend the cancellation test to list the origin before and
  after cancellation and check that only `observe Ada` still shows the cancelled post.
- **Checked:** Traced both console paths and the retained contract in
  `source/tools/console/tests/ManifestConsoleTests.cpp:1222` and `:1252`. The test checks
  `observe` after cancellation and never repeats the list. The console suite was not run.
- **Effort:** small, in the console and its existing test.

### 6. [tests] [medium] Freight visibility tests miss an unrelated player and a bidder who stops watching

**Fixed 2026-12-20.**

- **Where:** `source/game/query/src/Query.cpp:261` and `:283` (`Observe`),
  `source/apps/client/tests/ClientModelTests.cpp:2359`, `:2388` and `:2436`, and
  `source/game/remote/tests/RemoteTests.cpp:150`.
- **Now:** Bea watches the origin before Ada posts and wins the contract herself. Sending all
  freight to everyone or dropping the standing bid as a reason to see a contract would both pass
  those checks. The wire test starts with a hand-built snapshot, after selection has happened.
- **Better:** In the existing freight case, observe as a third principal with no watch, a different
  venue and the origin. Only the last should show the open post. Check that Bea still sees it
  without a watch while bidding, loses it on withdrawal and sees it as carrier after award.
  At award the third principal should lose it even while watching the origin.
- **Checked:** Searched the test tree for freight snapshot reads. The venue isolation test at
  `source/game/remote/tests/RemoteTests.cpp:443` exercises tenders, which have a separate filter.
  Read the selection against D-179. The current predicates implement those distinctions.
- **Effort:** small, using the existing client fixture and direct calls to `Observe`.

### 7. [dry] [medium] Three project views repeat the same stock copy and issue ordering

**Fixed 2026-12-20.**

- **Where:** `source/game/query/src/Query.cpp:230`, `:240` and `:250` (`Observe`) and
  `source/game/company/src/Ports.h:65` (`InIssuedOrder`).
- **Now:** Extractions, colonies and expeditions each copy the identity, component and optional
  stock, then parse the issued numbers again at each sort comparison. Company already orders
  those same entities by parsing each ID once. The two modules must keep the order in step.
- **Better:** Move the existing issued-order traversal into world beside `IssuedNumber`. Use it
  in one private query helper that appends the three kinds of project view in order. Keep the
  port's credit redaction and freight's actor filter separate. Check IDs 2 and 10 in reverse
  creation order with and without stock.
- **Checked:** Searched both source trees for `IssuedNumber` and `InIssuedOrder`. The company
  callers are `source/game/company/src/Concessions.cpp:157`, `:614`, `:663` and
  `source/game/company/src/Expeditions.cpp:763`. Freight at `Query.cpp:286` sorts only selected
  rows, so ordering its entire registry first would do extra work.
- **Effort:** medium, across world, company, query and ordering tests.

## Looked at and sound

The locked Clang Debug build passed. CTest ran only `query` with `-j 24` and passed in 0.36 seconds.
The suite checks the state hash, copy lifetime after unloading and private bought reports.

The four earlier fixes are present. Pricing counts governed regions once, holdings use
`World::Find`, and the travel and remote tests cover fine visibility and the archive fields.
The guide's Queries section distinguishes the observed step from the server's delivery cadence.
