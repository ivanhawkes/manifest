# Review: trade

Reviewed at `40a81d22`, 2026-12-20, by Astra 6.3 at medium effort.

Settlement stages its writes carefully, and the tests cover conservation and replay well. The most
important change is to stop a recipe buying against the same output bids more than once while another
batch is still running.

## Findings

### 8. [bug] [high] Successive purchases for one batch can spend the same expected sale twice

**Fixed 2026-12-20.**

- **Where:** `source/game/trade/src/Trade.cpp:2127` (`Bought`), `:2188` (`Supply`) and `:1722` (`Start`).
- **Now:** While a batch runs, the employer can buy inputs for fewer runs of the next batch, then
  top it up next turn. Each check charges only the missing inputs against the entire proposed output.
  Suppose two runs pay 10 credits each in wages, the two input totes cost 40 and 60 including fees,
  and bids cover just one run's output for 100 net. Two runs cost 120, so the first turn buys one.
  Next turn the same bids cover 60 plus 20 because the first tote is now held. The employer has
  committed to the very loss it refused a turn earlier, even with unchanged output bids.
- **Better:** Once the employer buys for a smaller batch, keep that run count until it starts.
  Alternatively, value extra runs only at what bids beyond the held runs' output would pay. Test two
  buying turns during a long batch, then deepen the bids and check when further spending is allowed.
- **Checked:** Traced the missing quantity at `:2143`, the full output walk at `:2166` and the check
  at `:2171` by hand. `source/game/trade/tests/EconomyTests.cpp:620` confirms advance buying.
  `docs/economy.md:127` promises that a sale covers the batch's purchases. No new case was run.
- **Effort:** medium, in recipe buying and hosted tests. A saved batch choice would also touch world state.

### 9. [bug] [medium] Food on the broker's shelves can count as missing from the market

**Fixed 2026-12-20.**

- **Where:** `source/game/trade/src/Trade.cpp:2497` (`Households`), `:1527` (`Available`), `:816` (`Post`).
- **Now:** Variety counts only unreserved stock. Posting the last four totes of a staple as four
  one-tote asks leaves zero available. Households can buy every tote, yet the staple contributes
  nothing to happiness. Conversely, stock left behind after buyers take every ask still scores.
- **Better:** Count each staple with a live broker ask once, before households buy, as described in
  `docs/economy.md:255`. Test both a fully listed stock and an exhausted ladder with stock in reserve.
- **Checked:** Traced `Asks` at `:1342` through reservation and `Contentment` in
  `source/game/trade/src/Economy.cpp:180`. The eight staples share 20 points
  (`data/tuning/balance.yaml:68`, `:162`). The scoring test supplies the variety fraction directly.
- **Effort:** small, in household shopping and the economy suite.

### 10. [bug] [medium] An expired ask can lower the ceiling on a governor's tender

**Fixed 2026-12-20.**

- **Where:** `source/game/trade/src/Trade.cpp:3350` (`PriceForTender`), `:3436` (`MakePricer`) and
  `source/game/procurement/src/Procurement.cpp:973` (`Publishes`).
- **Now:** A governor publishing on the step a cheap ask expires can get `InvalidPrice` for a budget
  within the cap at the next live ask. The command runs before expiry. Pricing still takes the cheap
  ask even though a buyer in that same step cannot take it. The AI issuer runs after the sweep.
- **Better:** Pass the current step through tender pricing and relief selection. Share the matcher's
  live-order check. Test the expiry step before the sweep with a dearer ask and with none left.
- **Checked:** Compared `Post` at `:847` with `:3359` and the phase order in `docs/architecture.md:159`.
  `source/game/trade/tests/TradeTests.cpp:440` exercises that boundary for matching alone.
- **Effort:** small, inside trade and its tests. The public pricer already receives the world.

### 11. [tests] [medium] The smaller-batch test plans only one run to begin with

**Fixed 2026-12-20.**

