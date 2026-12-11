# Review: trade

Reviewed at `6b08c8d`, 2026-12-12, by Sol at high effort.

The core matcher settles at the maker's price and stages changes before committing them. The regional
economy is less reliable because it makes buying decisions from the broker's stock curve. The most
valuable change is to use the executable book for those decisions, with its prices, quantities and fees.

## Findings

### 1. [bug] [high] Recipe buying assumes the entire batch trades at the first rung's price

- **Where:** `source/game/trade/src/Trade.cpp:1079` (`Quotes`), `:1644` (`Supply`), and
  `:1566` (the sale floor in `Sell`).
- **Now:** `Supply` prices every input tote at one calculated ask and every output tote at one
  calculated bid. It can commit input purchases even when the book has too few totes at those
  prices, or the output bids are below the employer's sale floor. In shipped `stargates`, the
  Thingvellir steel batch needs 37 iron totes. In the first turn its employer bids for all 37 at
  833.32 credits per tonne. Only 14 are offered at or below that price, and only 28 are offered
  at any price. The plan values all 74 output totes at 554.16 per tonne, a bid for just 19.
  Thin books therefore look profitable and can tie up the employer's funds in unfinished batches.
- **Better:** Walk the live input asks and the output bids the employer can actually hit. Use
  settlement's whole-credit costs and fees, the sale floor and the missing quantities. If inputs
  may be accumulated across turns, give that policy a spending limit based on the executable
  margin and track what has already been spent. Cover shallow input and output books in a hosted case.
- **Checked:** GDB captured the startup ladders and the first-turn bid in the shipped scenario.
  The traces are `build/reviews/modules/trade/recipe-quotes.log` and `first-turn.log` beside it.
  The recipe case at `source/game/trade/tests/EconomyTests.cpp:501` uses ample profitable depth.
- **Effort:** large, in recipe supply, the employer's sales and the shared book walk.
**Fixed 2026-12-12** (`Supply` walks the live asks for what each input lacks and the bids at or over
the sale floor (`SaleFloor`, shared with `Sell`) for the batch's output, in settlement's whole credits
and fees (`Makers`, `Walk`, which `BoughtNow` shares); it buys a batch's inputs all at once or none,
only when the asks supply all of them and their cost and the wages are no more than the output fetches
now, so inputs do not accumulate across turns and need no tracked spend. Tests: "A recipe's inputs are
bought together, only from the asks there now, as the bids there now pay", with shallow asks and
shallow bids. In `stargates` over two days, recipe batches under way fell from 4–6 to 2.)

### 2. [bug] [high] Households can go short while an affordable ask is on the book

- **Where:** `source/game/trade/src/Trade.cpp:1079` (`Quotes`), `:1708` (`Buy`) and `:1928`
  (`Households`).
- **Now:** `Buy` ranks substitutes and rules them in or out using the broker's calculated ask at
  its current stock. Earlier trades can move that stock while posted asks stand until requote.
  An exhausted broker is still assigned an ask by the curve. A player offering the missing good
  below the household's ceiling can therefore be ignored, and a dearer substitute can be bought
  first. The shortage then raises pressure and lowers health, despite stock offered within budget.
- **Better:** Keep the target-stock formula for the limit. Compare actual live asks across
  substitutes and take the cheapest eligible rung, using the same expiry and price-time rules
  as the matcher. Test a company offering medicine within the household's limit after the broker
  runs out, and two substitute staples whose posted prices rank differently from the curve's.
- **Checked:** In the shortage case at `source/game/trade/tests/EconomyTests.cpp:726`, GDB showed
  the empty Phestos broker's calculated ask at 80.059313 and the household ceiling at 32.023725.
  The filter would rule out a company ask at 30 before matching. The existing case has no company ask.
