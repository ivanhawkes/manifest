# Standing policies and NPC traders

A standing policy lets a ship trade on its own. Its owner sets a few limits once; from then on the
world runs the ship's job every step, whether the owner is connected or not: it picks a trade from
what the company knows, flies to the source, buys, flies to the destination and sells. The same
executor runs the world's own NPC traders, so a scenario can start with a market that moves
before any player does. Every action the job takes goes through the commands a player would send,
so it meets the same checks, pays the same fees and sees only the same market reports.

## Concepts

| Term | Meaning |
| --- | --- |
| [Standing policy](glossary.md#policy-standing) | `World::Policy` on a ship: whether its job runs, a profit target, a [loss allowance](glossary.md#loss-allowance), a fixed thrust or none, whether it works [tenders](glossary.md#tender), and whether it may [scout](#scouting). Set by the ship's owner with `Manifest.Policy.Set`. |
| [Job](glossary.md#job) | `World::Job` beside the policy: the job's phase, the trade it is making (item, source, destination), the [lot](glossary.md#lot) aboard and its accounting, and why it is blocked. Saved with the world. |
| [Standing route](#standing-routes) | `World::StandingRoute` on a ship: the stops its owner fixed for it, flown round and round in place of trades of the job's choosing. Set with `Manifest.Policy.SetRoute`. |
| Lot | The totes a job bought and carries, with what they cost (fills and fees, whole credits), the charges attributed to them since, and the allowance already spent on them. |
| Estimate | What a trade is expected to make, in whole credits: the walked bids' proceeds less the walked asks' outlay and the route's charges, all read from the owner's [market reports](glossary.md#report-market). |
| Floor | What a sale must recover: the lot's cost, its charges and the profit target, less what is left of the loss allowance. |
| [Policy script](#policy-scripts) | A mod's WebAssembly module that a policy may name to choose among the trades its job would take, by a few bounded facts of each. |
| Contract | A tender the job bid on and won ([D-101](decision-ledger.md#d-101)): it buys what the tender still owes, carries it to the tender's venue and delivers it. |
| [NPC trader](glossary.md#npc-trader) | A [principal](glossary.md#principal) and [company](glossary.md#company) the scenario authors, provisioned like a player and marked the world's own (`World::Principal::npc`); its ship runs a standing policy. |

A job decides from its owner's reports alone, never from a hidden book. A report is live while one
of the owner's ships is docked at its venue and stale otherwise; how reports are made is in
[trading](trading.md). A trade planned on a stale report is a lead, checked again on arrival.

## How it works

### Where it runs in the step

`manifest.policy` is a native system of the [step](glossary.md#step). It runs after
`manifest.brokers` and before Jettison's movement systems (`spatial` onwards), so a journey it
starts is flown that same step and a buy meets the brokers' fresh quotes. The full order is in
[the architecture](architecture.md). Each step it takes every ship whose policy is enabled, but for
one whose helm its player holds ([D-155](decision-ledger.md#d-155)), in
entity order, and lets its job make up to four decisions (`kMaxDecisions`): choosing can lead at
once to buying where the ship is docked, or a blocked job's retry to choosing.

Each action is a player's command run through `Command::Requests::Act`, as the ship's owner:
`Trade::Place` and `Trade::Cancel` for orders, `Company::Load` and `Company::Unload` for cargo,
`Travel::Travel` for journeys, and `Procurement::Bid` and `Procurement::Deliver` for contracts.
`Act` runs the handler with no admission, sequence or recording: a replay of the step sends the
same commands again, as it does for the brokers. Orders a job places record request 0, the world's
own, which is how it finds and cancels what is left of them ([the hosted world](world.md)).

### The job's phases

The diagram shows a job's phases and what moves it between them. With the policy's contracts on, a
contract's purchase and delivery go through the same ones.

```mermaid
stateDiagram-v2
    [*] --> Choosing: the first Set gives the ship a job
    Choosing --> Buying: trade chosen, docked at its source
    Choosing --> ToSource: trade chosen elsewhere
    Choosing --> ToDestination: lot aboard, destination chosen
    Choosing --> Selling: lot aboard, docked at its destination
    Choosing --> Blocked: nothing clears the target or floor
    ToSource --> Buying: docked at the source
    Buying --> ToDestination: bought and loaded
    Buying --> Choosing: live ask no longer pays
    ToDestination --> Selling: docked at the destination
    Selling --> Choosing: sold out, or part left aboard
    ToSource --> Blocked: journey failed
    ToDestination --> Blocked: journey failed
    Blocked --> Choosing: retry step
```

| Phase | What the job does |
| --- | --- |
| `Choosing` | Picks a trade, or with a lot aboard a destination for it, or a contract's next leg, once any journey under way has ended. |
| `ToSource`, `ToDestination` | Waits for the journey. As the ship docks, charges the life support and fuel used on the way to the lot. |
| `Buying` | Docked at the source: estimates again on the live report and buys. |
| `Selling` | Docked at the destination: sells the lot, or delivers it to its contract's tender. |
| `ToStop` | On a [standing route](#standing-routes): waits for the journey to its next stop. |
| `Scouting` | Waits for the journey to a market it goes [to see](#scouting). |
| `Blocked` | Keeps its cargo and waits for its retry step; `blockage` says why. |

A command that is refused, such as a journey the company cannot pay for or a load that does not
fit, blocks the job with `Refused`. A journey that fails blocks it with `JourneyFailed`; the ship
stays where it is with its cargo, and its journey's failure says why: a private port that denied it
(`Denied`) or a booking's queue window run out (`QueueTimeout`) among them, so a job never waits on
a port for ever ([stations: private-port bookings](stations.md#private-port-bookings)).

### Choosing a trade

The job looks at every pair of the scenario's venues, a source and a destination, and every
scenario item with an ask in the owner's report of the source and a bid in the report of the
destination. A venue with no report gives nothing: no trade is ever estimated at an unknown market, which a ship
may only be sent [to see](#scouting).

**What is already on its way.** The bids it weighs are not quite the reported ones (`ExpectedBids`). What
ships bought of the good elsewhere in the last hour, by the reports' [volumes](trading.md#market-observations),
is taken to be under way: `autopilot.volumeWeight` of it (1), shared among the venues by how far each
bids over the lowest ask anywhere, has filled each one's best bids first. So a good ships have been buying
heavily looks poorer and a quiet one better, with no ship's cargo known. Choosing where to take a lot
already aboard, it goes by the bids as reported.

For each candidate it walks the price levels of both sides, best first, as fills would
([prices](pricing.md)). It tries the counts of totes at which the answer can change (each level's
edge, the hold's free totes, what the account covers at a level's escrow) and keeps the count that
makes the most, the fewest of equals, then buys its handicap's `lotShare` (a player's 0.5) of it, rounded up
([pauses](#pauses)). The count never exceeds what both sides hold, the free hold
or what the company's account covers after the route's charges. The free hold keeps back the
totes of pellets the magazine's next refuel needs, so that the refuel has room for them.

The estimate is that sale's proceeds net of the listing fee, less the buy's outlay with its fee,
less the route's charges (`Policy::EstimateRoute`):

- the destination's docking fee for the ship's [fee class](glossary.md#fee-class), and the
  source's too when the ship must fly there first, read from each venue's posted `World::Fees`;
- the [life support](glossary.md#life-support) the hull's occupants use on each leg's cruise, at
  the company's last price paid for each supply (`World::Paid`), less an algae recycler's share;
- the fuel the [torch](glossary.md#torch) burns on each leg for everything aboard, the lot's
  tonnes included on the leg into the destination, at the reported ask where the ship refuels and
  the venue sells it, else at the last price paid, a unit-traded fuel priced by its unit
  ([travel](travel.md)). A refuel is counted only as far as it fits: the pellets aboard and the
  totes the hold has room for, the totes bought weighing with the rest. Only the fuels a drive burns
  hold it to a margin, so a hull with no reaction mass tanks is not taken as unfuelled.

A route the tanks cannot fly with a gram to spare is not a candidate, nor one the ship's air would not last
(`Policy::Route::airLasts`, [D-209](decision-ledger.md#d-209)): its legs' time and a day more where the owner's reports
have both oxygen and cartridges on sale at its end, or six days, a trip on to another planet, where not. No leg is set out on
past it either, the job blocking instead, so a job does not live off [rescues](travel.md#rescues). Docked with no lot,
a job first refills the tanks once they are under half full and replaces each cartridge under half, from the hold and
the venue's asks through its owner's own commands, where the venue sells them and the account covers them. A trade is kept only when
its estimate is above the policy's `targetProfit`.

A blocked job looks again every turn, so a ship that cannot leave is told so cheaply: tanks that cover no burn at all
refuse a leg with no cruise estimated, a route is priced no further than the first leg they cannot fly, and a ship that
reaches no venue weighs no trade.

**Margins.** Prices move before a ship lands, by some 5%, so a thin trade often ends in a loss. The job takes
a trade estimated to make 10% of what its lot costs if there is one, else 5% (`autopilot.margins`), else any
its ship's own `leastMarginBps` allows. That limit is the owner's, whatever they like, ship by ship. Bots and
NPCs have 2% to 12%, spread evenly (`Policy::BotMarginBps`), so that as prices close up in a market its
haulers leave it a few at a time, not all at once ([D-135](decision-ledger.md#d-135)).

Only venues with a pad the ship's hull fits are weighed, as source, destination or a tender's venue
(`Content::PadFits`), so a pulse carrier is never sent to a highport; and only those that admit the
ship's company (`World::Admits`), so a job routes round a private port whose owner denies it (L04). None is of a good
banned at either end, and no job flies to a station where anything aboard is [contraband](travel.md#customs): one whose
lot is banned at its destination after it was bought looks for another.

Ships reading the same reports would all make for the same few totes, so a good is left to the ships on
policies already making for it once they are as many as the totes it offers, or as the station's
`haulersPerGood` (its venue's in the scenario, else `autopilot.haulersPerGood`, 4). A ship docked there
may still buy.

Trades are compared by what they make an hour: the estimate over the route's seconds (each leg's cruise plus
`fuel.legAllowanceSeconds`, and the job's [pause](#pauses) at each docking). Any that makes `autopilot.goodTradeShare` (0.5) of the best will do, drawn by
the step and the ship, so a replay draws the same; at 1 only the best is taken. A policy with `thrustBps` 0 tries each thrust of
`fuel.thrustSharesBps` and, where one of those cannot be flown, the most the tanks can manage, so
a heavy lot may fly slower ([D-107](decision-ledger.md#d-107)). A policy with a thrust of its own
flies every leg at it. Every journey asks 1 g, or the drive's sustained acceleration where that is
less (the hauler's 0.3 g), flying the drive's whole profile. At a share of 1, ties go to a source
the ship is docked at, then to the scenario's order of source, item, destination and thrust.

With a lot already aboard, the job chooses only a destination: the venue whose reported bids,
walked down to the lot's sell limit with that venue's docking fee added to the floor, net the most
an hour after the route's charges, so a lot is not sent days away for a little more.

### Crossing or overriding

A ship whose drive may [override](travel.md#the-emergency-override) weighs each journey both ways as it starts
([D-140](decision-ledger.md#d-140)): crossing the exclusion zones on its thrusters, or lighting its drive in
them and paying the fine, as raised where people are sick. It overrides when the rest of the job's route then
makes more an hour, after the fine and any more fuel, and:

- its account can pay the route's charges, the fine and any arrears, so a policy never owes a fine;
- its tanks can fly it; and
- the job still makes more than its target, which its sale is held to.

The trade itself is chosen by its crossing time. If the override is refused, the ship crosses.

### Buying

Docked at the source, the job estimates the trade again on the source's report, which is now
live. If it no longer makes the target and the ship's least margin, or has fallen under `autopilot.margins`'s
first and something better is to be had, the job drops it and chooses again from its reports
(the live market is never consulted directly). Otherwise it places a buy for the chosen totes at
the deepest ask level it walked and cancels whatever did not fill in the same step: a buy then a
cancel, two commands, rather than an immediate-or-cancel order. It loads everything it bought and
leaves for the destination. The lot's cost is what the company's account paid; its charges and spent allowance
start at 0.

### Selling and the floor

Docked at the destination, the job unloads as much of the lot as the bids there take at one limit price,
offers it at that, cancels what did not fill and loads it back; the rest stays aboard, its
[handling](economy.md#the-haul) saved. The limit is the lowest at which every sale nets at least its
share of the floor, however the book splits it into up to `Trade::kMaxFills` fills
(`Policy::SellLimit`). Each fill's gross rounds to the nearest credit and its fee rounds up, so the
limit allows 1.5 credits a fill. Where the reported bids reach lower levels that still recover the
floor's share, the limit walks down to them.

The floor is `cost + charges + targetProfit` less the allowance left (`lossAllowance` less
`allowanceSpent`). With the default allowance of 0 the job does not sell below what the lot cost
and its charges; it keeps the cargo and blocks instead. Blocked so for `autopilot.cutLossHours` (2), it cuts its
losses, whatever the target and the allowance: the floor falls to 0 until the lot is sold (`Job::cutLosses`),
and the job takes it where it fetches the most an hour over the charges of getting there. A contract's lot
is kept for its tender. A sale that nets less than its share of
the whole floor spends the difference from the allowance, and the allowance is the lot's alone:
partial sales, retries and a save share one counter, so splitting a sale cannot multiply it.

Each part sold takes its share of the lot's cost and charges, rounded up, the last part taking the
rest (`World::Share`). A lot that sold only in part goes back to `Choosing`, which picks a
destination for what is left.

### Charges on a lot

Once a lot is aboard, every cost that falls on it is added to its `charges`, and so to its floor:

- the docking fee, tolls and any fine of each journey the job starts (`manifest.policy`);
- the berth fees of each hour the ship stays docked (`manifest.berths`, [stations](stations.md));
- life support drawn in transit (`manifest.lifeSupport`) and fuel burned (`manifest.travel`),
  held on the job in kilograms and occupant-days and priced at the company's last prices as the
  ship docks.

The docking fee and tolls of the way to the source are the estimate's alone: they are paid before the lot
exists. A failed
journey's fee is not refunded. Totes that leave the lot other than by a sale take their shares with
them (`World::LeaveLot`): seized, opened for the ship's pellet magazine, or unloaded, delivered or
opened by hand, which the job finds at its next decision (`World::ReconcileLot`), the hold's spare
totes of the item going first. A departure whose
refuel opens the lot's last tote leaves the job `Choosing`, with no lot, until the journey ends.

### Contracts

With `contracts` on, a job with no lot first looks for a contract its company has won that none of its
other ships is working, the first by ID it can supply in time and within its account, and works it. With
none, it chooses a trade and, as it goes, may bid on a tender
([regions and governance](governance.md) describes tenders). It never waits for a bid: ships that sat docked
till the close left a region short of food shorter still (L76). A company's open bids and contracts
are no more than its ships.

It considers open tenders before their bid close, of an item of the scenario, which its hold can take and
its company has not bid on. For each it finds the source in the owner's reports whose asks hold the totes at
the least, the route's charges included, and the route through it to the tender's venue, at the policy's
thrust, else full thrust, else the most the tanks allow.

Its bid total is that cost and a profit: the target, or one credit more than the best ordinary trade's
estimate, whichever is more. It bids only where the total is within the tender's budget, the account holds
the outlay and the performance bond, and the route's seconds fit the delivery window, since a contract it
could not deliver would default. Of those it draws one, as it draws a trade, so that ships do not all bid on
the same; with `autopilot.goodTradeShare` at 1 it takes the one with the most budget left over, then the
first by ID.

It pays [influence](governance.md#corruption-and-influence) with a bid only from the policy's
`influence` allowance, none by default, so a policy set without one never bribes
([D-157](decision-ledger.md#d-157)). With an allowance it pays all of it on each bid on a tender of a
region the AI runs whose corruption is above 0, where the account holds it beside the outlay and the
bond, and nothing elsewhere.

Working a contract, it buys what the tender still owes at its source, walking the live asks, carries it to
the tender's venue and delivers it, going back for more while the delivery close allows; a ship works one
contract at a time. If the goods have gone, it looks for another source or trades meanwhile. Totes left
aboard beyond what the tender owed, or a delivery refused, turn the lot into an ordinary trade's, to sell
where it best can.

### Standing routes

An owner may fix a ship's route ([L46](kanban/03-done/players-tools/p7-ft-l46-scouting-and-standing-routes.md),
[D-217](decision-ledger.md#d-217)): two to eight stops (`World::kMostRouteStops`) at two stations or more, each to
buy a good up to so many totes aboard at a price or less, or to sell all of a good aboard at a price or more. While its
policy is on, the ship flies them round and round in place of trades of its own (`FollowRoute`), so it is left to work
while its player sleeps. It bids on no tender and carries no freight, and the policy's target, margin and allowance do
not apply: the stops' prices are its owner's limits. The policy's thrust does.

**It earns less than its player would.** It has the [pauses](#pauses) of any ship trading on its own, and buys no more
than `lotShare` of what is offered within its price. A player flying the same stops waits for neither and takes it all.

**A stop with nothing to do is passed**: a price past its limit, nothing to sell, a good banned there, or a station that is
gone, has no pad for the hull, denies the company, cannot be reached, or where something aboard is
[contraband](travel.md#customs). So one bad stop does not end the rest. After a whole round with nothing traded the ship
waits at its pad for `autopilot.routeIdleHours` (24) and then tries another, its `blockage` saying which it was: `NoTrade`,
`NoWay` or `Contraband`. A good that the route sells only where it is banned, or where the ship may not go, is not
bought. A journey that fails passes its stop too.

**It flies no leg it cannot finish.** Docked, it sets out only with the fuel to reach the stop and go on from there to
the next, counting fuel on sale there by its owner's report; with the air for the leg ([D-209](decision-ledger.md#d-209));
and with the credits for the leg and what it owes. Short of one it stays at its pad, `NoFuel`, `NoAir` or `NoFunds`, and
looks again each turn. What it buys leaves the account enough for the way on. Set a route while the ship is in space,
and it takes the first stop it can reach.

A route set over a trade under way drops the trade: the lot stays aboard as any cargo, a contract stays the
company's, and a journey is flown to its end first. Set again at the same stations, whatever else changed, the ship goes
on to the stop it was making for; at others it starts from the first. The route, the stop it is at and how many it has
passed idle are saved. A retired player's ship loses its route.

### Scouting

With its owner's leave (`Policy::scouting`, off by default), a ship that finds no trade may go and look at a market
instead of waiting (`Scout`, [D-217](decision-ledger.md#d-217)). It goes for the live report its being there gives, and chooses its
trade from that. No estimate is made of what it will find: its job's `estimate` is 0.

It goes once it has been docked with no trade for `idleHours` (6), to the nearest of the markets its owner has no report of,
or with none of those, of the ones whose report is `oldReportHours` (0.5) old or more. A published report is
10 to 20 minutes old in a star system where the owner has a ship and 30 to 40 elsewhere
([trading](trading.md#market-observations)), so that is every market of a system none of theirs is in. The hosted world
publishes every market, a new one at once, so one with no report at all is rare.

The trip must be worth it and safe, or the ship stays (`autopilot.scouting`):

- no more than `mostDays` (6) away;
- the way there and back costing no more than `costShare` (0.02) of the company's account. A ship with no trade earns
  nothing by waiting, so what is weighed is what the company can spare: at 2%, some 55,000 credits to look through the nearest
  stargate;
- fuel and air for the way there and back, with none counted on at the market but what a report of it shows;
- not a market the company scouted in the last `againDays` (10), which `World::Scouted` keeps from the moment a ship sets out,
  so no two of its ships make for one.

A ship on a standing route does not scout. Scouting is looked into only where the job has just found no trade, at a blocked
job's retry, so it adds no search to a step.

### Policy scripts

A policy may name a script to choose its trades ([D-219](decision-ledger.md#d-219)): a WebAssembly module a mod brings, which
is asked for a score of each trade the job would otherwise draw one from. The job finds the trades, the script ranks them, and the job
checks the one chosen again and makes it, as it makes its own. A policy with no script draws natively, as [above](#choosing-a-trade).

**What it is offered.** The trades of the job's own draw: those it estimates to make the most margin of `autopilot.margins` that any
does, above the target and the policy's least margin, that its tanks, air and account allow, and that make
`autopilot.goodTradeShare` of the best an hour. Of more than 32 (`kMostScored`), the 32 that make the most an hour.

**What it is told.** Seven facts of each, by name, and nothing else. Each is a whole number from 0 to 10,000, rounded down:

| Fact | 10,000 is |
| --- | --- |
| `rate` | The most an hour any trade offered makes, pauses counted |
| `profit` | The most any trade offered makes in all |
| `margin` | A trade that makes what its lot costs, or more |
| `load` | A lot that fills the hold's free room |
| `duration` | A route of ten days or more, pauses included |
| `sourceAge`, `destinationAge` | A report ten days old or older, of the station it buys at and the one it sells at; 0 for a live one |

It learns no price, balance, good or station: asked for any other name, the call traps. Each answer is a function of the
trade's facts alone, from the module as it was loaded, so nothing is kept from one call to the next, and nothing of a script is saved
but its name on the policy.

**What it answers.** A score from 0 to 10,000, a fraction dropped. The highest is chosen. Of equals, the one that makes the most
an hour is, then the first in the scenario's order. A score of 0 refuses a trade; with every trade refused the job blocks with `NoTrade`.

**When it fails.** A call that traps, runs out of fuel (100,000 instructions, `TradeScripts::kMostFuel`) or answers with no number, or
one outside 0 to 10,000, scores 0. If no other trade scores more, the job blocks with `ScriptFailed`, which the autopilot screen
says in words, and asks again at the next turn. It never falls back to its own choice in silence, and a failure does not
make it scout. The log names the script and what went wrong.

**Why it is still worse than a player.** A script chooses only among trades the job would make unasked, on the same old reports, and
cannot skip a [pause](#pauses), buy more than the lot's share, lower a target or fly past what is posted. The most it can do is always
take the best of them, where the job takes any good one. The pauses and half lots, which hold a policy back the most, are untouched.

**Whose choice.** The ship's owner names a script, one for each ship, from those of the content: the mods the server mounts. No
player uploads one. NPC traders and a deleted player's ships choose natively.

**A new version.** A running world keeps the module it started with. Definitions and modules are both part of the
[content identity](content.md#content-identity), so a world kept under the old one refuses to open with the new, naming the script, as it
does for any changed content.

#### Writing one

A mod holds a definition and its module. The name of the definition's file is what a policy names. `mods/steady` is a whole
example: it takes a short trade on fresh prices over a richer one far off.

```yaml
# mods/steady/defs/policy-scripts/steady.yaml
version: 1
module: scripts/steady.wasm
inputs:
  - {input: manifest.trade.score, function: score}
```

```rust
// mods/steady/scripts/steady.rs, shortened
#[unsafe(export_name = "score")]
pub extern "C" fn score() -> f64 {
    let oldest = fact("sourceAge").max(fact("destinationAge"));
    let near = FULL - fact("duration");
    let sure = FULL - oldest;
    (fact("rate") * near / FULL * sure / FULL).max(1) as f64
}
```

The definition is an engine [script definition](../../jettison/docs/scripts.md#a-script-is-a-definition) that answers
`manifest.trade.score` and nothing else, its module under `scripts/`. It may be granted `log`. It may ask for less fuel, not more.
It is apart from the engine's own `defs/scripts`, where one script alone may answer an input. One that does not load
stops the start, and `manifest-validate` says why. The build compiles the example (`jettison_add_script`) and stages it, so it can be tried:

```bash
build/clang-debug/bin/manifest-validate --overlay build/clang-debug/mods/steady --scenario trading
```

```text
policy Ada Ship1 on 0 0 0 off 0 0 off steady
```

On the client, the autopilot screen's *Choose trades by* goes through the content's scripts, by the name the mod's string tables give
each (`manifest.names.steady`); without a policy script in the content it is not shown.

### Pauses

A player's ship trading on its own does worse than a player trading sensibly
([D-129](decision-ledger.md#d-129)), so its job waits where a player would stop to think, for longer than a
player who looks in for an evening and a few minutes now and then leaves a ship at the dock. Its handicap,
`autopilot.players`:

- after its ship docks, `dockedHours` (5), before it buys, sells or chooses there;
- after it sells or delivers, `choosingHours` (3), before it chooses again;
- before it bids on a tender, until `biddingHours` (1) have passed since the tender was published.

A pause is the job's `waitUntil`, the step it ends at, saved with the job. A route's seconds count the pause at
each docking, so a trade is weighed by what it makes an hour with them, and a contract is bid on or taken only
where it can still be delivered in time with them. It also chooses poorly: any trade making
`autopilot.goodTradeShare` of the best an hour will do, and it buys only `lotShare` (0.5) of the totes that
would make the most.

The world's own traders are not held back so (the user's, 2026-12-12): they exist to fill out the world, keep
it ticking over and help fulfil the contracts regions need, and with a player's handicap they carried a
twentieth of what the world needs ([L79](kanban/03-done/economy/p1-ft-l79-development-by-ranks.md#the-fourth-trials-2026-12-12)).
A policy is one of theirs (`World::Policy`'s `worldTrader`, saved) when its owner is the world's own as it is
set: an [NPC trader](#npc-traders) or a retired player's company. Their job takes `autopilot.world`'s handicap
in place of the players', no pauses and whole lots; `goodTradeShare` and the rest are the same for both. How
they were tuned, against a player who looks in an evening of three hours and three short visits a day, is in
[L76](kanban/03-done/players-tools/p1-ft-l76-auto-trading-worse-than-a-player.md).

### Blocked jobs and retries

A blocked job keeps its cargo and waits until the last step of the next
[economic turn](glossary.md#economic-turn), never the current one. A turn is
`economy.intervalSeconds` (60 simulation seconds), so a job retries once a minute, after the
brokers have requoted. Nothing else wakes it, not a docking nor a new report. Its `blockage`
(`NoTrade`, `JourneyFailed` or `Refused`, and on a [standing route](#standing-routes) `NoWay`, `Contraband`,
`NoFuel`, `NoAir` and `NoFunds`; and `ScriptFailed`, its [policy script](#policy-scripts)) and `blockedSince` stay visible; `blockedSince` is kept
across retries that block again for the same reason, so the owner sees how long it has waited.

A docked ship that blocks **stranded** has [fuel brought](travel.md#fuel-brought-to-a-ship), and chooses again the next turn
([D-224](decision-ledger.md#d-224), `Stranded` in `Policy.cpp`): less than a quarter of its magazine left, no station it may
dock at within reach of full thrust on what it has, and no pellets it can buy here (none sold, its refuelling off, no room, or
a tote that would leave its company less than the call's fee to trade with).

### The policy's quiet

The world can [fast-forward](glossary.md#fast-forward) over steps no system needs
([Jettison simulation](../../jettison/docs/simulation.md#quiet-steps-and-fast-forward)).
`manifest.policy` says when it next must run: the current step while any enabled job is choosing, trading or has a journey ended,
but for one choosing on a journey under way; a
blocked job's retry step; a pausing job's `waitUntil`; and never while every enabled job is on a journey under way,
which travel's own quiet wakes the world for, or its ship at a player's helm, which the helm's lease
does ([travel: flying by hand](travel.md#flying-by-hand)).

### NPC traders

A scenario's `traders` list (`Content::TraderDefinition`) names each NPC's principal, display
name and company name. As the last part of the initial state, after the brokers' first quotes,
`Policy::ProvisionTraders` provisions each in order through `Company::Provision` sent by the host,
exactly as a player is provisioned: a company, an account and a starter ship at the scenario's
[starter venue](glossary.md#starter-venue). It then marks the principal `npc` and sets its ship's
policy as the NPC: enabled, target and allowance 0, thrust chosen, contracts on, and one of the world's own
traders' ([pauses](#pauses)).

NPCs read the same published reports as players, live where their ship is docked, and pay the same
charges. The content check
requires the starter venue to keep a pad and a life-support connection free for a player beyond the
traders'; a venue that cannot take a trader stops the start with `std::runtime_error`. The server
admits no client as an NPC principal, whatever the token file holds
([the server](server.md)).

### Seizure

The policy module also holds `manifest.seizure`, which sells a ship's cargo, or auctions it, for unpaid berth
fees once its [arrears](glossary.md#arrears) have stood `charges.seizureGraceDays`. It runs on
each day's last step through the owner's commands, as the job does, and seized totes leave the
job's lot. The rule belongs to [stations](stations.md), with [seizure](glossary.md#seizure).

### NPC companies buying and lending to regions

The module holds `manifest.purchases` too, after the seizure: on each day's last step an NPC
company that governs no region buys the cheapest region the AI runs once it holds
`company.npcReserveTimes` its price, through `Company::Buy` sent as its principal. The rule
belongs to [governance](governance.md#buying-a-region) ([D-147](decision-ledger.md#d-147)).
In a scenario with `lending` it then offers one region credit ([economy: credit](economy.md#credit)).

### What the owner sees

`Query::Observe` gives the owner each ship's `policy`, `job` and `route` in its `ShipView` (none before
the owner first sets one): the phase, the trade and its `estimate`, the lot's totes, cost and
charges, and a blocked job's reason and first-blocked step. A remote client receives them in its
snapshot ([the hosted world](world.md), [the server](server.md)). There is no notification when a
job blocks.

## Using it

### Setting a policy

`Manifest.Policy.Set` (version 2) takes these fields; credits are whole credits.

| Field | Meaning |
| --- | --- |
| `shipId` | The ship, which must be one of the sender's company's. |
| `enabled` | Whether the job runs. A disabled job keeps its state. |
| `targetProfit` | A trade must be estimated above it, and a sale must recover it. At least 0. |
| `lossAllowance` | How far below the floor the lot may sell, over all its sales. At least 0; 0 by default. |
| `thrustBps` | Every leg's thrust in basis points of the cruise, at most `World::kFullThrustBps` (10000); 0 lets the job choose per trade. |
| `contracts` | Whether the job bids on tenders and works the contracts it wins. |
| `leastMarginBps` | The least a trade must be estimated to make of what its lot costs, in basis points; 0 by default, any trade above the target. |
| `influence` | The [influence](#contracts) the job may pay on each bid. At least 0; 0, the default, for none. |
| `scouting` | Whether the job may [scout](#scouting) a market when it finds no trade; off by default. |
| `script` | The [policy script](#policy-scripts) that chooses its trades, by its name; empty, the default, for none. One the content does not have is refused `UnknownTarget`. |

The console's `policy [principal] <ship> on|off <target> <allowance> [thrust%] [on|off] [margin%] [influence] [on|off] [script]` sends
it, the second `on|off` being `contracts` and the last `scouting`, and `observe` prints the policy and the job
([the console](console.md#the-commands)).

The first `Set` for a ship gives it a job, `Choosing`. A later one changes only the policy: the
job reads it at its next decision, a lot aboard included, and allowance already spent stays spent.
A version-1 payload (before the thrust) is refused `UnsupportedCommand`.

From `source/test/FixtureTests.cpp`, Ada turns on her ship's policy with contracts:

```cpp
REQUIRE(
    hosted.Run(
        kAda, Manifest::Policy::kSet, Manifest::Policy::kVersion,
        Manifest::Policy::Set{"Ship1", true, 0, 0, 0, true}) == Result::Succeeded);
```

The refusals, from `source/game/policy/tests/PolicyTests.cpp` (`SetPolicy` is the suite's helper
that sends `Set` as the actor):

```cpp
CHECK(hosted.SetPolicy(kBea, {"Ship1", true, 0, 0}) == Result::NotAuthorised);   // not her ship
CHECK(hosted.SetPolicy(kAda, {"Ship9", true, 0, 0}) == Result::UnknownTarget);   // no such ship
CHECK(hosted.SetPolicy(kAda, {"Ship1", true, -1, 0}) == Result::InvalidQuantity); // target below 0
```

A ship with [passengers](travel.md#passengers) aboard is not set to run (`OnPolicy`); turned off, it is as ever. A refused
`Set` writes nothing.

### Setting a route

`Manifest.Policy.SetRoute` (version 1) takes a `shipId` and its `stops`, each a `venueId`, an `itemId`, a `side`, the `totes` wanted
aboard (0 for a sale) and a raw `price` a unit as an order's; none takes the route away. It may be set with the policy off, and
is flown once that is on. A station or good that is not there, or a good under licence, is refused `UnknownTarget`, a
price of 0 or less `InvalidPrice`, and too few or many stops, all at one station, or a wrong count of totes
`InvalidQuantity`. The console's is `route`, and the client's is on the [autopilot screen](client.md#screens):

```text
route Ada Ship1 VenueKaupangr buy ItemLentils 40 105 VenueThingvellir sell ItemLentils 110
```

### Reading the job

The same suite reads a fresh job through the owner's query. Docked at Kaupangr, the ship has
chosen lentils for Phestos Vale from a published report, bought, and paid the destination's
docking fee:

```cpp
const Manifest::Query::Snapshot seen =
    Manifest::Query::Observe(hosted.world, hosted.identities, kAda);
const Manifest::Query::ShipView &ship = seen.companies.at(0).ships.at(0);
CHECK(ship.job->phase == World::Phase::ToDestination);
CHECK(ship.job->itemId == "ItemLentils");
CHECK(ship.job->destinationId == "VenueThingvellir");
CHECK(ship.job->charges == 100);
```

### Authoring an NPC trader

A scenario lists its traders at its root. The shipped scenarios author none; the test overlay
`source/test/overlays/one-trader/defs/scenarios/trading.patch.yaml` adds one to the trading
scenario, for the zero-client fixture run:

```yaml
version: 1
traders:
  - {principalId: Nia, displayName: Nia, companyName: Nia Co}
```

Each trader needs a pad and a life-support connection at the starter venue, and one more must stay
free for a player, or validation refuses the scenario ([content](content.md)).

## Limits and open work

- A [policy script](#policy-scripts) ranks the trades of an empty ship alone: where to take a lot aboard, which tender to
  bid on and whether to override stay the job's own. What else scripts may come to do is in the
  [policy scripts plan](policy-scripts-plan.md).
- A script that fails on some trades and chooses another is told of in the log alone, not to the ship's owner.
- A stop of a standing route is one deed: one good bought or sold. A route's owner is not told when it stops, and a
  route that loses credits at the prices its owner set goes on losing them.
- A ship trading of its own choosing has no maximum purchase price, and there is no
  notification when a job blocks; a blocked job retries only at the turn's last step, not on a new observation.
- A ship works one contract at a time, and a job carries one lot of one item.
- The estimate flies each leg round the bodies its ends orbit, not all that is in the way as travel settles
  it (a `shortcut:` in `Policy.cpp`), and holds the tanks to 1% more than it burns so
  ([travel](travel.md#limits-and-open-work)).
- A ship can still strand itself: flown at the most thrust its tanks can, it lands all but dry, and where the reserve is sold
  out it pays for a call. Nothing in choosing a trade counts what the landing will cost it.
- The estimate takes the hold's room and the pellets aboard as they are now for every leg of a
  route, not as an earlier leg's refuel leaves them (a `shortcut:` in `Policy.cpp`).
- No policy carries [passengers](travel.md#passengers).
- The shipped scenarios start with no NPC traders.

## Decisions

The decisions are under
[Standing policies and NPC traders](decision-ledger.md#standing-policies-and-npc-traders) in the
ledger. The key ones: [D-097](decision-ledger.md#d-097) (the executor, the lot's
accounting, the allowance, NPC traders), [D-100](decision-ledger.md#d-100) (charges and seizure),
[D-101](decision-ledger.md#d-101) (the contracts switch), [D-107](decision-ledger.md#d-107)
(choosing the burn), [D-140](decision-ledger.md#d-140) (overriding), [D-217](decision-ledger.md#d-217) (standing
routes and scouting) and [D-219](decision-ledger.md#d-219) (policy scripts). How the feature was built is in
[history: delivered W10](history/stage-4-trading-plan.md#delivered-w10-2026-11-21), with the
selected rules it implemented in
[history: auto-traders using stale reports](history/market-information-plan.md#auto-traders-using-stale-reports-selected).

## Source

| Where | What |
| --- | --- |
| `source/game/policy/include/manifest/policy/Policy.h` | `Set`, `SetRoute`, `kSystem`, `kSeizureSystem`, `kPurchaseSystem`, `EstimateRoute`, `SellLimit`, `ProvisionTraders`, `Register` |
| `source/game/policy/include/manifest/policy/TradeScripts.h` | `TradeScripts`, `TradeFacts`: the policy scripts, loaded and asked |
| `source/game/content/include/manifest/content/PolicyScripts.h` | `ReadPolicyScripts`: their definitions, read and checked |
| `mods/steady/` | The example mod: `steady`, in Rust |
| `source/game/policy/src/Policy.cpp` | The executor, the estimate, the tender choice, the routes, scouting, the seizure and the NPC companies' purchases |
| `source/game/world/include/manifest/world/State.h` | `World::Policy`, `World::Job`, `StandingRoute`, `Scouted`, `Phase`, `Blockage`, `Paid`, `Share`, `LeaveLot` |
| `source/game/content/include/manifest/content/Definitions.h` | `Content::TraderDefinition`, the scenario's `traders` |
| `source/game/host/src/Start.cpp` | Registration and `ProvisionTraders` in the initial state |
| `source/game/query/include/manifest/query/Query.h` | `ShipView::policy`, `ShipView::job`, `ShipView::route` |

Tests: the `policy` suite (`source/game/policy/tests/PolicyTests.cpp`, and `TradeScriptsTests.cpp` with its scripts in C,
`tests/scripts/ranks.c`); `fixture_alone`, an NPC and
a disconnected player trading with no client, saved mid-job, loaded and replayed alike
(`source/test/FixtureTests.cpp`); `fixture` (a laden policy's burn) and `fixture_governance` (a
ship's contracts with no client); and the `remote` suite's refusal of an NPC principal.
