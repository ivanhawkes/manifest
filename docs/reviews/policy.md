# Review: policy

Reviewed at `40a81d22`, 2026-12-21, by Astra 6.3 at medium effort.

The executor has good coverage of pauses, partial sales and replay. Fix the pulse carrier's fuel
accounting first. A profitable delivery can leave its job waiting for a price that covers a hundred
times the fuel it burnt.

## Findings

### 3. [bug] [high] A pulse carrier charges its lot for 100 fuel units per unit burnt

**Fixed 2026-12-20.**

- **Where:** `source/game/policy/src/Policy.cpp:518` (`Priced`) and `:1877` (`Decide`).
- **Now:** The estimate divides pellet kilograms by kilograms per unit. On arrival the job multiplies
  kilograms directly by the last price per unit. Once the company has bought pulse units, burning
  one adds 100 units' worth to the sale floor. The job can reject a paying bid and wait until it
  cuts its losses.
- **Better:** Share the conversion between estimation and arrival. Keep the accumulated burn in
  kilograms and convert it just before pricing. Fly a carrier with a known last price and check
  the charge before sale, including a save and reload in transit.
- **Checked:** Traced the burn at `source/game/travel/src/Travel.cpp:726` and the price at
  `source/game/trade/src/Trade.cpp:971`. The packed 800 kg per cubic metre and eight units in
  `data/trade-items/fuels.yaml:80` give 100 kg each under `source/game/content/src/Content.cpp:2315`.
  `source/game/policy/tests/PolicyTests.cpp:1117` checks fuel sold by the kilogram.
- **Effort:** Small. Policy pricing and a carrier regression case.

### 4. [bug] [high] A job can win a tender it cannot fund even at unchanged asks

**Fixed 2026-12-20.**

- **Where:** `source/game/policy/src/Policy.cpp:1405` (`SupplyOf`), `:1484` (`BidOnTender`),
  `:1529` (`TakeContract`) and `:1765` (`BuyOwed`).
- **Now:** The job budgets the sum of expected fills. Trade reserves every tote at the deepest
  ask before filling any. With one tote at 100 credits and one at 200, the local purchase costs
  302 including fees but needs 402 to place. With 350 credits, no influence and a bid of 302,
  the company can post the 31-credit bond. Its remaining 319 passes the job's check every turn.
  Trade refuses the order each time and the company risks forfeiting the bond.
- **Better:** Keep expected cost for ranking and bid pricing. Track the cash needed at the source
  separately, using `Trade::PerTote` at the walked limit. Check both the reservation and the cost
  of completing the route when selecting a source. Recheck live asks before ordering and buy a
  smaller affordable batch where possible. Report a refused order separately from an empty book.
- **Checked:** Compared the ordinary purchase at `Policy.cpp:924` with `PerTote` and `Post` in
  `source/game/trade/src/Trade.cpp:566,821` and the bond debit in
  `source/game/procurement/src/Procurement.cpp:643`. Calculated with the shipped 40 basis points
  and 10% bond in `data/tuning/balance.yaml:371,576`. Test at 401 and 402 after the bond.
- **Effort:** Medium. Supply selection, purchase handling and tender tests.

### 5. [bug] [medium] A job prices the flight to a tender's own market as laden

**Fixed 2026-12-20.**

- **Where:** `source/game/policy/src/Policy.cpp:1392` (`SupplyOf`), `:308,317` (`Legs`) and
  `:503` (`Priced`).
- **Now:** When the cheapest asks are at the delivery venue, a ship elsewhere flies there empty
  of the tender goods, buys them and delivers locally. Passing an empty source marks the flight
  as laden. The estimate includes the future purchase in the burn and can reject a reachable
  contract or raise the bid above budget.
- **Better:** Pass zero additional tonnes to both thrust selection and final pricing when source
  and delivery venue coincide. Keep the actual cargo aboard in both calculations.
- **Checked:** Traced the local delivery branch in `BuyOwed` at `Policy.cpp:1779`. The copper
  case at `source/game/policy/tests/PolicyTests.cpp:1593` starts docked there, so it has no flight
  to price. Start one venue away with fuel for the approach alone and check the bid and delivery.
- **Effort:** Small. One supply calculation and a contract test.

### 6. [bug] [medium] A fixed thrust can hide a profitable load that fits the tanks

**Fixed 2026-12-20.**

- **Where:** `source/game/policy/src/Policy.cpp:891,916` (`Estimate`) and `:1205` (`ChooseTrade`).
- **Now:** The counts tried cover price levels, hold space and cash. Fuel only vetoes a count.
  With one level of ten totes on each side, ample funds and ten spaces, every positive candidate
  reduces to ten. If the ship can fly six and those six pay, it still reports no trade. The
  player's half share cannot help because it is applied only after a feasible count wins.
- **Better:** When the empty trip is possible and the maximum load fails, find the largest
  fuelled count at that thrust by halving the range. Include that boundary when testing counts,
  then apply the usual lot share. Test both full and half shares with a single price level.
- **Checked:** Traced the counts through the fuel check and the share calculation. The search at
  `Policy.cpp:1207` varies thrust only when the owner left it open. The dry-tank test at
  `source/game/policy/tests/PolicyTests.cpp:1249` checks a slower burn and a full-thrust refusal.
- **Effort:** Small. The estimate shared by planning and buying, plus a focused test.

## Looked at and sound

The clang-debug build and CTest selection `^policy$` passed under `heavy.sh` with 24 CTest jobs
(1/1, 15.15 s). The findings follow from source and arithmetic. No new scenarios were run.

Both previous fixes are present. `Purchase` explains the next day's retry and `Priced` documents
when cargo mass is already aboard. The suite checks that opening the last tote leaves a loadable
save, that partial sales share the allowance and that fast-forward matches stepping across seizure
and contract delivery. The separate bond rounding issue is recorded in `procurement.md` finding 3.