- **Where:** `source/game/trade/tests/EconomyTests.cpp:676` (smaller recipe batch), `:85` (`OneBatch`)
  and `source/game/trade/src/Trade.cpp:1571` (`Planned`).
- **Now:** The test passes even if `Supply` never tries a smaller batch. At 144 output totes a day,
  1,200 seconds gives two totes. Dividing by 40 totes per run gives 0.05 runs, rounded to zero
  and raised to the minimum of one. The expected 40 totes are already the full plan.
- **Better:** Set the batch to 48,000 seconds. First prove that two cheap inputs and deep bids start
  80 totes. Then offer only one input with the same bids and require 40, retaining the replay check.
- **Checked:** Recalculated from the fixture and its asserted 24,000 seconds per run at `:698`.
  The current case passed in the trade suite.
- **Effort:** small, confined to the economy tests.

### 12. [dry] [medium] Stepping and fast-forward decide separately whether a batch can start

**Fixed 2026-12-20.**

- **Where:** `source/game/trade/src/Trade.cpp:1722` (`Start`) and `:2932` (`EconomyNext`).
- **Now:** Both assemble the checks for unlocks, facilities, population, unsold stock, input runs,
  wages and funds. A new restriction missed in one place can wake every quiet step unnecessarily.
  A relaxation missed in the forecast can skip a real start and change the saved world.
- **Better:** Extract one read-only decision returning the funded batch or none. Supply the population,
  balance and holding lookup from the staged ledger during production and the registry during forecasting.
  Leave consumption, payment and events in `Start`.
- **Checked:** Compared both callers of `Startable` in trade. The recipe and glut cases compare stepped
  and forwarded worlds. The settler floor case at `source/game/trade/tests/EconomyTests.cpp:1490` only steps.
- **Effort:** medium, in production and the replay cases.

## Looked at and sound

- The locked `clang-debug` build passed. Locked CTest with `-j 24 -R '^trade$'` passed in 34.76 seconds,
  with 71 cases and 27,215 assertions.
- Verified the seven earlier fixes, including live book walks, immediate refunds, venue admission,
  indexed reports, shared rules and shopping during shortages.
- Checked maker price and time priority, escrow and fees, consignment withdrawal, and save continuation
  through expiry, bought report retirement and strikes.

## A second review, by Astra 6.3 at high effort

Made for the review-model evaluation without sight of the findings above: Astra 6.3 at high effort reviewed
`40a81d22` on 2026-12-21.

The matcher, recipe buyers and households now agree on which orders can fill and what they cost.
The most important remaining fix is to retire paid reports in the same order during fast-forward
as during ordinary play. A valid zero base price can also stop the simulation on its first turn.

### 13. [bug] [high] Fast-forwarding past two report expiries changes the state hash

**Fixed 2026-12-21.** Not reached with the shipped report delays, where no market turn's skip outdates two
companies' reports at different steps; the test shortens them, as the review did.

- **Where:** `source/game/trade/src/Trade.cpp:3035-3068` (`Observe`) and `:3241-3248` (`Register`),
  `source/game/world/src/Markets.cpp:228-249` (`DropBought`) and `source/game/world/src/World.cpp:63`
  (registration of `BoughtReports`).
- **Now:** A skip publishes every venue due in the interval before dropping any bought reports.
  Ordinary steps drop them after each publication step. EnTT fills a removed component's slot with
  the last component. With holders A, B, C, D in packed order, losing A then B leaves D, C.
  Dropping both together visits B before A and leaves C, D. Jettison saves that order, so the
  same commands and elapsed time can give different saves and hashes (D-002).
- **Better:** Visit due publications in step order, grouping venues due together. Call `DropBought`
  after each such group, preserving the first step's check for newly bought reports. Skip the
  intervening quiet steps. Compare stepped, split and single jumps while two holders still remain.
