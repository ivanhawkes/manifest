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