- **Effort:** medium, in household buying and the trade suite.
**Fixed 2026-12-12** (`Buy` gathers the asks resting among the substitutes (`Makers`, with the
matcher's expiry and price-time rules), each within its item's limit from the target-stock formula, and
takes them cheapest first across all the items; `Quotes` is gone. Test: "Households buy a need's goods
from the asks on the book, the cheapest first, whoever posts them": a company's medicine under the
limit with the broker empty, and barley offered under the broker's cheapest grain.)

### 3. [bug] [medium] Immediate economy trades can lose executable fills on a full book

- **Where:** `source/game/trade/src/Trade.cpp:844` (the remainder in `Post`), `:1551` (`Sell`),
  and `:1611` (`BuyTotes`).
- **Now:** Households and employers post a resting order and then cancel its remainder. If the
  taker's side has 64 resting orders, `Post` rejects the whole plan as `BookFull` even when the
  opposite side offered a partial fill. Both callers discard that result. The ordinary path
  also issues and destroys temporary orders, and `Sell` searches the global book twice for each
  producing region to find those orders.
- **Better:** Give the existing internal no-rest path a mode for immediate buys and sells. Return
  the filled quantity and the result, and release any unfilled reservation in the same ledger.
  Keep the refuelling activity and sales-volume rules separate from whether an order may rest.
- **Checked:** Traced the `BookFull` branch before `Ledger::Commit`. The full-book case at
  `source/game/trade/tests/TradeTests.cpp:476` fills a buy when the opposite side is full. It
  leaves the case of an immediate order with a remainder and a full own side untested.
- **Effort:** medium, in settlement, economy callers and trade tests.
**Fixed 2026-12-12** (`Post` takes a `Remainder`: `Returned` gives back an unfilled sell's totes or a buy's
escrow in the same ledger, so a full side refuses only a remainder that would rest, and it returns the
totes filled; `Stores` alone keeps the refuelling activity and sales-volume rules. `Sell` and
`BuyTotes` no longer issue, rest and cancel orders. Test: "An employer's sale takes what the bids do
though its side of the book is full, and keeps the rest".)

### 4. [bug] [medium] Companies can place orders the market reports can never show

- **Where:** `source/game/trade/src/Trade.cpp:952` (`Placed`) and `:2374` (`Capture`),
  `source/game/world/src/Markets.cpp:27` (`Capture`) and `:120` (`MarketsFor`).
- **Now:** Admission accepts any scenario item at any scenario venue. Reports seed their lines
  from the authored venue rows and ignore orders for other items. A company can rest a bid for
  tin at Kaupangr, yet even a player docked there cannot see that bid or sell into it from the
  graphical market, which builds its goods from the report. Waiting for publication makes no
  difference. This leaves an ordinary accepted order undiscoverable in D-133's market reports.
- **Better:** If companies can open a market in a new good, include those goods in live and
  delayed reports in a stable order and keep the delay rules. If venue rows define the only
  tradable pairs, use that check at admission and decide how to retire existing off-list orders.
- **Checked:** Read the item selection and market rows at `data/scenarios/trading.yaml:23` and
  `:195`, the missing native tin price test at `source/game/trade/tests/TradeTests.cpp:1008`
  and the graphical list and sell command at `source/apps/client/src/ClientModel.cpp:560`
  and `:791`. The command-to-report path was traced in source.
- **Effort:** medium, in trade admission or market reports, the client and their tests.
**Fixed 2026-12-12** (venue rows define the only tradable pairs: `Place` refuses `UnknownTarget` an item
the venue's market does not list, so every accepted order is one its reports show. No save migration:
an off-list order a save already rests fills, is cancelled or lapses within its day's life. Test: "A
refused order writes nothing a trade would", tin at Kaupangr.)

### 5. [speed] [medium] Each market report scans the world order book

- **Where:** `source/game/trade/src/Trade.cpp:56` (`Markets`), `:2337` (`Observe`) and
  `source/game/world/src/Markets.cpp:12` (`Capture`).
- **Now:** Matching and broker requotes use the venue-and-item index. The live and published
  reports both scan every order, then search the local lines for each match. In the generated
  `stargates` scenario a report of a venue with at most 34 market rows visits orders across
  669 rows at 24 venues. Docked queries and standing policies repeat this scan as they read.
- **Better:** Put the existing index with the world book's read interface, so capture can read
  just the venue's orders and both report paths share it. Rebuild the derived index on load
  before const reads, and keep the current authored line order and volume windows.
- **Checked:** Counted the generated scenario's market rows and traced the common capture path from
  `source/game/query/src/Query.cpp:94` and `source/game/policy/src/Policy.cpp:585`.
  The traversal is confirmed by inspection. L01 measured publication time for whole snapshots.
  This scan's share of that time is unmeasured.
- **Effort:** medium, in the world/trade boundary, restore and the report tests.
**Fixed 2026-12-12** (the venue-and-item index moved to the world module as `World::Books`, with
`BooksOf` and `Listing`, which trade's matching and requotes use; `World::Capture` reads only the
venue's lines from it, and every order only in a world just loaded whose book trade has not listed yet,
which the next trade does. Test: "A report reads one market's orders, and the same from a world just
loaded, its book not yet listed". Not timed.)

### 6. [structure] [medium] One hosted world builds the same trade and economy rules six times

- **Where:** `source/game/trade/src/Trade.cpp:253` (`MakeRules`), `:2418` (`MakeBuyer`),
  `:2428` (`Register`), `:2560` (`Quote`), `:2567` (`Stagger`), `:2591` (`Publish`),
  and `:2697` (`MakePricer`).
- **Now:** The host builds the full rule set for registration, refuelling, procurement, the first
  quote, its initial report and the staggered batches. Three full copies stay alive. A buyer
  needs the market and settlement rules but retains all production, needs and reporting data.
  Even a call to publish reports recomputes the production and price rules and rewrites the
  world's tote lookup. Ownership of this immutable scenario data is split among callbacks.
- **Better:** Construct the rules and install the tote lookup once per world. Use that state for
  start-up and system registration, and give buyers and tender pricing access to the parts they
  use. Tie the services to that world's content and identities, and keep compiled rules outside saves.
- **Checked:** Traced host setup at `source/game/host/src/Start.cpp:123`, the buyer at
  `source/game/company/src/Company.cpp:1593`, and the pricer at
  `source/game/procurement/src/Procurement.cpp:1138`. Searched `MakeRules` and the public
  trade entry points in both source trees and considered L16 and L50 in the open queue.
- **Effort:** medium, in trade rule ownership, host setup and the test fixtures that set up a world.
**Fixed 2026-12-12** (`RulesOf` makes the rules, and installs the tote lookup, once a world, kept in its
registry's context with the content and identities they came from and not saved; `Register`,
`MakeBuyer`, `MakePricer`, `Quote`, `Stagger` and `Publish` share that one copy, and a world just
loaded or another content makes them again. The public entry points keep their signatures, so host
setup and fixtures are unchanged; buyers and pricers hold the shared rules rather than slices of them.
Test: "A world's rules are made once for its content and identities, and afresh for another content".)

### 7. [docs] [medium] The economy documents still make essentials a prerequisite for shopping

- **Where:** `docs/economy.md:22` and `:208`, `docs/pricing.md:192`, `docs/glossary.md:396` and
  `:524`, `docs/decision-ledger.md:128` (D-102), and
  `source/game/trade/include/manifest/trade/Economy.h:12` (the economy system contract).
- **Now:** These passages say households buy optional goods only after meeting every need. L80
  changed that as part of D-142's happiness work, so a shortage can coexist with discretionary
  spending. The old rule still reads as current in the pricing and economy descriptions.
- **Better:** Mark that clause of D-102 superseded by L80/D-142. Explain that households handle
  essentials first and base optional buying on each class's remaining means.
- **Checked:** Read L80 at `docs/kanban/01-to-do/economy/p1-ft-l80-happiness-of-its-own.md:66`,
  the unconditional call to `Furnish` at `source/game/trade/src/Trade.cpp:1943` and the passing
  shortage case at `source/game/trade/tests/EconomyTests.cpp:726`, which checks that shops stay open.
- **Effort:** small, in the ledger, feature documents, glossary and public header contract.
**Fixed 2026-12-12** (D-102's status marks its optional-goods clause superseded by D-142 (L80); the
economy and pricing documents, the glossary's household and optional good, and `Economy.h`'s contract
say households buy optional goods after the essentials, met or not, as far as each class will spend.)

## Looked at and sound

- The locked `clang-debug` build passed. The locked `trade` CTest suite passed in 25.85 seconds
  with 49 cases and 15,816 assertions.
- The suite exercises maker price, price-time priority, fee and tote conservation, exact rounding,
  refusal without settlement, and refund on cancellation and expiry.
- An open order's save/load continuation covers the rebuilt matching index. Report tests cover
  the live, near and far boundaries and the hour/day volume windows. The economy tests compare
  stepped and fast-forwarded state through recipe starts, upkeep and the daily tax change.
