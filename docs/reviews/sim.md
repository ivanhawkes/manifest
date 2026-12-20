# Review: sim

Reviewed at `40a81d22`, 2026-12-20, by Sol 6.2 at high effort.

Seeded generation and the replay tests give the sandbox a reproducible starting point. The default
economy runs out of buyers despite having goods to ship. The most worthwhile change is to account
for the credits that disappear when a shipment settles.

## Findings

### 5. [bug] [high] Settlement drains the default sandbox of buying power

**Fixed 2026-12-20.** Settlement loses no credit now. The default run trades for about 50 ticks
instead of one, then stops, with nearly every credit in a world that never buys: an income to spend
them back would be a new rule, and [the sandbox](../sandbox.md) records the limit.

- **Where:** `source/game/sim/src/Simulation.cpp:219` (`PlanRoutes`), `:699` and `:725`
  (`AdvanceTick`), and `source/tools/console/ManifestConsole.cpp:1119` (`CommandPlan`).
- **Now:** Settlement debits the buyer at its local price and pays the seller at its lower local
  price. The entire difference leaves the economy. The console shows this difference as freight
  and merchant profit, but neither has an account. Production and consumption move goods only.
  The default run loses 97% of its treasury in the first tick. By tick 101 every listed shipment
  costs more than its buyer holds, and the next 100 ticks leave every treasury unchanged.
- **Better:** Decide where the spread goes. For a sandbox that trades directly between worlds,
  settle at one price between the two quotes, round the whole shipment once, and transfer that
  amount between the two treasuries. Keep the local quotes for ranking and show the amount the
  buyer must fund. If freight is meant to remove credits, account for it explicitly and decide
  how spending power returns. Test the ledger on one shipment and repeat the shipped-seed run.
- **Checked:** Ran `generate`, `tick 1`, then two runs of `tick 100` in the terminal console on
  the shipped Debug pack. The combined treasury went from 227,018 to 6,337, then to 2,515 and
  stayed there. Compared all 83 routes from `plan 100` at tick 101 with `list`. Even the closest
  buyer was over two credits short. The shipped-data test at `source/test/DataTests.cpp:1010`
  checks for any treasury change from tick 1 to 101, so it passes as the remaining credits drain.
- **Effort:** medium, in settlement, plan output and the sandbox's replay and shipped-data tests.

### 6. [simplify] [medium] The sandbox works out the same market every tick

**Fixed 2026-12-20.**

- **Where:** `source/game/sim/src/Simulation.cpp:155` (`PlanRoutes`), `:548` to `:609`
  (price queries), `:688` (`AdvanceTick`) and `:736` (`GetPriceIndex`).
- **Now:** Generation fixes each world's production and demand for the run. Each tick still
  scans every world for each good to find the same trading partners, sum the same rates and
  price the same balances. Price queries do their own sums, including a second pair of scans
  when working out a local price. The tick changes stocks and treasuries, which are the parts
  the planner needs to read again.
- **Better:** Build a per-good market record once on successful generation, with the totals,
  market price and main trading partners' indices and quotes. Use it for the price queries
  and route planning. Keep stock caps and current affordability checks in the tick, and
  preserve the summation order and decimal rounding points. This can use the validated
  decimal price proposed in finding 5 of the [types review](types.md).
- **Checked:** Followed every write to production and demand through generation and ticks.
  The replay pins the same raw prices before and after 100 ticks
  (`source/game/sim/tests/SimulationTests.cpp:769`). Two Debug `tick 100` commands after
  `generate 500 9` took 4.0 and 4.1 seconds, including stock updates and console output.
- **Effort:** medium, in generation, queries and the fixtures that currently set rates through
  const getters.

### 7. [structure] [medium] The simulation owns the console's reports

**Fixed 2026-12-20.**

- **Where:** `source/game/sim/src/Simulation.cpp:255` (`FormatNumber`), `:757` (`StatusLine`)
  and `:787` (`DescribeCivilisation`). The console reaches them in
  `source/tools/console/ManifestConsole.cpp:914`, `:1022` and `:1127`.
- **Now:** The simulation chooses the console's wording, formats numbers and ranks the goods
  shown by `show`. The console already formats `list`, `prices` and `plan`, and `show` looks
  up the same world twice to give a console error for a missing name. The sim suite checks
  report text alongside the rules that move goods and credits.
- **Better:** Put the report formatting with the other sandbox commands in the console. Have
  `show` format the world it already found. Read the model's tick, worlds and price index for
  status. Keep the command output checks in the console suite and check the economy as values
  in the sim and data suites.
- **Checked:** Searched both source trees for `StatusLine`, `DescribeCivilisation`, `FormatNumber`
  and the public sim header. The sim formatters' production callers are all in the console.
  Its quoted-name test already checks the `show` success and missing-name paths
  (`source/tools/console/tests/ManifestConsoleTests.cpp:98`).
- **Effort:** small, in sim, console and the tests that read the report strings.

## Looked at and sound

- The locked `clang-debug` build and `sim` suite passed with CTest at 24 jobs. The suite passed
  all 19 cases and 987 assertions, including the seeded state and raw price pins.
- The tick scans beyond unaffordable routes, ranks each good with one pass over the worlds and
  settles by index. The case with 26 unaffordable routes above an affordable one passed.
- The shared pricing unit derives the base-price bound. The sim suite checks that a refused
  regeneration preserves the running state and that a refused settlement leaves both stocks
  and treasuries alone.
- Generated name collisions gain the world's ID, and the folded-name test looks up every
  printed name in its run. The age gate still permits older and timeless goods.
