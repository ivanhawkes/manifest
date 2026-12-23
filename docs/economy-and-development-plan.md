# The economy: open plans

This document holds the economy's open work: what the user has selected but nobody has built, and
what is still to be chosen. It is written for developers, designers and modders planning the next
economic features.

What is built is documented elsewhere, and this plan only links to it:

| Built | Where |
| --- | --- |
| Households, needs, production batches, payroll, wage tax, health and happiness | [The regional economy](economy.md) |
| Each region's wage-tax rate, set by its governor's player or steered by the AI (L29) | [The regional economy: a region's wage tax](economy.md#a-regions-wage-tax) |
| Orders, brokers, matching, expiry and market observations | [Orders, brokers and market observations](trading.md) |
| Decimal prices, the native price, the broker's curve and its ladder | [Prices](pricing.md) |
| Regions, governors, public projects, tenders and the Bronze project | [Regions, governors and public projects](governance.md) |
| Docking and berth fees, arrears and seizure | [Stations](stations.md) |
| A company's holdings at a venue's warehouse and its ship's hold | [Companies, ships and cargo](companies.md) |
| Standing policies, a job's route estimate and NPC traders | [Standing policies and NPC traders](policies.md) |

Planetary development is planned in its own document,
[planetary development, corporate power and the frontier](planetary-development-plan.md): the core
and the frontier, resource exploitation and its real-time concession
([L06](planetary-development-plan.md#l06-resource-exploitation-concessions-and-colonies);
the 72-hour term is
[selected there](planetary-development-plan.md#selected-the-exploitation-concession)),
ports, corruption, acquisition and influence.

Each section below is one piece of open work, headed with its [task ID](glossary.md#task-id), whose
card in the [kanban](kanban/README.md) gives its place in the queue and what it waits for.
Each section says what the work is for, then what is **Selected** (decided by the user, to be built
as written) and what is **Open** (to settle before or while it is built). Every number is a starting
value for tuning, not a balance result ([scope](scope.md)).

The market services build on one another, and consignment storage is their foundation. The
diagram shows which task each one needs first, as the delivery order records it.

```mermaid
flowchart LR
    L16["L16 Consignment storage"] --> L19["L19 Warehouse receipts"]
    L16 --> L21["L21 Forward contracts"]
    L16 --> L22["L22 Loans against stored goods"]
    L16 --> L24["L24 Auctions"]
    L21 --> L17["L17 Options and futures"]
    L16 --> L17
    L18["L18 Freight contracts"]
    L20["L20 Paid price reports"]
    L23["L23 Cargo insurance"]
    L25["L25 Escrow and letters of credit"]
```

## L49 The physical chain

<a id="the-physical-chain-no-task-yet"></a>
<a id="credits-title-and-custody"></a><a id="brokers-and-merchant-income"></a>

Goods in Manifest are physical: they exist somewhere, and moving them takes a ship, time and
capacity. Credits are not: an authorised payment settles at once, at any distance
([D-020](decision-ledger.md#d-020)). The chain from a planet's ground to its consumers is only
partly built. Today an employer's finished batch appears in its holding at its venue's warehouse,
households buy their goods at that venue, and companies carry their own goods between venues
([the regional economy](economy.md), [companies](companies.md)). There is no extraction, no
surface or orbital haul, and no charge for handling goods in a warehouse. Queue:
[L49](kanban/01-to-do/economy/p7-ft-l49-the-physical-chain.md).

The diagram shows the whole selected chain. The middle three steps (warehouse, ship, warehouse)
are built; the ends are not.

```mermaid
flowchart LR
    R["Remaining resources"] --> M["Extraction stock"]
    M --> H["Surface and orbital haul"]
    H --> A["Origin station warehouse"]
    A --> S["Trader's ship"]
    S --> B["Destination station warehouse"]
    B --> L["Local delivery"]
    L --> I["Industry, households or projects"]
```

**Selected**

- Every arrow is an operation that checks capacity, time and ownership, and saves its progress.
  Surface vehicles and shuttles may be abstracted into transport [jobs](glossary.md#job), but each
  job's source debit, goods in transit, receipt, timing and capacity stay explicit.
- Extracted output starts in the operation's local store. Only stock delivered to a station's
  warehouse can be offered there by a [broker](glossary.md#broker). Industry consumes inputs where
  it is and puts its output there; transport never creates or duplicates goods.
- Delivery to an orbital warehouse does not meet a surface factory's input until the surface
  delivery has happened.
- A deposit has remaining reserves apart from its extraction rate. High abundance is not unlimited
  extraction, and industrial capacity does not create missing raw inputs. Production capacity
  limits new output per period; it does not cap sales of stock made earlier.
- [Title and custody](glossary.md#title-and-custody) stay separate: a warehouse can hold many
  owners' goods, and buying from a broker transfers title to goods where they lie. The buyer must
  still load them onto a docked ship.
- Merchant income is the broker's spread plus separate warehouse handling charges at both ends of a
  journey ([D-021](decision-ledger.md#d-021)). The proposed trader charge points are origin load-out
  and destination receipt. Each charge goes to the operator that provides the service, once. A
  change of owner inside one warehouse is not a load-out and a load-in.
- Where the owner, broker, warehouse operator and governor are one company, a charge between them
  moves no credits; an internal charge cannot mint wealth.
- The same goods cannot back two commitments (a broker's offer, a public project and a ship's load).
  Stock and capacity are reserved when the commitment is made.

**Open**

- Extraction beyond a frontier concession's project: L06 built its rate, depletion and upkeep, its haul
  abstracted ([economy](economy.md#frontier-concessions-and-extraction)); labour and a real haul remain.
- The surface and orbital transport jobs' capacity, timing and cost, and who runs them.
- Each handling charge's rate, basis and payer for every leg, including a producer's inbound
  handling and the final local collection. Charges are set by their owner
  ([D-098](decision-ledger.md#d-098)).
- Whether a public supply contract's price includes handling, and which delivery point passes
  ownership to the region and triggers payment.
- Third-party custody: one company's goods carried in another's ship (freight, built as
  [L18](#l18-freight-contracts)).

## L50 Recipe production

<a id="recipe-production-no-task-yet"></a><a id="first-tech-example-bronze-metallurgy-selected"></a>

A [recipe](glossary.md#recipe) turns inputs into outputs at a [facility](glossary.md#facility).
The Bronze project already unlocks `RecipeBronze` in one region's [knowledge](glossary.md#knowledge)
([governance](governance.md)), and an employer works a recipe for a market row that names it
([recipes](economy.md#recipes)). What is left is a shipped row that does, and cancelling a batch.
Queue: [L50](kanban/01-to-do/economy/p8-ft-l50-recipe-production.md).

**Selected**

- `RecipeBronze` takes 9 [totes](glossary.md#tote) of `ItemCopper` and 1 of `ItemTin` and makes
  10 totes of `ItemBronze` (`recipes` in `data/tuning/balance.yaml`;
  [D-029](decision-ledger.md#d-029), [D-101](decision-ledger.md#d-101)).
- Every batch needs fresh inputs, physically present, and an operational workshop. Knowledge
  survives the workshop's loss; production does not.
- A recipe's gross wage bill is a share of the value it adds, fixed for the batch and reserved with its
  inputs.
- Cancelling a batch pays the wages earned so far, rounded up once to whole credits and capped at
  the reservation, less what was already paid, and releases the rest.
- The content check must find dependency cycles across recipes, facilities, resources and
  transport: a region must never need a material only its own locked technology makes, unless an
  external supplier it can reach has it.

**Open**

- What interrupts or cancels a batch. Nothing in the game stops a workshop yet.
- The workshop's construction and operating costs.

## L16 Consignment storage

<a id="consignment-storage-selected-2026-11-19"></a>

A ship owner unloads goods into a market's warehouse and lists them for sale there, keeping title.
The ship goes on trading while the goods wait for a better bid. Built 2026-12-12 as
[L16](kanban/03-done/economy/p3-ft-l16-consignment-storage.md); decided in [D-072](decision-ledger.md#d-072) and
[D-171](decision-ledger.md#d-171), how it works in [trading: consignment](trading.md#consignment).

**Selected**

- The market is the goods' custodian; a buyer's [fill](glossary.md#fill) transfers title.
- A consignment listing is a resting sell [order](glossary.md#order) backed by the warehoused goods,
  not the hold. No order life expires it: it rests until it fills or its owner withdraws it.
  Unsold goods are collected onto one of the owner's docked ships.
- Each market caps the warehouse space it gives to consignment, and each ship the space it may
  take. A deposit past either cap is refused whole.
- The market charges a modest storage fee by the space the goods take, while they are stored. It is
  the market owner's income, apart from a fill's listing fee and the broker's spread
  ([D-021](decision-ledger.md#d-021)). The warehouse's owner sets it
  ([D-098](decision-ledger.md#d-098)).
- Goods are held in whole totes ([D-087](decision-ledger.md#d-087)), so space is counted in totes.

**Settled** (best guesses, accepted by the user on 2026-12-13 to tune later)

- The fee is 20 credits a tote a day, taken on each day's last step from the owner's account, and the
  same at every market; an owner who cannot pay has the listing withdrawn, its goods back in the warehouse
  to load, with no arrears.
- A market lists 2,000 totes and one company 200 of them; both are tuning, uniform for every market, and
  counted apart from brokers' and facilities' stock. The ship's cap is that company share, a ship's hold
  already bounding what it unloads.
- A listing is repriced by cancelling and listing again; withdrawing and loading cost nothing.

**Open**

- The warehouse owner setting its own fee ([D-098](decision-ledger.md#d-098)), and caps authored for each
  venue.

## L18 to L25 Further market services

<a id="further-market-services-selected-2026-11-19"></a>

Real commodity markets offer services beyond buying and selling. The user selected eight on
2026-11-19 ([D-074](decision-ledger.md#d-074)). Each has its rules settled, and its fit with the
game checked, before its row begins. Considered and set aside: quality grades and assays (goods
have no quality), swaps and other financial products (complexity with nothing for a ship to do),
and a central clearing house (needed only if futures go ahead).

### L18 Freight contracts

A trader posts cargo to be carried between venues, and ship owners bid to carry it for a fee. A
ship gets work without the capital to buy cargo. Built 2026-12-12 as
[L18](kanban/03-done/economy/p3-ft-l18-freight-contracts.md); decided in [D-074](decision-ledger.md#d-074) and
[D-174](decision-ledger.md#d-174), how it works in [trading: freight contracts](trading.md#freight-contracts).

- **Selected:** the cargo keeps its owner while a carrier has custody of it; the carrier sets its
  own rates ([D-098](decision-ledger.md#d-098)).
- **Settled** (best guesses, accepted by the user on 2026-12-13 to tune later): a tender's lifecycle with the shipper in the
  region's place, so posting, bidding, the bond, delivery windows and their bounds are the tender tuning's; the
  carrier needs the tender's bond rate of its fee, never the goods' price; a failed delivery forfeits the bond's
  share to the shipper and returns the goods to the origin.
- **Open:** NPC carriers bidding on it; a carrier's
  own rates posted ahead of a bid; cargo lost in carriage (insurance is [L23](#l23-cargo-insurance)).

### L19 Warehouse receipts

Consigned goods carry a tradable title, so they are sold where they lie and the buyer collects
them later. Queue: [L19](kanban/03-done/economy/p4-ft-l19-warehouse-receipts.md).

- **Built (2026-12-22, [D-191](decision-ledger.md#d-191)):** a receipt is sold whole at its holder's price, and
  whoever holds it pays the consignment's storage fee each day; see
  [trading: warehouse receipts](trading.md#warehouse-receipts).
- **Open:** a receipt split, sold on the book or put to auction by its holder. It is pledged for a loan as
  [L22](#l22-loans-against-stored-goods) built.

### L20 Paid price reports

Fresher market information, sold over the delayed [observations](glossary.md#observation) players
already have ([trading](trading.md)). The report is also the reference price contracts settle
against. Queue: [L20](kanban/03-done/economy/p4-ft-l20-paid-price-reports.md).

- **Built (2026-12-13, [D-182](decision-ledger.md#d-182)):** the venue sells its market as a docked ship reads
  it, for `market.reportPrice` credits, and a company reads it in place of an older published report; see
  [trading: bought reports](trading.md#market-observations).
- **Open:** a report of one good, and the report as the reference price contracts settle against.

### L21 Forward contracts

A promise between two parties to deliver a quantity at a venue by a given time at a set price:
futures without an exchange or daily settlement, and a step towards
[options and futures](#l17-options-and-futures). Queue: [L21](kanban/03-done/economy/p4-ft-l21-forward-contracts.md).

- **Built (2026-12-23, [D-192](decision-ledger.md#d-192)):** each side holds a fifth of the price as margin, the
  seller delivers a warehouse receipt by the due step, and a side that fails forfeits its margin to the other; see
  [trading: forward contracts](trading.md#forward-contracts).
- **Open:** a side sold on to another company, and a reference price to settle in cash against
  ([L17](#l17-options-and-futures)).

### L22 Loans against stored goods

Credits lent against warehoused goods at interest, the lender keeping the goods on default. Queue:
[L22](kanban/03-done/economy/p4-ft-l22-loans-against-stored-goods.md).

- **Selected:** interest is capped by the game's usury limit, `charges.maxArrearsRateBps` in
  `balance.yaml` ([D-098](decision-ledger.md#d-098)).
- **Built (2026-12-23, [D-194](decision-ledger.md#d-194)):** any company lends against a warehouse receipt as its holder
  asks, for up to 30 days, and the receipt is the lender's on default; see
  [trading: loans against receipts](trading.md#loans-against-receipts).
- **Open:** NPC lenders, and a limit on what is lent by the goods' worth.

### L23 Cargo insurance

A policy a trader buys that pays claims on cargo lost. Done: [L23](kanban/03-done/economy/p4-ft-l23-cargo-insurance.md).

- **Built (2026-12-23, [D-195](decision-ledger.md#d-195)):** raiders may take a share of a ship's cargo on a cruise,
  with no combat, and one insurer covers it for a journey or for every one ([travel: raiders](travel.md#raiders)).
  (The insurance and piracy effects in the [sandbox](sandbox.md) are not the hosted world's.)
- **Open:** several insurers, a company's own, and escorts or routes that lower the risk.

### L24 Auctions

Sales of goods left with unpaid storage fees, seized cargo and salvage. Queue:
[L24](kanban/03-done/economy/p4-ft-l24-auctions-of-seized-goods.md).

- **Built (2026-12-23, [D-193](decision-ledger.md#d-193)):** an open auction of the goods in unpaid storage, and of the
  seized cargo the venue's live bids would not take, the debt paid from the best bid; see
  [trading: auctions](trading.md#auctions).
- **Open:** NPC bidders, and salvage, once the world can lose cargo ([L23](#l23-cargo-insurance)).

### L25 Escrow and letters of credit

Trust between players who trade with each other directly, once play is multiplayer. Queue:
[L25](kanban/01-to-do/economy/p5-ft-l25-escrow-and-letters-of-credit.md).

- **Open:** the terms; it waits for direct player trading.

## L17 Options and futures

<a id="options-and-futures-stretch-goal"></a>

A stretch goal ([D-073](decision-ledger.md#d-073)): derivative contracts on a market's goods. A
future is an obligation to deliver or take a quantity at the venue at a set time and price. An
option is a right, bought for a premium, to buy (a call) or sell (a put) at a strike price by its
expiry. Queue: [L17](kanban/01-to-do/economy/p5-ft-l17-options-and-futures.md).

**Selected**

- It comes after consignment ([L16](#l16-consignment-storage)), through whose warehouse physical
  delivery would settle, and after forward contracts ([L21](#l21-forward-contracts)), the same
  promise without an exchange.

**Open**

- Physical or cash settlement, and the reference price at settlement.
- Margin and collateral, so that a promise made far ahead never fails for want of what it trades,
  as a fill never does today.
- Default and liquidation; who writes contracts (players, brokers, NPCs) and whether the venue
  clears them.
- How saves, replay and market observations treat open contracts.

## L30 Regional debt and the merchant and banking classes

A region whose funds fall short can still feed its people by buying on credit, and whoever holds
that debt gains power over the region. Queue: [L30](kanban/01-to-do/economy/p5-ft-l30-regional-debt-and-banking.md).

**Selected** ([D-099](decision-ledger.md#d-099))

- A region's households and treasury may buy their essentials beyond their funds, at their venue's
  market. The unpaid part is a debt to the seller or a lender.
- The creditor charges interest daily at its own rate, up to the usury limit
  (`charges.maxArrearsRateBps`, [D-098](decision-ledger.md#d-098)). A government can carry its
  people through bad times, and can also spiral into debt it cannot pay.
- A merchant class of trading companies, players' and NPCs', sells to regions on credit; a banking
  class lends to regions and companies. Both control regions indirectly through debt.

**Open**

- What debt gives its holder: priority of repayment, collateral, concessions, influence over the
  governor.
- What default does.
- The evidence: a region fed through a shortage on credit, and one spiralling into debt it cannot
  pay.

## L31 The power grid, compute and the AI economy

<a id="power-grid-compute-and-the-ai-economy-selected-2026-11-21"></a>

The later ages run on power and compute. A region's industry grows only as far as its power plants
and data centres let it, which keeps a high-tech region buying fuel and chips. Queue:
[L31](kanban/01-to-do/economy/p5-ft-l31-the-power-grid-and-the-ai-economy.md); decided in [D-103](decision-ledger.md#d-103).

**Selected** (all ten proposals, the user's, 2026-11-21)

1. **Power is a regional balance, not cargo.** A region's operational plants give it generating
   capacity; its facilities and population draw on it. Each
   [economic turn](glossary.md#economic-turn) compares them. In a shortfall households are served
   first, then factories, then data centres, the rest slowing in proportion and happiness
   falling. Plants burn fuel bought at the market, so growing industry raises fuel demand and
   price.
2. **Compute is a regional quantity too.** Server farms turn power, servers and cooling into
   compute; AI labs turn compute into the region's AI capability, which speeds its research and
   automation. Building in the AI Age needs that capability.
3. **New capacity is a public project.** As demand nears capacity, the governor tenders a power
   plant at a budget priced by need, as any [project](glossary.md#project)
   ([governance](governance.md)).
4. **Power goods:** turbine sets (Industrial); transformers and switchgear, high-voltage cable and
   reactor components (Post-industrial); wind turbines, power electronics, inverters and rectifiers
   (Information); superconductor tape (AI); fusion reactor cores (Space Colonisation).
5. **Chip and AI goods:** high-purity quartz (Stone); polysilicon and rare-earth ore
   (Post-industrial); gallium, photoresist and specialty gases, circuit boards, logic chips, rack
   servers, data-centre cooling, optical fibre and lithography tools (Information); high-bandwidth
   memory and AI server racks (AI).
6. **Production skills:** power generation, electrical engineering, nuclear engineering, chip
   fabrication, electronics assembly, data-centre operation, robotics, and fusion engineering.
7. **Technologies:** electrification and nuclear fission (Post-industrial); integrated circuits
   (Information); advanced lithography, machine learning at scale and superconductors (AI); fusion
   power (Space Colonisation).
8. **Power plants:** coal (Industrial); gas and nuclear (Post-industrial); solar farm, wind farm and
   grid battery storage (Information); fusion (Space Colonisation).
9. **Industry:** smelter, steel mill, chemical plant, refinery, polysilicon plant, chip fab,
   electronics factory, battery factory, turbine works and robot factory.
10. **Compute facilities:** server farm and AI lab.

It also uses goods that already exist: silicon wafers, AI accelerators (`ItemProcessors`),
batteries, solar panels, robots, reactor fuel, uranium, natural gas, coal, helium-3, copper wire,
neodymium, lithium, cobalt and graphite. Prices follow supply and demand
([D-102](decision-ledger.md#d-102), [prices](pricing.md)).

**Open**

- Each new good's price from real-world quotes, as the existing goods' are, its unit and density.
- Each facility's inputs, outputs, power draw, workforce and construction recipe; each plant's
  capacity and fuel use; households' draw per person.
- The shortfall's effect sizes; compute's and AI capability's units and what capability unlocks.
- The governance fixture's power scenario. The evidence: a region growing into a shortfall,
  tendering a plant and recovering, and an AI-Age region's growth held back by compute.

## L32 Cases for high-value goods

<a id="cases-for-high-value-goods-selected-2026-11-21"></a>

A tote, an eighth of a cubic metre ([D-087](decision-ledger.md#d-087)), is too coarse for the
densest value. A tote of gold is 77,644 troy ounces, some 289 million credits at its base price, so
no broker, maker or company in the opening scenarios can fund one and gold never trades. Queue:
[L32](kanban/01-to-do/economy/p5-ft-l32-cases-for-high-value-goods.md); decided in [D-104](decision-ledger.md#d-104).

**Selected**

- A smaller container, the **case**, about a litre (a hundred and twenty-fifth of a tote), carries
  gold, the other precious metals, gems and luxury goods (gold watches, jewellery, fine art).
- Each item names its container, tote or case, and is held, moved, ordered, quoted and laddered in
  it; its price stays per unit. A case of gold is about 620 ounces, some 2.3 million credits.
- A hold's and a warehouse's capacity counts cases against totes by volume.
- Some goods stay out of a new player's reach on purpose: gold even by the case, and tin, a tote of
  which costs more than a new company's `company.startingCredits` (25,000), until a few runs have
  paid for it.
- The evidence: a case of gold bought, carried and sold, and a tote good unchanged.

**Open**

- The case's exact size, and whether it needs a secure hold fitting.
- Its handling and insurance ([L23](#l23-cargo-insurance)).
- How brokers [ladder](glossary.md#ladder) a case good.

## L33 Regions by kind of world

<a id="regional-staple-self-sufficiency-selected-2026-11-21"></a>

Where a region's staples come from depends on what kind of world it is, and the shortfalls between
regions are the trade. Queue: [L33](kanban/01-to-do/economy/p5-ft-l33-regions-by-kind-of-world.md); decided in
[D-105](decision-ledger.md#d-105).

**Selected**

| Kind of world | Its staples |
| --- | --- |
| Developed, governed | Nearly self-sufficient: a surplus of a complementary grain and legume (together a complete protein), deficits in the others, the total near its need (about 100% to 110%). |
| Undeveloped | Short, perhaps half to four fifths of its need, growing into sufficiency as its infrastructure and technology advance (irrigation, ploughs, fertilisers). |
| Ruined, advanced | Short for good through pollution, soil erosion and depleted soil, until remediation projects win some back. |
| Resource (mining and other colonies) | Little or no food of its own: it imports its food, and the little water it cannot recycle (2026-12-08). |

The scenarios already follow these kinds. In `data/scenarios/trading.yaml` Phestos Highlands grows rice
and lentils and Briseis Coast wheat and chickpeas; Phestos Deeps and Briseis Saltworks are mining colonies
growing none. In `data/scenarios/governance.yaml` Glaukos's regions grow their staples and Cassiopea
sells tin. L33 applies the kinds to regions generated as they are spawned.

**Open**

- Each kind's ranges. The trading fixture's developed regions grow half again their need (its
  header comment), above the 100% to 110% selected.
- The remediation projects of ruined worlds, and the projects that grow an undeveloped world into
  sufficiency. It waits for L06 and [L31](#l31-the-power-grid-compute-and-the-ai-economy).
- The evidence: each kind's staple balance, and an undeveloped world growing into it.

## Long-run circulation (no task yet)

Manifest's money is fixed: only declared starting balances and each new company's starting credits
enter the world, and wages, taxes, purchases and fees move existing credits
([the regional economy](economy.md)). Merchant income lets the rich buy more infrastructure, which
is the accumulation the game is about ([scope](scope.md)), but large cuts can also drain producers,
public budgets and traders until nothing trades.

**Selected**

- No periodic issuance, bailout or hidden refill of any account in the first scenarios. A public
  budget may pause when it is exhausted.
- Every purchase has a funded buyer and every charge one beneficiary. Missing demand is never
  hidden with teleported trades or minted broker accounts.
- There is no win condition and no automatic reset.

**Open**

- Measure circulation over long zero-client runs (turnover, concentration, depleted reserves,
  stranded stock, broker liquidity, project bottlenecks, payroll shortfalls), past the fixture's
  eight days, before promising days or months of idle play.
- Any continuing currency source for later scenarios, and what funds players joining or systems
  being added. Each needs its own decision, informed by that evidence.

## Decisions

The decisions behind these plans are in the
[decision ledger](decision-ledger.md#the-regional-economy):
[D-020](decision-ledger.md#d-020), [D-021](decision-ledger.md#d-021),
[D-029](decision-ledger.md#d-029), [D-072](decision-ledger.md#d-072) to
[D-074](decision-ledger.md#d-074), [D-098](decision-ledger.md#d-098),
[D-099](decision-ledger.md#d-099), [D-103](decision-ledger.md#d-103) to
[D-105](decision-ledger.md#d-105). How the economy's design was reached is history:
[planning, 2026-11-15](history/planning-2026-11-15.md) and [Stage 4](kanban/00-epics/foundation/p2-ep-s4-the-network-and-stage-4-trading.md).