# Review: company

Reviewed at `40a81d22`, 2026-12-20, by Astra 6.3 at medium effort.

The company suites cover ordinary construction, trading charges and replay well. The largest gap is
what happens to unfinished business when a director leaves. Keep the corporation chosen at the start
of a build or bid so that completing it cannot stop the host.

## Findings

### 2. [bug] [high] Retiring a port builder or winning bidder can abort the host

**Fixed 2026-12-20.**

- **Where:** `source/game/company/src/Ports.cpp:162` (`Build`) and `:301` (`Award`),
  `source/game/policy/src/Policy.cpp:169` (`Retired`).
- **Now:** Delete a player's account while a supplied port is under construction or a winning,
  funded bid awaits the close. Retirement clears the director of every organisation but leaves
  the company, build and bid in place. Both handovers look up the corporation by the company's
  original principal. Neither can find it, so both hit a fatal `JETTISON_VERIFY`. This breaks
  D-148's continuation under AI control.
- **Better:** Save the corporation ID chosen by `CorporationFor` with the construction or bid.
  Check that it names a corporation on load and hand the port to that organisation even if its
  director has since left. Test retirement in both waiting periods, save and reload, then cross
  the deadline and check for one handover and a single security debit on award.
- **Checked:** Traced `RetireDeleted` in `source/game/remote/src/Server.cpp:607` through retirement
  and both lookups in `Ports.cpp:109`. The pinned SDK's `source/engine/core/src/Assert.cpp:78`
  calls `std::abort`. The existing port tests do not retire the principal between commands.
- **Effort:** Medium. Changes port commands, saved world records, load checks and integration tests.

### 3. [bug] [medium] A public port can pay out a docking fee before refunding a breached booking

**Fixed 2026-12-20.**

- **Where:** `source/game/company/src/Ports.cpp:354` (`Operate`) and `:693` (system order),
  `source/game/company/src/Company.cpp:1526` (`Berth`), `source/game/world/src/World.cpp:349` (`Close`).
- **Now:** A booked ship lands in the day's last hour when all life support connections are taken.
  Its docking fee goes into the venue account. At day end the operator or treasury takes the entire
  balance before the berth check. If this ship is first to be charged there and no fines replenish
  the account, the breach refunds none of that fee. The booking closes for good and the ordinary
  hourly charge still applies. D-158 promises the whole booking back (`docs/stations.md:261`).
- **Better:** Hold the docking fee apart until the first connection check, then release it to the
  venue or return it on breach. Keep the ordinary hourly charge separate. Compare the same arrival
  at midday and day end, checking the ship's company, venue, operator and next day's share.
- **Checked:** Traced `TakeDocking` and `BookingMade` in `source/game/travel/src/Travel.cpp:1246,1652`.
  Bifrost remains bookable when built by the region. Its ten connections serve twenty pads
  (`data/scenario-additions/stargates.yaml:795`, `data/docks/stations/highport.yaml:18`).
  `source/game/travel/tests/BookingTests.cpp:537` covers a breach without a public port payout.
- **Effort:** Medium. Crosses travel, booking settlement, saved balances and the port tests.

### 4. [bug] [medium] Buying a region leaves its government-run port under the old governor

**Fixed 2026-12-20.**

- **Where:** `source/game/company/src/Company.cpp:638` (`Bought`) and `:1328` (`FeesSet`),
  `source/game/company/src/Ports.cpp:207,248,285` (`BuildPublic`, `End`, `Award`).
- **Now:** Buy an AI-run region after its public port opens but before a company wins the tender.
  The purchase changes the governor and transfers the gates. The broker still names the old
  polity, so the new governor cannot set fees even though the region runs the port under D-164.
  A tender with no funded winner only moves the closing date, leaving this split indefinitely.
- **Better:** On purchase, update the site's broker when it has a public operation with no
  contracted company. Preserve accepted bookings, private ports and live contracts. Test a
  purchase during an empty tender and another during a contract that subsequently expires.
- **Checked:** Traced the broker write in `Ports.cpp:142` and the operator lookup in
  `source/game/query/src/Query.cpp:176`. `source/game/company/tests/PortTests.cpp:881,1282`
  cover public construction and AI initiation without this change of governor after opening.
- **Effort:** Small. Touches purchase handling, its declared access and port tests.

### 5. [bug] [medium] Retiring a colony's director puts its puppet government up for sale

**Fixed 2026-12-20.**

- **Where:** `source/game/company/src/Concessions.cpp:460,520` (`Settle`, `ColonySupplied`),
  `source/game/world/src/World.cpp:237` (`RegionPrice`), `source/game/company/src/Company.cpp:608` (`Bought`).
- **Now:** D-161 excludes puppets from sale. Retirement clears the polity's director, which is
  enough for the price calculation to offer the region. A purchase replaces the governor while
  the colony and its supply rights remain with the founding company.
- **Better:** Exclude a governor carrying `World::Puppet` in `RegionPrice`, as `GovernedBy` does
  for the homeworld count. After retirement, check that the colony has no quote and purchase
  returns `NotForSale`, while an ordinary retired polity can still be bought.
- **Checked:** Traced `source/game/policy/src/Policy.cpp:169,2077` from retirement to the NPC
  purchase rules. `source/game/company/tests/ConcessionTests.cpp:808` checks the price while
  the player still directs the puppet, when any player government would pass that test.
- **Effort:** Small. One shared world rule, a retirement test and a qualification in `docs/server.md:217`.

### 6. [dry] [medium] Port construction repeats the project delivery and completion checks

**Fixed 2026-12-20.**

- **Where:** `source/game/company/src/Ports.cpp:411,532` (`Advance`, `Delivered`) and
  `source/game/company/src/Concessions.cpp:708,738` (`Unload`, `AllIn`).
- **Now:** Both paths find each missing input, transfer it, remove empty lots and report the
  delivery. They already differ over the quantity to deduct. Ports discard the return from
  `AddTotes` and deduct the request, while the shared path deducts what stock accepted.
  Ports also repeat the test for whether every input is in stock.
- **Better:** Keep the port's venue and ownership checks, then call `Unload` with `port-goods`.
  Use `AllIn` at the current point in `Advance` so expiry still takes precedence. Check the
  exact cargo left after a partial delivery as well as the stock and event quantities.
- **Checked:** Compared both loops and the shared calls in `Concessions.cpp:268,502,536` and
  `source/game/company/src/Expeditions.cpp:275`. Both helpers are declared in
  `source/game/company/src/Ports.h:80`. No lost cargo was observed.
- **Effort:** Small. Local to port construction and its tests.

## Looked at and sound

The Clang Debug build and all 37 CTest shards of `company`, `company_expeditions` and
`company_stargates_ports` passed under `heavy.sh` with CTest at 24 jobs. The failure paths above
were traced in source, without new reproductions.

The former finding 1 is fixed. Both `Claimed` and `Applied` use `CompanyOf` in
`source/game/company/src/Company.cpp:436`. The replay hash and save round trips held.
Bid ties have a deterministic order, and the award skips bidders unable to fund the security.