- **Checked:** In GDB I extended the case at `source/game/trade/tests/TradeTests.cpp:1346-1367`
  in memory. With delays of 300 and 900 seconds, four companies bought reports for Vingolf,
  Thingvellir, Breidablik and Kaupangr in that order. The fourth also bought Breidablik's report.
  Two copies of the save had the same hash at step
  900. At 955, stepping and jumping via 925 both gave `16363452036668768880`. Jumping straight
  from 900 gave `3802194272843676094`. The existing test has one holder and checks after expiry.
  See the SDK's `source/engine/sim/include/jettison/sim/SimWorld.h:35-37` on saved order and
  EnTT's `src/entt/entity/sparse_set.hpp:243-254` (`swap_and_pop`).
- **Effort:** medium, in observation scheduling and the hosted save test.

### 14. [bug] [high] A valid zero base price on an optional good aborts the first household turn

**Fixed 2026-12-21.**

- **Where:** `source/game/trade/src/Trade.cpp:260-285` (`MakeRules`), `:1320-1326` (`GoodAt`),
  `:2308-2317` (`WantedPrices`), `:2360` (`Wanting`) and `:2385` (`Furnish`).
- **Now:** Zero is a valid base price for goods without a broker quote (`docs/pricing.md:102`).
  A region's optional demand still puts such a good in `wanted`. `GoodAt` returns null for it,
  and `WantedPrices` fails a fatal check before the households can buy anything optional.
- **Better:** Once native prices are known, keep only priced rows in the household shopping list.
  Filter the rows themselves so each price still belongs to the row consumed at `:2398-2404`.
  Leave company orders on listed goods alone. Test an unpriced row alongside a priced one through
  shopping and the governor's daily decision.
- **Checked:** `source/game/content/src/Content.cpp:249` uses `IsValidBasePrice` in
  `source/game/types/src/Pricing.cpp:42-45`, which accepted `"0"` in GDB. In the hosted case at
  `source/game/trade/tests/EconomyTests.cpp:822-826` I changed only glassware's base price from
  30 to 0 in memory before registration. The demand at `data/scenarios/trading.yaml:212` reached
  the fatal check at `Trade.cpp:2314` through `Furnish`.
- **Effort:** small, in rule construction and the hosted household test.

### 15. [bug] [medium] The variety score overlooks staples the broker has put on sale

**The same as 9, fixed 2026-12-20.**

- **Where:** `source/game/trade/src/Trade.cpp:2497-2503` (`Households`), `:1521-1527` (`Available`)
  and `:810-817` (`Post`).
- **Now:** Variety awards up to 20 happiness points for staples on sale (D-142,
  `docs/economy.md:255`, `data/tuning/balance.yaml:153-163`). Posting asks moves those totes from
  available to reserved. The score counts only available totes. It drops a staple when the broker
  offers all of it and can still count it when buyers have taken every ask but spare stock remains.
- **Better:** At this point the expiry sweep has run. Count each staple for which the broker has
  totes reserved for sale. Cover both the last tote on offer and an empty ladder awaiting requote.
- **Checked:** In GDB I set just the initial rice stock at Kaupangr to one tote in
  `source/game/trade/tests/EconomyTests.cpp:822`. The broker offered that tote. At the first
  turn `Trade.cpp:2505` had variety 0.875 for eight staples on sale, losing 2.5 points.
- **Effort:** small, confined to the household score and its test.

### 16. [bug] [medium] Basic income uses target prices even when the venue offers cheaper essentials

**Open: whether basic income should be judged at the venue's live asks is a design question, left for the user.**

- **Where:** `source/game/trade/src/Trade.cpp:2334-2349` (`EssentialsCost`), `:2356-2370` (`Wanting`),
  `:2686-2694` (`Steer`) and `:2070-2075` (`MarkedUp`).
