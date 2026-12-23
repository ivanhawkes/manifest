# Orders, brokers and market observations

Goods change hands in Manifest through an order book at each [venue](glossary.md#venue). A
player's company posts limit [orders](glossary.md#order) to buy or sell whole
[totes](glossary.md#tote) of a good at a price. Each venue's [broker](glossary.md#broker) quotes
the other side from its own finite stock and treasury. Every match settles at once, in
[credits](glossary.md#credit) on the owners' [accounts](glossary.md#account), with nothing minted.
Players do not see every book: they know a market only through their fleet's
[observations](glossary.md#observation), live while a ship is docked there and stale once it
leaves.

This document covers the order book, matching and settlement, expiry, the brokers, and the market
reports a player holds. How prices are set, the broker's curve and ladder, and the rounding rules
are in [Prices](pricing.md). The households and employers that also trade are in
[The regional economy](economy.md). Moving goods between a holding and a ship is in
[Companies, ships and cargo](companies.md).

## Concepts

| Term | Meaning |
| --- | --- |
| [Order](glossary.md#order) | A limit order, `World::Order` on its own entity, `Order<n>` by ID: owner, venue, item, side, limit price, totes placed and remaining, a buy's escrow, its fee, sequence, expiry, the request that placed it and whether it is a [consignment](#consignment). |
| [Book](glossary.md#book) | The resting orders at one venue for one item, two sides. Each side holds at most `kMaxRestingOrders` (64). |
| [Fill](glossary.md#fill) | One match of an incoming order against one resting order, at the resting order's price. |
| Holding | An owner's goods at a venue's warehouse, `available` and `reserved` totes. A sell order's remaining totes are reserved. |
| Escrow | The credits a buy order has taken from its owner's account to pay for what it may still fill. |
| [Broker](glossary.md#broker) | A venue's native trading [principal](glossary.md#principal), owned by the venue's operator, with its own `Stock` and `BrokerAccount`. |
| Venue account | The `VenueAccount` that receives both sides' listing fees: the venue's one balance of fee income. |
| Market | A venue's `Market` entity, holding its `Sales` (and, for [stations](stations.md), its fees). |
| [Report](glossary.md#report-market) | What a player last saw of one venue's market: each good's best four prices a side, what ships bought and sold, and the last sale, with the step it was observed at. |
| [Sales window](glossary.md#sales-window) | The span a report's volumes cover: `market.salesWindowSeconds` before the observation. |

## How it works

### Placing an order

`Manifest.Trade.Place` carries a venue, an item, a side, a count of totes and a limit
(`Trade::Place` in `Trade.h`). The limit is a [Decimal price](glossary.md#decimal-price)'s raw
microcredits per the item's authored unit. The command is a principal's: it acts for the company
that principal directs, and it is admitted and run as any [request](glossary.md#request) is
([The hosted world](world.md)). A company may trade at any venue the scenario has, with no ship
there; a ship only matters for moving the goods afterwards.

The command plans everything on copies of the accounts, holdings and orders it touches, and writes
them only when every check has held. An expected refusal therefore leaves the world as it was, and
the [receipt](glossary.md#receipt) names why. The checks, in order:

| Result | Refused when |
| --- | --- |
| `NotAuthorised` | the principal directs no company |
| `UnknownTarget` | the venue is not the scenario's, or its market does not list the item |
| `InvalidQuantity` | totes are 0 or above a warehouse's limit (`kMaxWarehouseTotes`); or a credit a fill pays would overflow its account |
| `InvalidPrice` | the limit is not above 0, the reservation cannot be held, or a fill would cost more than its escrow |
| `InsufficientStock` | a sell's totes are more than the company has available at the venue |
| `InsufficientFunds` | a buy's reservation is more than the company's balance |
| `CapacityExceeded` | the warehouse there could not hold the buy with every resting buy of the company's filled |
| `BookFull` | a remainder would rest on a side that already holds 64 orders |

Too little on the other side is not a refusal. The order fills what it can and the rest rests,
an ordinary partial fill. A buy that fills completely rests nothing, so even a full book accepts it.
The receipt does not carry the fill: what filled is the order's totes less its remaining, read from
the order whose `request` is the command's sequence, and no order at all means it filled whole.

The diagram follows one order from placement to leaving the book.

```mermaid
stateDiagram-v2
    [*] --> Reserved: Place admitted and run
    Reserved --> Refused: a check fails
    Refused --> [*]: nothing written
    Reserved --> Matched: crosses the other side
    Matched --> Filled: nothing left
    Matched --> Resting: totes left
    Reserved --> Resting: nothing crosses
    Resting --> Matched: a later order crosses it
    Resting --> Retired: Cancel, or its expiry step
    Filled --> [*]
    Retired --> [*]: reservation given back
```

### Reserving

A sell moves its totes from the holding's `available` to `reserved`. A reserved tote cannot be
loaded onto a ship, and a save whose reserved totes do not equal its owner's sell orders there is
refused.

A buy takes its whole reservation from the account into the order's escrow: for each tote, a
tote's cost at the limit rounded up, plus the listing fee on that (`PerTote`). Each fill's gross is
rounded to the nearest credit at a price at or under the limit, so the escrow always covers what is
left, however the book splits the order. What remains goes back when the order leaves the book. The
rounding rules themselves are in [Prices](pricing.md#from-a-price-to-credits).

### Matching and settlement

The incoming order meets the resting orders on the other side that cross it: asks at or under a
buy's limit, bids at or over a sell's. They fill best price first, then oldest first within a
price, by the order's `sequence`, the `n` of its ID; the IDs' string order plays no part. The
resting order sets the price. An order whose `expiresStep` has come no longer matches, even before
the sweep retires it.

Each fill:

1. takes the gross and the buyer's fee from the buy's escrow;
2. credits the seller the gross less the seller's fee;
3. credits both fees to the venue account;
4. moves the totes from the seller's reserved holding to the buyer's available one.

A fee is `market.listingFeeBps` of the gross, rounded up. Each order keeps the fee it was placed at
(`feeBps`), which its escrow was reserved at. One pass settles at most `kMaxFills` (64) fills. With
at most 64 orders on a side, a pass can always settle every maker it crosses, so no remainder rests
crossed ([D-085](decision-ledger.md#d-085)).

An account reached twice in a pass, by a self-trade or a broker trading at its own venue, is one
copy in the plan, so overflow checks hold for it. After the pass commits, its traded totes and last
price are recorded in the venue's `Sales`. Each company buy that filled sets that company's last
paid price for the item (`World::Paid`), which charges life support drawn in transit
([Stations](stations.md)). An order left with totes is then issued its ID and rests.

The sequence shows a buy that partly fills against a resting sell.

```mermaid
sequenceDiagram
    participant A as Buyer's company
    participant L as Ledger copy
    participant K as Book
    participant V as Venue account
    A->>L: Place buy 3 totes at 120
    L->>L: escrow 3 x PerTote from the account
    L->>K: find asks at or under 120, best then oldest
    K-->>L: one ask, 2 totes at 100
    L->>L: gross 3,750 from escrow, to the seller less 15
    L->>V: 15 from each side
    L->>K: ask filled and retired, 1 tote rests
    L->>A: Succeeded, everything written together
```

### Cancelling and expiry

`Manifest.Trade.Cancel` names an order by ID. The book must hold it (`UnknownTarget`), and it must
be the sender's company's (`NotAuthorised`): a broker's or another company's order cannot be
cancelled. The order leaves the book, its reserved totes go back to available and its escrow to
the account.

A resting order lives `market.orderLifeSeconds`, one simulation day, converted to steps; 0 means no
expiry ([D-085](decision-ledger.md#d-085)). Start-up refuses an order life that is not a whole
number of the world's steps. The `manifest.expiry` system runs first each [step](glossary.md#step)
after the commands. It retires, in placement order, every order whose `expiresStep` has come,
refunding each. It and the step it next has to run in read the book's index by expiry (`World::Books`),
kept as orders are made, written and retired and listed again after a load, not every order. Its refunds were escrowed, so one that cannot be paid is an invariant breach and
throws. A refund from an expiry is therefore spendable only from the next step's commands, and an
order cancelled earlier in the same step is already gone. Where the sweep sits among the other
systems is [the step, in order](architecture.md#the-step-in-order).

Only limit orders exist. There is no market order and no immediate-or-cancel order type; the
[standing policies](policies.md) get the same effect by placing a buy and cancelling what rests.

### Consignment

`Manifest.Trade.Consign` lists goods the company already holds at a venue's warehouse (a ship's go in by
`Unload` first) as a sell [order](glossary.md#order) that never expires ([D-171](decision-ledger.md#d-171)),
marked `consigned`. It is `Place`'s sell in every other way, its checks and matching, so a bid it crosses fills
it at once; and it is refused `CapacityExceeded`, nothing written, when its totes with those already listed
pass `market.consignmentMarketTotes` at the venue or `market.consignmentCompanyTotes` of the company's.

The listing rests until it fills or the owner cancels it, which gives its totes back as available to load; a
fill transfers title as any does. On each day's last step `manifest.economy` takes `market.consignmentFeePerToteDay`
for each tote still listed, in placement order, from the owner's account to the venue account. An owner who
cannot pay a day's fee loses that listing instead, its totes put to [auction](#auctions) for the fee.

### Warehouse receipts

A receipt ([D-191](decision-ledger.md#d-191)) is a company's title to goods stored at a venue's warehouse, which can
change hands while the goods stay where they lie. `World::Warrant` holds it on its own entity, "Warrant<n>" by ID (the
code's name, as a request's reply is its [receipt](glossary.md#receipt)): its holder, venue, item, totes and the price
it is offered at, 0 for none.

- **Issue.** `Manifest.Trade.IssueWarrant` takes totes the company holds available at the venue out of its holding
  into a new receipt it holds. It is refused as a consignment is: `NotAuthorised` for no company or a licensed item,
  `UnknownTarget` for a venue or item its market does not list, `InvalidQuantity`, `InsufficientStock`, and
  `CapacityExceeded` past the consignment caps, which count receipts' totes, the holder's share by the holder.
- **Storage.** On each day's last step, after the listings' fees, `manifest.economy` takes
  `market.consignmentFeePerToteDay` for each tote, in issue order, from whoever holds the receipt then to the venue
  account. A receipt whose holder cannot pay ends, its totes put to [auction](#auctions) for the fee, unless a lender
  has [lent against it](#loans-against-receipts), whose it then is.
- **Sale.** `OfferWarrant` sets the price, in whole credits, the holder asks for the whole, or withdraws it at 0
  (`NotAuthorised` for another's, `InvalidPrice` below 0). `BuyWarrant` names the receipt, its totes and its
  price as the buyer saw them, any other company's: `InvalidPrice` when it is not offered or either has moved,
  `InsufficientFunds`, and `CapacityExceeded` past the buyer's share. The buyer pays the price and
  `market.listingFeeBps` of it; the seller gets the price less the same fee; both fees go to the venue account,
  as a fill's do. The title passes whole and the offer ends.
- **Collection.** `CollectWarrant` moves totes of it into its holder's holding there, available to load
  (`CapacityExceeded` with no room), and ends its offer; the last tote ends the receipt.
- **Pledge.** While pledged for a [loan](#loans-against-receipts) it is neither offered, collected nor delivered
  (`Closed`).

A snapshot holds the receipts offered at the venue it watches and those of the actor's companies
(`Query::WarrantView`, in `Snapshot::warrants`).

### Forward contracts

A forward contract ([D-192](decision-ledger.md#d-192)) is one company's promise to deliver totes of a good at a venue's
warehouse to another by the last step of a day, for a price agreed now. `World::Forward` holds it on its own entity,
"Forward<n>" by ID: its seller and buyer, one of them empty while it is offered, its venue, item, totes, price, margin
and due step. The margins are held in a `BondAccount` of its ID.

- **Offer.** `Manifest.Trade.OfferForward` offers to sell or to buy, for a price in whole credits for the whole, due on
  the last step of the day 1 to `market.forwardMostDays` days ahead, to every other company. The writer need not hold
  the goods. Its margin, `market.forwardMarginBps` of the price rounded up, leaves its account. It is refused
  `NotAuthorised` for no company or a licensed item, `UnknownTarget` for a venue or item its market does not list,
  `WrongVenue` for a port not yet built, `InvalidQuantity` for no totes, more than `market.consignmentCompanyTotes`
  (the most one receipt holds) or days out of range, `InvalidPrice`, `InsufficientFunds`, and `LimitReached` for a
  company already a side of `procurement.maxOpenTenders` contracts.
- **Acceptance.** `AcceptForward` takes the other side, naming the totes, price and due step as its sender saw them
  (`InvalidPrice` when any differs), and puts up the same margin. Its writer cannot, and nobody can twice (`Closed`).
  Until then `WithdrawForward` returns the writer's margin; after it neither side can leave.
- **Delivery.** On any day up to its due step the seller delivers a [warehouse receipt](#warehouse-receipts) it holds
  for exactly the goods (`DeliverForward`). Both margins return; the buyer pays the price and `market.listingFeeBps`
  of it, its margin counting towards them, and the seller gets the price less the same fee, both fees the venue's. The
  receipt passes even past the buyer's storage share, so a buyer cannot fill its share to refuse it.
- **Default.** A buyer who cannot pay on delivery forfeits its margin: the seller keeps the receipt and takes both. A
  seller who has not delivered by the due step forfeits its own: `manifest.economy` gives the buyer both on that step,
  after the day's storage fees. An offer nobody accepted lapses then, its margin returned.

A snapshot holds the contracts offered at the venue it watches and those the actor's companies are a side of
(`Query::ForwardView`, in `Snapshot::forwards`).

### Auctions

An auction ([D-193](decision-ledger.md#d-193)) sells goods a venue took for a company's debt. `World::Auction` holds it
on its own entity, "Auction<n>" by ID: the debtor, the ship the goods were seized from if there was one, the venue,
item and totes, the storage fee owed, the leading bidder and its bid, the least the next may be, and its last step. The
leading bid is held in a `BondAccount` of its ID.

- **What is sold.** The totes of a consignment or a warehouse receipt whose owner cannot pay a day's storage; and, of a
  ship's cargo [seized for arrears](stations.md#arrears-and-seizure), what the venue's live bids would not take, as many
  totes as cover the debt at the least first bid. While auctioned they pay no storage and count in no share.
- **Bids.** `Manifest.Trade.BidAuction` bids whole credits for all of it, open to every company, its debtor's included.
  The first is at least `market.auctionReserveBps` of the goods' base price, and each after it
  `market.auctionRaiseBps` more than the last. The bid leaves the bidder's account, and the one it passes goes back.
  It is refused `UnknownTarget`, `NotAuthorised` for no company, `InvalidPrice` under the least, and
  `InsufficientFunds`.
- **Close.** `manifest.economy` closes it on the last step of the day `market.auctionDays` after the one it began on,
  after the forward contracts. The bid pays the venue the storage fee, or what the ship still owes there then, and the
  debtor the rest; the goods pass by warehouse receipt to the bidder, even past its storage share. With no bid the
  receipt is the debtor's, nothing paid, and its storage unpaid puts it to auction again.

A snapshot holds the auctions at the venue it watches and those the actor's companies are the debtor of or lead
(`Query::AuctionView`, in `Snapshot::auctions`).

### Loans against receipts

A company borrows credits against a [warehouse receipt](#warehouse-receipts) from any other company
([D-194](decision-ledger.md#d-194)). `World::Loan` holds it on its own entity, "Loan<n>" by ID: the borrower, the lender,
empty until lent, the receipt, the principal, the interest, the days it runs and its due step. The receipt names the loan
it is pledged for (`Warrant::loanId`).

- **Request.** `Manifest.Trade.AskLoan` pledges a receipt the company holds and asks a principal, in whole credits, for 1
  to `market.loanMostDays` days at a yearly rate of at most `charges.maxArrearsRateBps`, the usury limit. The interest is
  fixed then: the principal at the rate over the days, rounded down so it never passes the limit. It is refused
  `UnknownTarget`, `NotAuthorised` for another's receipt, `Closed` for one pledged, `InvalidQuantity` for days out of
  range or a rate below 0, `RateTooHigh` and `InvalidPrice`.
- **Lending.** `GrantLoan` lends one as asked, naming its principal, interest and days (`InvalidPrice` when any differs):
  the principal passes to the borrower, and it is due on the last step of the day that many days on. What the goods are
  worth is the lender's to judge.
- **Repayment.** `EndLoan` repays the principal and all the interest, whenever it is sent, and frees the receipt; before
  it is lent it withdraws the request. On the due step `manifest.economy` takes the whole from the borrower's account if
  it is there, after the day's fees, forward contracts and auctions.
- **Default.** If it is not there, or the borrower cannot pay a day's storage on the receipt, the receipt passes to the
  lender, even past its storage share, and nothing more is owed either way.

A snapshot holds the loans asked for against goods at the venue it watches and those the actor's companies asked for or
lent (`Query::LoanView`, in `Snapshot::loans`).

### Freight contracts

`Manifest.Freight.Post` ([D-174](decision-ledger.md#d-174)) offers totes of an item from the company's warehouse at one
venue for carriage to another, its goods taken out of the holding and its most fee, in whole credits, moved from its
account into the contract's own. It follows [a tender's life](governance.md#a-tenders-life) with the shipper in the
region's place, in `Manifest.Freight.*` and `World::Freight`: its bid and delivery windows, its open limit, its bid
limit and its closed ones kept are `procurement`'s tuning, and its states, award reasons, bids and accounts are a
tender's (`TenderState`, `Award`, `World::Bid`, a `TenderAccount` and a `BondAccount` by the contract's ID).

- **Bidding.** `Bid` and `Withdraw` are a tender's, a fee in place of a total and no influence. At the bid close
  `manifest.freight` awards the lowest fee, then the earliest accepted, then the company's ID, whose company can fund
  the bond, `procurement.performanceSecurityRate` of the fee rounded up; with none the contract is `Unawarded` and the
  goods and fee go back. A shipper may `Cancel` an open contract before its bid close.
- **Carriage.** `Collect` takes the goods aboard from the carrier's ship docked at the origin, as many as its hold has
  room for, and the first collection fixes the contract's ship. They are never in the ship's `Cargo`, so only the
  contract can move them, but they take its hold (`World::Chartered`), which `Load`, a policy's loading and a refit
  count, and they weigh on its journeys' fuel as cargo does (`World::FreightAboard`). `Deliver` unloads them from that ship docked at the destination into the shipper's holding there, as many as
  its warehouse has room for, and pays the carrier the fee's share for the totes delivered, to the nearest credit; the
  last tote returns the bond.
- **Seen and played** ([L92](kanban/03-done/economy/p4-ft-l92-freight-in-the-console-and-screens.md), [D-179](decision-ledger.md#d-179)). A snapshot's `freight` holds the contracts open for bids with their origin at the venue it watches, the actor's companies' as shipper or carrier in any state kept, and those it has bid on, so no view grows with the galaxy (L75); a company's own sealed bid is in its `bids` and no other's, so another player sees the contract and no bid. The console's `freight` verbs, `freight list <venue>` and `observe`, and the client's freight screen show and send each rule above, and nothing else.
- **Failure.** At the delivery close, or at the carrier's `Abandon`, a contract short of its totes is `Defaulted`: the
  bond's share of the totes undelivered, rounded down, is forfeit to the shipper, the rest of the bond returns to the
  carrier, the fee for what was not delivered returns to the shipper, and every tote not delivered, collected or not,
  is back in the shipper's holding at the origin, those it has no room for lost.

### Who trades on the book

Four kinds of owner place orders, all through the same reservation and matching path:

| Owner | Orders | Rest between steps? |
| --- | --- | --- |
| Company | a player's or an [NPC trader](glossary.md#npc-trader)'s `Place` | yes, until filled, cancelled or expired |
| Broker | its ladder, each [economic turn](glossary.md#economic-turn) | yes, until a requote replaces them |
| Employer | a region's made goods, down to a floor | no |
| Household | a region's needs and optional goods | no |

An employer's or a household's order fills what crosses it and gives back the rest in the same
settlement, its escrow or its reserved totes, so it is never issued an ID and a full side of the
book does not refuse it.

The employers' and households' rules are in [The regional economy](economy.md) and their prices in
[Prices](pricing.md#who-else-prices-orders). A ship's refuelling buys through `Trade::MakeBuyer`.
It walks the asks resting now, best first, buys as many totes as its budget reserves at the dearest
ask it takes, and rests nothing ([Travel and fuel](travel.md#refuelling)).

### Brokers

Each venue has one broker, by the venue's ID ([D-084](decision-ledger.md#d-084)). The initial state
seeds its `Stock` from the scenario's market `stock` for the venue, in totes, and its
`BrokerAccount` with the scenario's `brokerTreasury` credits, else `brokers.treasury`. Its stock and funds change only by what it buys
and sells. There is no hidden mint, so a broker that has spent its treasury stops bidding.

The `manifest.brokers` system requotes every broker on the last step of each economic turn, when
`(s + 1) % N == 0` for step `s` and a turn of `N` steps, after `manifest.economy`, so the quotes see
the turn's production and purchases. A requote reads and writes only its own venue's broker, account
and market, so each venue's ladders, and which of its orders stand, are worked out beside the others'
([threads](architecture.md#threads)); its retirements and new orders are then made venue by venue in
the scenario's order. The host
also quotes once as the initial state opens (`Trade::Quote`). For each good of its market, a broker
posts up to `kLevels` (4) asks and 4 bids, priced on its stock's curve about the good's native
price with `brokers.spreadBps` between the sides ([D-102](decision-ledger.md#d-102)). Its asks
offer only what it holds. Its bids spend only an equal share of its funds over the goods still to
quote, within its warehouse's room. A ladder its stock has not moved keeps its orders; the rest are
retired and posted afresh, so orders never pile up. The ladder's prices and sizes are in
[Prices](pricing.md#the-ladder).

### Market observations

The server holds the real books. Every player reads published reports of them, ten minutes late in a
star system a ship of theirs is in and half an hour late in any other, and sees the market live
wherever a ship of theirs is docked ([D-133](decision-ledger.md#d-133)).

**Published reports.** The world keeps one set of `World::Reports`. `manifest.observe` takes each
venue's report (`Trade::Capture`) once every `market.reportDelaySeconds` (10 minutes), the venues'
turns spread evenly over it, and as it does publishes the one it took the time before. So a report is
10 minutes old when it appears and 20 when the next replaces it. The ones published before it are kept
(`Reports::older`) until `market.farReportDelaySeconds` (30 minutes) after they were taken, a whole
number of the shorter delays, and the oldest, 30 to 40 minutes old, is what a player with no ship in
that system reads (`Markets::Find`). A ship between systems, on a lane, is in none. The set is saved,
since standing policies choose by it and a replay must choose alike; nothing is kept for each player.

**Live markets.** `World::MarketsFor` captures a live report for each venue a ship of the player's
company is docked at (`Ship::dockedAt`), in place of the published one, as it is asked. Being in
flight, nearby or waiting for a berth is not docked. Once the last ship leaves, the player reads the
published report again.

**Bought reports.** A company buys a venue's report with `Manifest.Trade.BuyReport`
([D-182](decision-ledger.md#d-182)): the venue's market as a ship docked there reads it, captured in the step
the command runs (`Trade::Capture`), for `market.reportPrice` (500) credits paid to the venue's account as
its fees are. It is refused `NotAuthorised` as a `Place` is, for a venue the scenario does not hold
`UnknownTarget`, for credits the company lacks `InsufficientFunds` and, while a ship of the company is docked
at the venue, which it reads live already, `AlreadyThere`; the credits are logged as a
[`report` activity](persistence.md#the-activity-log). The report is kept for the company
(`World::BoughtReports`, source `Bought`), one a venue, a new one replacing the last. The company's principal
reads it in place of the published report while it was observed later (`Markets::Find`), and the standing
policies read through the same path; once every published report of the venue a player may read is as new, the next step's
observation drops it (`Trade::kObserve`). Policies and NPCs buy none.

**What a report holds.** For each good of the venue's market, in the market's order:

- each side's best `World::kReportLevels` (4) prices still matching after the observed step, best
  first, with the totes resting at each: a broker's ladder;
- the volumes: the totes ships bought and sold there over the sales window, and over a day of them
  (`World::kDayWindows`). Only companies' cargo counts, not what employers and households trade with
  the broker, nor the stores a ship buys as it refuels;
- the last sale's step and price, however long ago, 0 for never sold.

The sales window is `market.salesWindowSeconds` (an hour), a whole number of steps, ending at the
observation; it is shorter for a market younger than that.

**What the player sees.** A player's [snapshot](glossary.md#snapshot-query) carries every venue's
report as `markets` (`Query::MarketView`). Each is `live` when a ship of theirs is docked there;
otherwise its age is the steps since `observed` (a bought report's source is `Bought`). Each also carries the
venue's fees as posted now ([stations](stations.md#saves-and-the-snapshot)). The Administrator's
snapshot carries none, having no fleet. The same boundary binds the standing policies and NPC
traders: they plan from what their owner sees and nothing else ([Standing policies](policies.md)).

**Fast-forward.** A report never wakes the world. When the host passes over quiet steps
([fast-forward](glossary.md#fast-forward)), the reports due in them are taken as they are passed, each
what its own step would have taken.

### Saves

Orders, warehouse receipts, forward contracts, auctions, loans, holdings, broker stocks, accounts, `Sales`, `Reports` and the companies' `BoughtReports` are all saved state. A load
refuses, among others:

- an order with no owner, venue or item, a limit or sequence of 0, a fee outside 0 to 10,000 basis
  points, or remaining totes of 0 or above its totes;
- a buy holding less than a credit of escrow for each remaining tote, or a sell holding any;
- a consignment that is not a company's sell with no expiry;
- a forward contract that names neither side or one company as both, is between companies or at a venue the world
  does not hold, has terms no offer could, or whose account holds other than its margins;
- a loan with terms none could be asked at, whose lender is its borrower, between companies the world does not hold, or
  whose receipt is not its borrower's and pledged for it; and a receipt pledged for no such loan;
- an auction that names no debtor, venue or item, or a company or venue the world does not hold, whose bid has no
  bidder or is not under the least next, or whose account holds other than its bid;
- a warehouse receipt that names no holder, venue or item, holds no totes or more than a warehouse, asks a price
  below 0, or is held by a company, or at a venue, the world does not hold;
- reserved totes that do not equal their owner's sell orders at that venue;
- sales or reports out of order, a report of a venue the world does not hold, or a report side of
  more than four prices, out of order, or with a price or totes not above 0;
- bought reports held by no company, of a venue the world does not hold, out of venue order or twice, not of
  source `Bought` or observed after the step saved at.

The full list of a load's checks is in [The hosted world](world.md#what-a-load-refuses).

## Using it

### From the console

On the trading scenario, a new player buys at the ask their live report shows, then rests a low
bid and cancels it. The console sends `Place` and `Cancel` through admission; the price is exact
decimal text per the item's unit (from `source/tools/console/tests/ManifestConsoleTests.cpp`):

```text
host trading
provision Ada "Ada Co"
step
observe Ada                                  # Phestos live, Briseis the published report
book VenueKaupangr ItemFurs               # the host's view of the book: the broker's ladder
trade buy Ada VenueKaupangr ItemFurs 2 <ask from the report>
step                                         # Manifest.Trade.Place: Succeeded
trade buy Ada VenueBreidablik ItemFurs 1 1
step                                         # a bid under the market rests as Order<n>
cancel Ada Order<n>
step                                         # Manifest.Trade.Cancel: Succeeded
```

`observe` prints each report as live, or stale with its age, for example
`VenueBreidablik: stale published report, observed 0.0 simulation minutes ago`, and each good as
`ItemFurs: bid 103.971304 (2 totes, 4 prices), ask ..., ships bought 0 totes (0 in the day) and sold 0
(0), never sold`. `book` is the
host's development view of every resting order and is refused when connected to a server. The
whole command set is in [The console](console.md#the-commands).

### From C++

A test admits a `Place` as the principal's next request and steps the world (after
`source/game/trade/tests/TradeTests.cpp`, whose `Hosted::Place` does this through the suites' `RunNext`):

```cpp
const Manifest::Command::Submitted submitted = requests.Submit(
    world, actor, Manifest::Trade::kPlace, Manifest::Trade::kVersion,
    Manifest::Trade::Place{"VenueKaupangr", "ItemFurs", Side::Buy, 3, 120'000'000});
world.Step();
const Result result = requests.Outcome(actor, submitted.sequence)->result;
```

The suite's first case is a worked fill. A tote of furs is 18.75 furs (150 a cubic metre over 8).
Bea rests 2 totes at 100 credits. Ada bids 120 for 3: 2,250 a tote and a fee of 9, so 6,777 in
escrow. Two totes fill at Bea's 100: a gross of 3,750 and a fee of 15 from each side to the venue.
Bea is credited 3,735 and Ada's escrow falls by 3,765. One tote rests with 3,012 in escrow, which
Ada's cancel gives back. Credits and totes are conserved throughout.

### Tuning

The book's values are in `data/tuning/balance.yaml`:

```yaml
market:
  listingFeeBps: 40          # from each side of a fill (D-083)
  orderLifeSeconds: 86400    # a resting order's life: one simulation day (D-085)
  salesWindowSeconds: 3600   # a report's volumes cover the hour before it, and 24 of them
  reportDelaySeconds: 600    # a market's report is seen in its system ten minutes after it is taken
  farReportDelaySeconds: 1800 # and everywhere else half an hour after
  consignmentFeePerToteDay: 20 # credits a listed tote pays each day (D-171)
  consignmentMarketTotes: 2000 # a market lists at most this many totes, in all
  consignmentCompanyTotes: 200 # and one company at most this many of them; receipts' totes count (D-191)
  reportPrice: 500           # credits for a venue's market as a docked ship reads it (L20, D-182)
  forwardMarginBps: 2000     # each side's margin on a forward contract, a share of its price (L21, D-192)
  forwardMostDays: 30        # and the furthest ahead one is due
  auctionDays: 3             # days an auction is open past the one it begins on (L24, D-193)
  auctionReserveBps: 5000    # its least first bid, a share of the goods' base price
  auctionRaiseBps: 500       # and how far each bid must pass the last
  loanMostDays: 30           # the most days a loan against a receipt runs (L22, D-194)

brokers:
  treasury: 1000000          # each broker's starting account, in credits (D-084)
  spreadBps: 1000            # its asks and bids 10% apart about the native price
```

## Limits and open work

- No market or immediate-or-cancel orders; the acceptance scenarios have not needed them.
- A tote is too coarse for the densest goods: gold never trades until cases land
  ([L32](kanban/01-to-do/economy/p5-ft-l32-cases-for-high-value-goods.md)).
- Freight contracts have no NPC bids on them, and a carrier cannot insure the goods: raiders may take them
  ([travel: raiders](travel.md#raiders)), and the bond pays the shipper.
- Consignment's fee is the tuning's one rate, not the
  warehouse owner's ([D-098](decision-ledger.md#d-098)).
- A loan is one lender's, for a whole receipt, repaid whole with all its interest: no instalments, no saving by repaying
  early, no loan sold on, and no NPC lends.
- No NPC bids at an auction, one closes at its hour however late the last bid, and nothing is sold as salvage: what
  raiders take ([L23](kanban/03-done/economy/p4-ft-l23-cargo-insurance.md)) is gone from the world.
- A bought report is one company's, not shared with its principal's others, and is a venue's whole market:
  there is no cheaper report of one good.
- A warehouse receipt is sold whole at a price its holder names, never split nor on the order book; its storage
  fee is the consignment's.
- A forward contract is delivered whole, by one receipt, and neither side can sell its place in one. A delivery is
  the seller's to make: one due is not taken from its receipts by itself.
- Open market services on the book: escrow between players
  ([L25](kanban/01-to-do/economy/p5-ft-l25-escrow-and-letters-of-credit.md)) and options and futures ([L17](kanban/01-to-do/economy/p5-ft-l17-options-and-futures.md)); see
  [The economy: open plans](economy-and-development-plan.md).
- Policy scripts that read reports ([L39](kanban/01-to-do/players-tools/p6-ft-l39-policy-scripts-in-wasm.md)).

## Decisions

The decisions are under
[Orders, brokers and market observations](decision-ledger.md#orders-brokers-and-market-observations)
in the ledger. The key ones:

- [D-083](decision-ledger.md#d-083): orders priced per authored unit, a fill's gross the price
  times the units; its whole-IBC count superseded by D-087.
- [D-084](decision-ledger.md#d-084): one broker a venue with its own account and stock, requoting
  each turn, no mint; its fixed quote superseded by D-102.
- [D-085](decision-ledger.md#d-085): a day's order life, 64 fills a pass, 64 resting orders a side.
- [D-087](decision-ledger.md#d-087): goods counted in totes.
- [D-131](decision-ledger.md#d-131), [D-133](decision-ledger.md#d-133): published reports, ten minutes
  late in a ship's system and half an hour elsewhere, with ships' volumes; no reports for the
  Administrator.
- [D-102](decision-ledger.md#d-102): the broker's curve and ladder.
- [D-171](decision-ledger.md#d-171): consignment listings, their caps and daily fee.
- [D-174](decision-ledger.md#d-174): freight contracts, carried and paid on a tender's lifecycle.
- [D-191](decision-ledger.md#d-191): warehouse receipts, issued, stored, sold whole and collected.
- [D-192](decision-ledger.md#d-192): forward contracts, offered, accepted, delivered by receipt or settled by margin.
- [D-193](decision-ledger.md#d-193): auctions of seized goods, bid for in the open, the debt paid from the best bid.
- [D-194](decision-ledger.md#d-194): loans against receipts, lent by any company, the goods the lender's on default.
- [D-182](decision-ledger.md#d-182): paid price reports, the venue's market as a docked ship reads it, for a
  price, read until a published report is as new.

How the book was built is in the records:
[order and settlement contract](history/stage-4-trading-plan.md#order-and-settlement-contract),
[W03](history/stage-4-trading-plan.md#delivered-w03-2026-11-20),
[W07](history/stage-4-trading-plan.md#delivered-w07-2026-11-20),
[W15](history/stage-4-trading-plan.md#delivered-w15-2026-11-20),
[L28](history/stage-4-trading-plan.md#delivered-l28-2026-11-21) and the
[market information plan](history/market-information-plan.md).

## Source

| Part | Where |
| --- | --- |
| Commands, systems, money rules, `Capture`, `MakeBuyer`, `Quote`, `Publish` | `source/game/trade/include/manifest/trade/Trade.h`, `source/game/trade/src/Trade.cpp` |
| `Order`, `Warrant`, `Forward`, `Auction`, `Loan`, `Side`, `Holding`, `Stock`, `Broker`, `Sales`, `Report`, `Reports`, `Line`, `Level`, `Paid` | `source/game/world/include/manifest/world/State.h` |
| A load's checks | `source/game/world/src/State.cpp`, `source/game/world/src/Identities.cpp` |
| `MarketView`, `OrderView`, `WarrantView`, `ForwardView`, `AuctionView`, `LoanView` | `source/game/query/include/manifest/query/Query.h` |
| Console `trade`, `cancel`, `receipt`, `forward`, `auction`, `loan`, `book`, `observe` | `source/tools/console/ManifestConsole.cpp` |
| Freight contracts | `source/game/procurement/include/manifest/procurement/Freight.h`, `source/game/procurement/src/Freight.cpp`, `World::Freight` in `State.h` |
| Tests | ctest `procurement` (freight), `trade` (`TradeTests.cpp`: matching, refusals, limits, brokers, expiry, consignment, receipts, forward contracts, auctions, loans, reports, saves), `query`, `console`, `fixture` (`source/test/FixtureTests.cpp`) |

The module also raises `Trade::Consumed` as whole totes leave the world (households, projects, life
support, reaction mass), as a raid does for what it takes (`World::Consumed`, the same type): an event
for presentation and the goods ledger, not state.
