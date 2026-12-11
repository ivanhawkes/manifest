# Review: sim

Reviewed at `875b53b`, 2026-12-11, by Sol at high effort.

Seeded generation and the replay tests give the sandbox a reproducible starting point. Its default
economy stops shipping after the first tick because unaffordable routes fill the trade allowance.
Make the allowance count completed trades so a feasible shipment can get through.

## Findings

### 1. [bug] [high] Unaffordable routes halt trade in the default sandbox

- **Where:** `source/game/sim/src/Simulation.cpp:613` and `:630` (`PlanTrade`), and `:673`
  (`AdvanceTick`). The console reaches both in `source/tools/console/ManifestConsole.cpp:880` and
  `:918`.
- **Now:** The tick takes the 25 most profitable candidates before checking what the buyers can pay.
  Each unfilled route uses up one of those places. After the first tick in the default game, every
  route in the top 25 is unaffordable. At rank 28, Civ-07 can buy the offered cotton for about
  5,024 credits against its treasury of 5,515. Its route never gets a turn, contrary to the
  description of the 25 best affordable routes in `docs/sandbox.md:92`.
- **Better:** Walk the full ranked list in the tick and stop after 25 successful settlements or
  when the list runs out. Check against current treasuries as earlier routes spend or earn credits.
  Keep the result limit for the console's `plan` command. Test that an affordable lower-ranked sale
  moves stock and money when the highest-ranked candidates cannot settle.
- **Checked:** Ran `generate`, `tick 1`, then `tick 100` in the terminal console on the shipped pack.
  Compared `plan 100` with `list` at ticks 1 and 101. All eight treasuries stayed the same, and both
  lists of routes still offered the same affordable cotton shipment.
- **Effort:** small, in route selection, tick settlement and the sandbox replay tests.

**Fixed 2026-12-11** (`AdvanceTick` walks the whole ranking and stops after 25 settlements, checking each route against the treasuries as earlier ones leave them, while `PlanTrade` keeps its limit for `plan`; a sim test with 26 unaffordable routes above an affordable one, and the shipped default sandbox over 100 ticks after its first, both failed before).

### 2. [dry] [medium] The hosted price ceiling is kept in step by hand

- **Where:** `source/game/sim/src/Simulation.cpp:27` (`kMaxPriceFactor`) and `:416`
  (`IsValidBasePrice`), `source/game/trade/src/Trade.cpp:227` (`kLocalBias`), `:972`
  (`kCurveCeiling`), `:975` (`kHalfSpreadScale`), and `source/game/content/src/Content.cpp:1119`
  (spread validation).
- **Now:** The sandbox hard-codes 52 as the product of the shared scarcity ceiling and three
  hosted pricing limits. Trade owns the venue bias and curve, while content and trade separately
  spell out 20,000. Changing one factor can admit a base price whose ask silently hits the clamp
  in `Trade.cpp:990`. The old ceiling of 30 caused that failure for spreads content already
  accepted, as recorded in `docs/kanban/03-done/economy/p2-ft-l51-price-inflation.md:17`.
  Both hosted consumers include the entire sandbox interface to reach the shared price rules
  (`Content.cpp:242`, `Trade.cpp:266` and `:360`).
- **Better:** Put the shared price rules and bounds in a small Manifest pricing unit that content,
  trade and sim can each use. Derive the raw base-price ceiling from the same factors the price
  formulas consume, using exact basis points or integer ratios for the bound. Derive the accepted
  spread limit from the same scale used to quote the broker's spread. Preserve D-152's formulas
  and L51's accepted range.
- **Checked:** Read the validator, native price and broker quote paths through to their integer
  limits. The boundary test at `source/game/trade/tests/TradeTests.cpp:556` checks the present
  ceiling, and L51 records the old mismatch.
- **Effort:** medium, in sim, content and trade, their dependency edges and the existing price tests.

**Fixed 2026-12-11** (with `docs/reviews/types.md` finding 3: `types` gains `Pricing.h`, holding `BasePrice`, `IsValidBasePrice`, `MarketPrice` and the venue bias, curve ceiling and half-spread scale, and the base-price ceiling is their product taken as an exact integer ratio, equal to the old `Max() / 52`; content checks the spread against `kHalfSpreadScale`, and content and trade no longer depend on `sim`).

### 3. [bug] [medium] Two generated worlds can have the same lookup name

- **Where:** `source/game/sim/src/Simulation.cpp:160` (`BuildNameDeck`), `:287` (`Generate`) and
  `:127` (`FindCivilisationIndex`).
- **Now:** The deck can contain the same name in two pools. If the entries land on the same suffix,
  both worlds get the same display name, and `show` by name can only reach the first. The unit test
  at `source/game/sim/tests/SimulationTests.cpp:225` draws from pools with distinct prefixes, so it
  cannot catch this.
- **Better:** Assign names once in `Generate` and check each complete display name using the same
  ASCII folding as lookup. On a collision, append the world's unique ID. Preserve the shuffled
  draw and cover a collision with a test that looks up each printed name. This is the same change
  as finding 1 in `docs/reviews/universe.md`.
- **Checked:** With the shipped pack, `generate 500 9` followed by `show "Julius Iota"` showed
  Civ-50 from the Greek pool. `show Civ-60` showed a second Julius Iota from the Latin pool.
- **Effort:** small, in sandbox generation and its name lookup test.

**Fixed 2026-12-11** (with `docs/reviews/universe.md` finding 1: `Generate` keeps the names given so far, folded by `ToLowerAscii` as lookup folds them, and a repeat gains the world's id, `Julius Iota (Civ-60)`; a sim test with one folded name in both pools and the shipped pools at 500 worlds, seed 9, each look up every printed name).

### 4. [speed] [medium] Route pricing keeps repeating the same market scan

- **Where:** `source/game/sim/src/Simulation.cpp:450` (`GetSupply` and `GetDemand`), `:507`
  (`GetLocalPrice`), `:561` and `:590` (`PlanTrade`), and `:675` (`AdvanceTick`).
- **Now:** The planner already visits every world for a good to find its seller and buyer. For each
  candidate it then walks all worlds ten more times to get the same supply and demand for two local
  prices and freight. That also repeats the item lookup and base-price parse three times. Pricing
  and settlement look up the worlds again by folding their IDs and names.
- **Better:** Sum supply and demand in the existing scan, keeping the addition order for each sum.
  Work out the market price and average once for the good, and price the two worlds directly.
  Carry their indices through settlement and fill the public route's IDs for the console. Keep
  the market and local price quantisation points and the existing route order.
- **Checked:** Counted the calls from the three price lookups at `Simulation.cpp:590` to `:592`.
  A Debug console run of `generate 500 9` followed by `tick 10` took about 1.7 seconds for the
  command to return. That is an end-to-end timing, including stock updates and console output.
- **Effort:** medium, in the planner, its price and settlement paths, and the sandbox replay tests.

**Fixed 2026-12-11** (`PlanRoutes` sums each good's supply and demand in the scan that finds its seller and buyer, in the same order, prices the market once and the two worlds directly, and carries their indices to settlement; the sim replay pins hold unchanged, so the prices and route order are the same).

## Looked at and sound

- The locked `clang-debug` build and the `sim` CTest suite passed. The suite pins both the generated
  state and the hundred-tick replay, including fractional stocks and raw prices.
- Generation uses Jettison's pinned random draws. Its Fisher–Yates helper has one owner, as agreed in
  Jettison's DRY review. The age-gate test exercises both early and late worlds.
- The failed-regeneration test preserves the running world's state on a price refusal. The
  settlement overflow test checks that neither credits nor stock move on the refused route.