- **Now:** D-175 measures the pooled funds against a day's essentials at the venue's asks.
  `MarkedUp` calculates the broker's first ask at target stock. It sees neither today's stock nor
  company offers. With low work, ample treasury and no optional demand, funds between a cheaper
  day's supply and that reference price trigger an unnecessary rise. Dearer asks can hide a shortfall.
- **Better:** Share the live ask selection in `Buy` at `:2245-2256` across each need's substitutes.
  Price the quantity on offer up to a day's requirement. Treat missing supply separately so the
  governor can tell when more credits would help (`docs/economy.md:340-346`).
- **Checked:** Traced the decision through `SteeredIncome` in `source/game/trade/src/Economy.cpp:112-120`.
  The funded cases at `source/game/trade/tests/EconomyTests.cpp:1303-1347` use zero or 100 million
  household credits. Hold funds between the two costs and vary just the price of an ask covering
  the day's requirement to catch this.
- **Effort:** medium, sharing the household quote calculation and extending the governor case.

### 17. [bug] [medium] Governors hold the minimum wage when gains remain but wages have fallen to zero

**Fixed 2026-12-21.**

- **Where:** `source/game/trade/src/Economy.cpp:124-134` (`SteeredMinimumWage`) and
  `source/game/trade/src/Trade.cpp:2667-2669` (`Steer`), `:2717-2720` (`Strike`).
- **Now:** D-181 calls for a cut when the employer pays nobody. Zero wages prevent a rise, but
  any positive gain prevents the cut. An employer can still sell old stock (`Sell` at `:2064`)
  while the daily halving reduces recent wages to zero. The wage floor can then keep work stalled.
- **Better:** Lower the minimum by one step whenever recent wages are zero, retaining the normal
  wage as the floor. Test positive gains with no wages both above and at that floor.
- **Checked:** In GDB the shipped rule returned 11,000 basis points for a minimum of 11,000,
  happiness 20, gains 100 and wages zero. D-181 gives 10,900. The no-pay case at
  `source/game/trade/tests/EconomyTests.cpp:1698-1702` also zeros the gains.
- **Effort:** small, in the steering function and its table of cases.

### 18. [bug] [medium] An expired ask can still set the budget limit for a tender

**The same as 10, fixed 2026-12-20.**

- **Where:** `source/game/trade/src/Trade.cpp:3350-3361` (`PriceForTender`) and `:3435-3436`
  (`MakePricer`), `source/game/procurement/src/Procurement.cpp:972-981` (`Publishes`).
- **Now:** Commands run before the expiry sweep. On the expiry step a sell remains indexed but
  cannot fill. The tender pricer takes it anyway. A cheap expired ask can make a governor's
  otherwise valid budget fail with `InvalidPrice`. A dear last ask can inflate the cap instead.
- **Better:** Pass the world's current step to the pricer. Share the live-order check used in
  `Post` at `:847`, `Makers` at `:999` and `Capture` in `source/game/world/src/Markets.cpp:111`.
  Test the expiry step with a dearer live ask and again with only the native price left.
- **Checked:** `source/game/trade/tests/TradeTests.cpp:440-448` confirms the command timing.
  In GDB I moved the clock in the tender case at `:1434` to step 86,402 before the sweep.
  Both asks had reached expiry. The pricer still chose 90 credits over the native 58.931104.
- **Effort:** small, in the order predicate, tender pricer and tests.

### 19. [bug] [medium] Daily consignment fees leave no entry in the activity log

**Fixed 2026-12-21.**

- **Where:** `source/game/trade/src/Trade.cpp:2828-2852` (`Storage`) and
  `source/game/host/src/ActivityLog.cpp:48-71` (`ActivityLog::Add`).
- **Now:** Each paid listing debits its company and credits the venue without emitting an activity.
  The server log therefore omits a recurring company charge required by D-134. The balances
  conserve credits, but a developer following a company's spending cannot account for the debit.
- **Better:** Stage one activity per paid listing in placement order and emit it after the ledger
  commits. Include the company, venue, item, remaining totes and negative credits. Record the event
  in `docs/persistence.md:314` alongside the report charge.
- **Checked:** Traced the transfer to commit and compared the report debit at `Trade.cpp:1204-1207`.
  `source/game/trade/tests/TradeTests.cpp:509-552` checks balances through a partial sale. Check
  the corresponding charges there and their absence on unpaid withdrawal at `:578`.
- **Effort:** small, in storage, the activity log reference and the consignment tests.

### Looked at and sound (second review)

The locked `clang-debug` build passed. CTest ran just `trade` with 24 jobs. All 71 cases and
27,215 assertions passed. The GDB checks above used the same executable with in-memory changes.

All seven previous fixes are present. Recipe purchases check depth, wages and the sale floor.
Households compare live asks across substitutes. Immediate orders can fill against a full book,
and companies cannot list a pair absent from the venue. Report capture uses the book index with
a fallback after load. Rules are shared per world. The optional shopping rule agrees with D-142.

## Found by Sol 6.2 at high effort

Two findings of Sol 6.2's review of `40a81d22` at high effort, for the review-model evaluation, that
neither Astra run made; each confirmed by reading the code, not by a run. The lines below are at
`2f58d181`, on which both were fixed on 2026-12-21.

### 20. [bug] [medium] An optional purchase spends past each class's tenth of its funds a day

**Fixed 2026-12-21.** A whole tote dearer than the classes may spend together in a day, each within
its tenth, now stays on the shelf: in the trading fixtures Phestos Deeps no longer buys supplements,
a tote of them costing more than the 1,007 credits a turn its classes may spend, and Phestos Highlands
buys its first an hour later. The trading fixture's two pins moved for those alone.

**Then, 2026-12-22, the user's choice:** that fix held a tenth of a class's funds a turn, not a day, and
left a tote dearer than it on the shelf for good, so a poor region never bought furs. The allowance now
comes a turn's share of the day at a time, and a class saves what it does not spend, up to
`happiness.saveDays` of it, starting with them saved; a dear tote waits for the savings.

- **Where:** `source/game/trade/src/Trade.cpp:2321-2324` (`Buy`), `:2462` (`Furnish`'s
  `PayTogether`) and the `consume` lambda in `Households`.
- **Now:** `Buy` buys whole totes within the whole household account. `Furnish` then charges
  what was spent to the classes by what each asked for, and `PayTogether` takes from the others
  what a class cannot pay. One turn can so spend far past each class's tenth of its funds a day
  (`docs/economy.md`, "each spends up to a tenth of its funds a day") and empty the account the
  next turn's essentials draw on.
- **Better:** Give `Buy` the most it may spend: what the classes together may, charged by what each
  asked for, so none pays past its tenth. Test a poor region whose totes cost more than that.
- **Checked:** Read; the test, a region of 10,000 credits with no wages and no needs, spent 2,114
  at its first turn, its classes 18% of their funds each.
- **Effort:** small, in `Buy`, `Furnish` and the hosted household test.

### 21. [bug] [medium] A tender's escrow lets an AI governor's basic income draw on its reserve

**Fixed 2026-12-21.** No fixture's pin moved.

- **Where:** `source/game/trade/src/Trade.cpp:2528-2539` (`Households`) and `:2763-2779` (`Steer`).
- **Now:** `Steer` sets the basic income from what the treasury holds over the reserve as the day
  ends, but each turn pays it as far as the whole treasury goes. A tender's escrow taken between two
  steering decisions leaves no spare, and the payment then comes out of the reserve, against D-175,
  until the next day's end, about a day's payment at most.
- **Better:** Cap an AI governor's payment at what the treasury holds over its reserve, as `Steer`
  reckons it. Leave a governor a player directs paying from the whole treasury. Test a treasury a
  few credits over the reserve.
- **Checked:** Read; the test, a treasury 3 credits over a thousand people's reserve, paid 10.
- **Effort:** small, in the household turn and its hosted test.
