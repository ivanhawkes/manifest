# Stations: berths, life support and charges

A [station](glossary.md#station) is where a ship docks, trades and is kept alive. This document
covers what a station does for a docked ship and what it charges for it: the
[berth](glossary.md#berth) the ship lands on, the [life support](glossary.md#life-support) the
ship draws on, docked and away, and the fees, [arrears](glossary.md#arrears) and
[seizure](glossary.md#seizure) that make holding a ship at a station cost money. These rules give
a lone trader a running cost from the first step, so a ship that sits idle, or flies too far on
its own supplies, loses credits.

The docks themselves (berth classes, the way in, the clamp, the queue) are Jettison's: see
[Jettison's docks](../../jettison/docs/docks.md). Journeys are in [travel](travel.md); the
standing jobs that pay these charges are in [policies](policies.md).

## Concepts

| Term | Meaning |
| --- | --- |
| [Venue](glossary.md#venue) | A market at a station (`Content::VenueDefinition`). Its operator is an [organisation](glossary.md#organisation); its fees and its pricing level are saved on its market entity. |
| [Berth](glossary.md#berth) and [pad class](glossary.md#pad-class) | A berth is a landing place on the station's [platform](../../jettison/docs/glossary.md#platform). Its class is a Jettison [berth class](../../jettison/docs/glossary.md#berth-class), authored in `data/docks/pads`, `shuttle` to `titan` ([D-058](decision-ledger.md#d-058)). |
| [Fee class](glossary.md#fee-class) | The pad class a ship is charged by: the berth class its hull's [vehicle](../../jettison/docs/glossary.md#vehicle) definition names (`Content::FeeClass`), the smallest it fits, whichever berth it is given. The starter is a `skiff`. |
| [Life support](glossary.md#life-support) | Oxygen and carbon-dioxide scrubbing for a ship's occupants. A docked ship may be connected to the station's; otherwise it draws on its own. |
| Connection | One of a venue's `lifeSupportCapacity` places on its life support. A connected ship uses none of its own supplies. |
| [Oxygen tank](glossary.md#oxygen-tank) | One tank of the ship's installed oxygen bank, of the type and number its hull's `oxygenBank` gives (`data/ships/hulls.yaml`, `data/ships/oxygen-tanks.yaml`), outside the trade hold. |
| [Cartridge](glossary.md#cartridge) | One scrubber cartridge installed in the ship, holding occupant-days of scrubbing; a fresh one holds `lifeSupport.cartridgeOccupantDays`. |
| Opened tote | A [tote](glossary.md#tote) of oxygen or cartridges opened to resupply the ship. It stays in the hold, taking its tote of room, until used up, and cannot be sold or unloaded. |
| Fees | A venue's posted charges (`World::Fees`): a docking fee and an hourly berth fee for each pad class, a berth fee for each connected occupant-hour, and the yearly interest rate on arrears. |
| [Pricing level](glossary.md#pricing-level) | An AI-run venue's fees as a share of the defaults, in basis points (`World::Pricing`), moved once a day by its occupancy. |
| [Arrears](glossary.md#arrears) | What a docked ship's company could not pay of its berth fees, or owes for its hull's repair ([D-156](decision-ledger.md#d-156)) (`World::Arrears`): owed to the venue, growing by daily interest, and holding the ship until paid. |
| [Seizure](glossary.md#seizure) | The venue selling a ship's cargo at its live bids to pay arrears that have stood too long. |

## How it works

### Where it runs in the step

Five systems run after `manifest.travel` has settled which ships are docked where. The order
below is part of the [step, in order](architecture.md#the-step-in-order), whose table is the
canonical one; each system declares its edge, so none depends on registration order.

```mermaid
flowchart LR
    T["manifest.travel<br/>each step"] --> L["manifest.lifeSupport<br/>each step"]
    L --> P["manifest.pricing<br/>each day's last step"]
    P --> R["manifest.ports<br/>a port's deadline, work done or takings"]
    R --> B["manifest.berths<br/>each hour's last step"]
    B --> S["manifest.seizure<br/>each day's last step"]
    S --> O["manifest.observe"]
```

The diagram shows the five systems in the order they run and how often each does its work; the ports'
is under [port construction](#port-construction). A
simulation hour and day are counted in fixed steps from the world's clock, so a day's last step is
also an hour's last step: pricing, then the berth fee, then seizure all run in it.

Each system also tells the scheduler when it next has work, so a
[fast-forward](glossary.md#fast-forward) passes over the steps between. Life support draws every
passed step's use exactly as stepping would, and wakes only when a connection would be made or
lost. Pricing wakes on each day's last step, the berth fee on each hour's last while any ship is
docked or any company owes a [fine](companies.md#fines-owed), and seizure on each day's last while any ship owes arrears.

### Station life support

A ship's `World::LifeSupport` holds the oxygen left in each tank, in its hull's order, the
occupant-days left in each cartridge, and the venue it is connected to, empty while it is on its
own.

Each step, `manifest.lifeSupport` takes the ships in entity order and does three things:

1. A ship no longer docked where it is connected lets go of the connection.
2. A docked, unconnected ship is connected while its venue has a connection free. A ship docked
   at a full venue waits on its own supplies; one freed by a departure is taken in the same step.
3. Every unconnected ship draws one step's use from its own supplies.

```mermaid
stateDiagram-v2
    [*] --> Connected: provisioned at the starter venue
    Connected --> OnItsOwn: leaves its berth
    OnItsOwn --> Connected: docked and a connection is free
    OnItsOwn --> OnItsOwn: docked at a full venue
```

The state diagram shows a ship's connection over its life. On its own, the ship draws its hull's
`occupants`, and [passengers](travel.md#passengers), times the step's share of a day: `lifeSupport.oxygenKilogramsPerOccupantDay` (1 kg)
from its tanks, first to last, and the same occupant-days from its cartridges, first to last. It
never draws more than is left, so an empty tank or cartridge stays at 0. A ship off its pad with either
all spent is towed to the nearest station for a fee ([rescues](travel.md#rescues)); one docked never is,
connected or not. A hull with no occupants uses nothing.

Two [upgrades](companies.md#upgrades) change this ([D-202](decision-ledger.md#d-202)). An algae recycler
takes its tier's share (`lifeSupport.recyclerShares`) off both draws. Life Support lengthens the hull's
oxygen bank, 15 days a tier, in more tanks of the hull's type, which arrive empty.

Provisioning a player (`Company::Provision`, in [companies](companies.md)) gives the starter
every tank full and every cartridge fresh, once, connected at the
[starter venue](glossary.md#starter-venue). It is refused `NoServiceFree` when the starter venue
has no connection free. Nothing else restores supplies: not docking, not connecting, not a retried
command, not a load. Only Refill, Replace, Exchange and a rescue add to them.

### Resupply: Refill and Replace

A player resupplies a ship from its own hold, wherever the ship is, docked or in flight. The goods
are ordinary trade goods, `lifeSupport.oxygenItemId` (`ItemOxygen`, by the kilogram) and
`lifeSupport.cartridgeItemId` (`ItemCarbonScrubberCartridge`, by the piece), bought through the
[book](glossary.md#book) and loaded like any cargo. The station's own stock is never drawn on.

- **`Manifest.Company.Refill`** fills the tanks in order: from the opened oxygen tote first, then
  from whole totes opened one at a time. A tote of oxygen holds 128.25 kg (an eighth of its
  `unitsPerCubicMetre`, 1,026). What the last tote has left stays opened in the hold.
- **`Manifest.Company.Replace`** takes one whole cartridge the same way (a tote holds two) and
  installs it fresh in place of the installed cartridge with the least left. The old cartridge is
  thrown away with whatever it had.

Both take a `Company::Service{shipId}`. Each checks everything before it writes anything:

| Result | When |
| --- | --- |
| `UnknownTarget` | No such ship. |
| `NotAuthorised` | The sender's company does not own the ship. |
| `CapacityExceeded` | Refill: the tanks are full, or the hull has none. Replace: the hull has no cartridges. |
| `InsufficientStock` | No oxygen aboard, or less than one whole cartridge aboard. |

### Exchange

**`Manifest.Company.Exchange`** swaps a docked ship's emptiest oxygen tank, the first of those as
empty, for a full one ([D-162](decision-ledger.md#d-162)), the station's crew doing the work: never
in flight, and only at a venue whose market trades `lifeSupport.oxygenItemId`. The ship's other
tanks supply it as ever, first tank first. It takes a `Company::Service{shipId}`, and every kilogram
keeps its owner:

1. The full tank's oxygen is the company's at the venue: its loose oxygen there (`World::Loose`, on
   its `Stock`) first, then its whole totes, a tote opened at a time. The whole totes it still lacks
   it buys at the venue's asks, through the [book](glossary.md#book) as refuelling buys, all or none.
2. The removed tank's oxygen joins the company's loose oxygen at the venue. Whatever is a whole tote
   of it joins the company's holding there, to trade or load as any tote; less than a tote stays
   loose, for the next exchange, and the snapshot shows it (`CompanyView::loose`).
3. The company pays the venue `lifeSupport.exchangeFee` (25 credits), and the ship stays docked
   `lifeSupport.exchangeSeconds` (600) from the step it ran (`World::LifeSupport::servicedUntil`):
   `Travel` and `Undock` are refused `InService` until then.

It checks everything before it writes anything:

| Result | When |
| --- | --- |
| `UnknownTarget` | No such ship. |
| `NotAuthorised` | The sender's company does not own the ship. |
| `NotDocked` | The ship is not docked. |
| `WrongVenue` | The venue's market does not trade oxygen. |
| `CapacityExceeded` | Every tank is full, or the hull has none; or the oxygen's totes, with what the company's warehouse there holds reserved and its resting buy orders may still fill, are past `kMaxWarehouseTotes`. |
| `InsufficientFunds` | The fee is more than the company's account holds, or, last, the totes it must buy cost more than the account holds after the fee. |
| `InvalidQuantity` | The venue's account cannot hold the fee. |
| `InsufficientStock` | The venue's asks offer fewer totes than it must buy. |

### Fees by fee class

Every venue posts its own `World::Fees`, starting at the defaults in `balance.yaml`'s
`charges`. A ship pays at its fee class, so a skiff pays a skiff's fees even on a larger berth.

| Charge | Paid when | By whom, to whom |
| --- | --- | --- |
| Docking fee | As a journey to the venue starts (`Travel::Travel`) | The ship's company to the destination venue's account. It stays paid if the journey fails. |
| Berth fee | On each simulation hour's last step, for every ship docked then | The company to the venue it is docked at: the class's `berthPerHour`, plus `berthPerOccupantHour` for each of the hull's occupants and passengers while the ship is connected to that venue's life support. |
| Handling | As a ship loads goods from the venue's warehouse or unloads them into it: `Load`, `Unload`, and goods delivered to a tender, a freight contract, a port, a colony, an expedition or a project | The ship's company to the venue: `handlingBps` of the goods' base worth, rounded up. What it cannot pay is added to the ship's arrears; the move is not held up. Buying and selling inside the warehouse and refuelling pay none. |
| Haul | As goods set out between the venue's warehouse and the ground it serves | Their owner to the venue and its crew ([the haul](economy.md#the-haul)). |
| Arrears | First, with each hour's berth fee; in full, before the ship may leave | See [arrears and seizure](#arrears-and-seizure). |

A journey is refused `InsufficientFunds` unless the company's account holds the destination's
docking fee and the ship's arrears together. As it starts, the journey pays the docking fee to the
destination and the arrears to the venue the ship leaves; a booked ship's is paid as it docks
([private-port bookings](#private-port-bookings)).

The default class fees rise with berth area, 1.25 credits a square metre to dock and a fifth of that
an hour, from the shuttle's 60 and 12 to the titan's 495,000 and 99,000; a connected occupant adds 2
an hour
(`charges.berthFeePerOccupantHour`).

### Setting fees: the operator's command

`Manifest.Company.SetFees` (`Company::SetFees{venueId, fees}`) posts a venue's whole
`World::Fees`. Only the [principal](glossary.md#principal) directing the venue's operator
organisation may send it. A change applies from the next charge: an hour already charged and a
docking fee already paid stay as they were. It checks before it writes:

| Result | When |
| --- | --- |
| `UnknownTarget` | No such venue. |
| `NotAuthorised` | The sender does not direct the operator, or no one does (the operator is AI-run). |
| `InvalidQuantity` | The pad classes are not exactly the venue's, each once and in name order, a fee or rate is below 0, the haul's is below its crew's wages, or the share of upgrades or of ships is outside its bounds or off its step. |
| `RateTooHigh` | The arrears rate is above the game's usury limit, `charges.maxArrearsRateBps`, or the handling or haul rate is above its most. |

Two of them are the operator's shares: of [ships' upgrades](companies.md#upgrades) bought there, `upgradeShareBps`
([D-206](decision-ledger.md#d-206)), and of [whole ships](companies.md#buying-a-ship), `shipShareBps`
([D-208](decision-ledger.md#d-208)), neither moving the other. Each is from `stations.leastShareBps` (5%) to `mostShareBps`
(35%) in steps of `shareStepBps` (0.1%), `operatorShareBps` (20%) at every venue until its operator posts another. Like the
other fees they stay with the venue when its operator changes.

Two more are shares of the base worth of goods ([D-220](decision-ledger.md#d-220)): `handlingBps`, from 0 to
`haulage.mostHandlingBps` (5%), 0.5% until posted; and `haulBps`, from `haulage.crewBps` (0.5%, its crew's wages)
to `mostHaulBps` (20%), 1% until posted. A company whose own player directs the operator pays no handling, and of
the haul the crew's wages alone. An AI operator goes back to the tuning's.

### The AI operator's pricing level

A venue whose operator no principal directs sets its own fees by rule. On each day's last step,
`manifest.pricing` counts the station's berths, display berths aside, and those not free:

- above `charges.pricing.raiseAboveBps` (3/4) taken, its level rises by `stepBps` (10% of the
  defaults);
- below `lowerBelowBps` (1/4) taken, it falls by the same;
- it stays within `minLevelBps` to `maxLevelBps` (half to twice the defaults).

It leaves the arrears rate and the shares of upgrades and of ships as they were authored.

Every class fee and the occupant fee is then the default at that level, to the nearest credit,
a half rounded up. The arrears rate stays the default's. A venue a player directs keeps the fees
its director posts, and its level is left alone.

### Private-port bookings

A [private venue](glossary.md#private-venue) (`public: false`) is run on its owner's terms
([L04](kanban/03-done/corporate-power/p1-ft-l04-private-port-bookings.md),
[D-158](decision-ledger.md#d-158)). A public one keeps basic access for everyone
([D-048](decision-ledger.md#d-048)): no one denies or ranks there, and it takes no bookings.

**The owner's terms.** `Manifest.Travel.SetTerms` (`Travel::SetTerms{venueId, priorityBps,
denied}`), sent by the principal directing the venue's operator, posts its
[booking terms](glossary.md#booking-terms) (`World::Terms`, on its market): the premium a
[priority class](glossary.md#priority-class) booking pays, in basis points of its standard price, and
the companies it denies. Each change raises the terms' revision and applies to the requests after it
([D-041](decision-ledger.md#d-041)); a venue whose owner has set none has revision 0, the tuning's
`bookings.priorityBps` and denies no one. Fees stay `SetFees`'. It is refused `UnknownTarget` for
no such venue or company, `NotAuthorised` from anyone else, `NotBookable` for a public venue,
`InvalidQuantity` for a premium below 0 and `RateTooHigh` above `bookings.maxPriorityBps`.

**Admission.** Every ordinary arrival, player's or NPC's, asks the docks for a pad, and the docks ask
Manifest's rules (Jettison's `Dock::Control`,
[J35](../../jettison/docs/kanban/03-done/simulation/p2-ft-j35-dock-control-a-game-decides.md)). A ship
whose company the terms deny is refused (`reason.manifest.denied`), its journey failing `Denied`,
unless it holds a booking there; `Travel` to such a venue is refused `NotAuthorised` at once.
`Docks::Park`, the initial state's, asks nothing. A ban seizes nothing: a docked ship leaves as
ever.

**A booking.** `Manifest.Travel.Book` (`Travel::Book{shipId, venueId, priority, revision, most}`)
books a company's ship at the price its fees and terms make now (`World::PriceOf`): the docking fee of
its fee class with the priority premium, and `bookings.serviceHours` hours of berth, each with its
occupants' share where the venue has life support to connect. A [booking](glossary.md#booking)
(`World::Booking`, on the ship) reserves admission, a price and a class, not a pad or a time.

```mermaid
stateDiagram-v2
  [*] --> Quote: terms shown, revisioned
  Quote --> Pending: Book sent
  Pending --> Quote: terms changed first, StaleRevision
  Pending --> Accepted: checked and recorded, cap held
  Accepted --> Visit: ship asks for a pad in its arrival window
  Visit --> Closed: Served, TimedOut, Refused or Breached
  Accepted --> Closed: Missed, Refused or Cancelled
  Closed --> [*]
```

A quote is the snapshot's terms and fees (`Query::MarketView::terms`), a pending request the `Book`
in flight: neither is saved. Accepted, the cap, docking and every service hour, is taken from the
company's account and held by the booking; only what is served is taken from it, and the rest goes
back as it closes. `Book` checks before it writes: the ship and venue (`UnknownTarget`), the sender's
ship (`NotAuthorised`), a private venue (`NotBookable`), no open booking already (`AlreadyBooked`),
the quote's revision (`StaleRevision`, so the new terms are read before anything is judged by them),
a company not denied (`NotAuthorised`), a ship not docked there (`AlreadyThere`), a pad its hull fits
(`NoPadFits`), a price within the ledger (`InvalidQuantity`), the cap at most the quote's `most`
(`StaleRevision`) and the cap in the account (`InsufficientFunds`). A retried request is answered
from the ledger, so it pays once. `Manifest.Travel.CancelBooking` closes an open one `Cancelled`.

**Its windows**, from `balance.yaml`'s `bookings`: the ship may ask for its pad up to
`arrivalHours` (168) after acceptance, may then wait queued `queueHours` (6), and pays for
`serviceHours` (24) of berth.

| Outcome | When | What goes back |
| --- | --- | --- |
| `Served` | Its service hours charged, or its ship left the venue it docked at | The cap less what was taken |
| `Cancelled` | Its company cancelled it | The cap less what was taken |
| `Missed` | No pad asked for in its arrival window | The whole cap |
| `Refused` | The docks' own refusal, of control, frame or fit, or its place lost | The whole cap |
| `TimedOut` | Queued past its window: it gives its place up and the journey fails `QueueTimeout` | The whole cap |
| `Breached` | The station did not connect the life support it sold by the hour's end | The whole cap and what it took, refunded from the venue's account and reported (`booking-breached`) |

**Its visit.** A booked ship asking for its pad in its window begins its visit: `Travel` charged it no
docking fee, and its booking takes the fee it was accepted at as it docks. Each hour docked there, the
berth system takes the booking's `perHour` from what it holds instead of the venue's posted fees,
added to a job's lot as any berth fee; once its hours are served it closes and later hours are
charged as posted. It closes `Served` as the ship's berth is released, so a return is a new visit; an
open booking past its arrival window closes `Missed` as an hour ends.

**One docking fee a visit.** The journey keeps the fee posted as it started and whether it was paid
(`World::Journey::docking`, `dockingPaid`). A ship that set out booked and lost its booking on the way,
cancelled or missed, pays that fee as it docks, and owes as arrears what its company lacks. One booked
after it set out has the fee it paid credited against the booking's, so a priority booking takes only
the premium.

**The owner's queue.** The docks rank a station's queue by the game's rule: a booked ship on its visit
before any other, the priority class first, then by the step each was accepted and the lower ship
ID; ships that came unbooked keep first come, first served behind them.

**Automation.** A standing job counts a venue that denies its company as one its ship cannot use, so
it routes round it; a journey refused there or timed out ends `Failed` with its reason, and the job
blocks `JourneyFailed` and chooses again ([policies](policies.md)).

### Port construction

A wealthy company builds a private port of its own on a [port site](glossary.md#port-site)
([L05](kanban/03-done/corporate-power/p1-ft-l05-corporate-port-construction.md),
[D-016](decision-ledger.md#d-016), [D-159](decision-ledger.md#d-159)). A site is a scenario's venue whose
`site` names the region whose one opportunity it is: private, with no operator, no station and a market
that makes, wants and holds nothing. The world holds its broker, market, fees and accounts from the start;
until a company builds it, it admits no one (`World::Admits`) and takes no tender. The governance scenario
has one each for Glaukos North, South and West, and the stargates world one for each of its twelve regions past the stargates ([L86](kanban/03-done/corporate-power/p2-ft-l86-port-sites-in-the-hosted-world.md)), none for the trading fixture's.

```mermaid
stateDiagram-v2
    [*] --> Open
    Open --> Gathering: StartPort, charged and funds held
    Gathering --> Working: every good delivered
    Gathering --> Open: AbandonPort or the deadline
    Working --> Open: AbandonPort or the deadline
    Working --> Built: its work days done
    Built --> [*]
```

The diagram shows one site's construction (`World::Construction` on its market, none while it is open).

A star system the world generates has a site on each of its planets too, made as the scenario's first is and
published with it ([L90](kanban/03-done/corporate-power/p3-ft-l90-terraforming-and-a-colonys-market.md),
[D-184](decision-ledger.md#d-184)). A port there is a colony's, with three rules of its own, below; built, it opens
the colony's market, its region then in the economy ([D-188](decision-ledger.md#d-188)).

- **Starting.** `Manifest.Company.StartPort{venueId, companyId}`, from the company's principal, where no one
  governs the site's region, the AI does or the sender does; another player's region is `NotAuthorised`. A
  site some company holds or has built on is `SiteTaken`, so the first start accepted in a step wins it. The
  company pays `ports.mobilisationBps` of `ports.cost` to no one, never refunded, and the rest is held from
  its account in the construction; with less than the cost it is `InsufficientFunds` and holds nothing. The
  sender's Corporation, which will operate the port, is made then where they direct none, named for the company.
  On a generated planet the company's colony has to be founded there first (`Closed`), and the colony's working
  capital, `colony.capital`, and its kind of world's `treasury` ([kinds of world](economy.md#kinds-of-world)) are held
  with the cost.
- **The goods.** `Manifest.Company.DeliverPort{venueId, shipId}` unloads from the company's ship, docked at a
  venue serving the site's region, as many totes of each of `ports.inputs` as the port still needs, into the
  market's `Stock` at that venue, as a project's goods are delivered. When all are in, `manifest.ports`
  consumes them at once and the port is worked for `ports.workDays`. For a generated planet's they are delivered at
  the origin of an open stargate pair to its system, which serves its region.
- **The deadline.** `ports.deadlineDays` after the start, on the world's step clock: a port not built by then
  closes as an abandoned one does. No delivery moves it, and a governor who changes meanwhile changes nothing.
- **Abandoning.** `Manifest.Company.AbandonPort{venueId}`, from its company's principal, before it is built
  (`Closed` after): the site opens again and the work is lost. The held credits come back less the share of
  the work done, a colony's working capital and treasury whole, and goods not yet consumed go to the company's stock at the
  venues they were delivered at.
- **Built.** The held credits are spent, a colony's working capital paid to its region's employer and households
  and the port's broker, and its treasury to its region's; the station is made on the site's body
  (`Travel::OpenStation`, unless it is there already, so a replayed building makes one); the company's
  Corporation operates it, setting its fees and terms as any owner does; and its terms start at revision 1,
  denying no one, with no premium. The site's opportunity is used: a later start is `SiteTaken`. On a
  frontier region with no concession yet, its company is granted the region's
  ([economy: frontier concessions and extraction](economy.md#frontier-concessions-and-extraction)).
- **Each day.** As a day ends its company is paid the port's takings, all its venue's account holds but the
  docking fees a breach could still refund, as a [public port's](#public-ports) operator is (`port-takings`,
  L115). They stay its company's whoever governs the region.

The port serves the regions its venue lists, so their tenders may be delivered there once it is built; its
broker has no treasury or stock, so it trades only what ships offer there.

### Public ports

A region's government may build a public port on its [port site](glossary.md#port-site) with public money
([L85](kanban/03-done/corporate-power/p2-ft-l85-port-leverage-pilot.md), [D-164](decision-ledger.md#d-164)). The port is the region's whoever runs it, and public:
no one may deny a company there ([D-048](decision-ledger.md#d-048)), though a priority premium is allowed.

```mermaid
stateDiagram-v2
    [*] --> Region: its project done, the station made
    Region --> Tendered: the day ends
    Tendered --> Operated: bid close, the highest fundable share
    Tendered --> Tendered: bid close, none fundable
    Operated --> Tendered: term over, or default
```

- **The project.** `ProjectPublicPort` (`buildsPort` in the tuning's `projects`) takes a company's port's goods.
  Its region's governor queues it as any project; an AI-run region queues it itself once the world has run
  `ports.publicAfterDays` (30), leaving the site to the companies' race until then, where the site is open and
  its treasury holds what the goods would be tendered for at its first venue. Its goods are tendered from the
  treasury and delivered as a rank's are ([governance](governance.md#the-ai-issuer)). Queued, under way or done,
  it holds the site: a `StartPort` there is `SiteTaken`.
- **Built.** As its work ends `manifest.ports` makes its station and puts a `World::Operation` on its market. The
  region's government runs it on open terms, at the AI's pricing or its player's fees, and as each day ends its
  venue's takings go to the treasury. A region bought then takes the port's running with it, its terms and
  bookings as they stand.
- **The operating tender.** As the next day ends its operation is tendered for `ports.operation.bidDays` (2).
  `Manifest.Company.BidOperation{venueId, companyId, shareBps}` places or replaces a company's sealed bid: the
  share of the port's takings, 1 to 10,000 basis points, it will pay the region, at its step and request order.
  At the bid close the highest share wins, then the earliest accepted, then the company's ID, whose company can
  lock `ports.operation.security` (50,000 credits) from its account; with none it is tendered again. The
  winner's Corporation, made as it bid where its principal directs none, runs the port for
  `ports.operation.termDays` (30), on open terms at first, setting its fees and premium as any owner does;
  `SetTerms` refuses a denial there `NotAuthorised`.
- **Each day.** As a day ends the operator first pays the region the share it owes of the day before
  (`due`); then the day's takings, all its venue's account holds (docking and berth fees, and arrears and
  any other fee paid there) but the docking fees of bookings whose first hour is not charged yet, which a
  breach would refund, go to the operator, which owes the region its share of them, to the nearest
  credit, a half up.
- **Default.** An operator whose account cannot pay that share is in default: its contract ends, its security
  is forfeit to the region for the share of its term left, rounded down, as [D-042](decision-ledger.md#d-042)'s
  rule does, the rest returned, and the region's government runs the port, collecting its takings, until the
  tender opened then is awarded.
- **The term.** At its end the contract ends, the security returned whole, and the operation is tendered again.

Each is in the [activity log](persistence.md#the-activity-log): `operation-awarded`, `operation-takings`,
`operation-share`, `operation-defaulted` and `operation-ended`.

### Station upgrades

A station has upgrades as a ship has systems ([L115](kanban/03-done/corporate-power/p1-ft-l115-station-upgrades.md),
[D-206](decision-ledger.md#d-206)): the tiers of the [shipyards' skills](tech-tree.md#yards-lanes-claims-and-habitats)
it holds, a `World::Systems` on its venue's market, none for a station with none. They stay with the station,
whoever operates it. A scenario's venue authors those it starts with (`upgrades`): every highport has Outfitting
Lines, and the two yards, Vingolf and Heidabaer, Outfitting Lines and Dry Dock. A port a company or a region builds
starts with none.

Four offers are a station's (`data/offers`, `target: Station`), each priced in goods, a tier at a time (best
guesses):

| Offer | Skill | Goods a tier | Tiers |
| --- | --- | --- | --- |
| `OfferOutfittingLines` | `SkillYardOutfitting`, the root | 20 steel, 10 machinery, 1 electronics | 1 |
| `OfferRefitDocks` | `SkillYardRefitDocks`, on Outfitting Lines | 30 steel, 20 machinery, 5 robots | 1 |
| `OfferDryDock` | `SkillYardDrydock`, on Outfitting Lines | 150 steel, 40 machinery, 10 robots | 1 |
| `OfferWarehousing` | `SkillYardWarehousing`, on Outfitting Lines | 60 steel, 5 machinery | 3 |

`Manifest.Company.UpgradeStation` (`Company::UpgradeStation{venueId, offerId, tier}`) buys one, sent by the
principal who directs the venue's operator, as `SetFees` is: a private port's owner, whoever governs its region; a
public port's contractor for its term; its region's governor between terms. No player directs the scenarios' own
operators, and the AI buys none. There is no order to fill a part at a time: the goods wait as the sender's
company's own holding at the venue, unloaded there like any others, and one request takes all of a tier's, unreserved
ones alone, and uses them up. It moves no credits. Checked in order, writing nothing when refused:

| Result | When |
| --- | --- |
| `UnknownTarget` | No such venue, or no such offer of a station's |
| `NotAuthorised` | The sender does not direct its operator, a port site not yet built having none, or has no company |
| `InvalidQuantity` | Tier 0 |
| `AlreadyFitted` | The station has the tier: a request repeated pays nothing |
| `NotFittable` | Not the next tier, past the offer's, or without what the skill requires |
| `InsufficientStock` | The company holds too little of a good there |

A contractor that defaults or whose term ends leaves its upgrades to the region, and its goods in the warehouse stay
its own. Every player sees every station's upgrades (`Snapshot::stations`); a station with none is not listed.

What they do:

- **Outfitting Lines** sell [ships' upgrades](companies.md#upgrades): `Manifest.Company.Upgrade` is refused `WrongVenue`
  at a station without them. The operator's [posted share](#setting-fees-the-operators-command) of each, a fifth unless
  they post another, goes into the station's account, which is its operator's company's as the day ends, or a public
  port's contractor's as its other takings are; 5,400 credits of a tier of cargo holds.
- **Refit Docks** sell them `stations.refitDiscountBps`, a tenth, cheaper; the operator's share is of the lower price.
- **Dry Dock** sells [whole ships](companies.md#buying-a-ship), its operator's own
  [posted share](#setting-fees-the-operators-command) of them taken as an upgrade's is: 12,000 credits of a starter, 1,200,000 of a pulse carrier. It
  [buys them back](companies.md#selling-a-ship) for half, which its operator takes nothing of.
- **Warehousing**, a tier, adds a market's [consignment storage](trading.md#consignment) again: 2,000 totes in all and
  200 for each company, their storage fees paid to the station as ever.

What a station may hold is one rule, `Content::StationFits`: yard skills of the game mode, each once, within its
`maxTiers` and with what it requires held too. A scenario's venues, a purchase and a save are all held to it. Modular Hull Production is not for sale.

### Arrears and seizure

When the company's account cannot pay an hour's berth fee and any arrears, the account pays what
it holds and the rest is the ship's `World::Arrears`. It records what is owed, the fraction of a
credit of interest not yet added, and the step whose fee began it, kept until the debt is paid in
full.

```mermaid
stateDiagram-v2
    [*] --> Paid
    Paid --> Owing: an hour's fee not fully paid
    Owing --> Owing: daily interest, paid first each hour
    Owing --> Paid: paid in full, by the hour's fee or on leaving
    Owing --> Seized: owed for seizureGraceDays
    Seized --> Paid: proceeds and account cover it
    Seized --> Owing: still short, cargo at auction
```

The state diagram shows a docked ship's debt to its venue.

- **Interest.** On each day's last step, before the hour's fee, the arrears grow by a day's
  interest at the venue's `arrearsRateBps`, at most the usury limit: what is owed times the rate
  over 3,650,000 (`World::kRateYear`). Whole credits are added; the fraction carries to the next
  day, so a small debt accrues exactly. The default is `charges.arrearsRateBps`, 10% a year.
- **Held.** A ship with arrears cannot start a journey until its company can pay them and the
  docking fee, so the debt is always settled at the venue it is owed to.
- **Seizure.** On each day's last step, after the berth fees, `manifest.seizure` takes each ship
  whose arrears began `charges.seizureGraceDays` (7) days or more before, in entity order. Through
  its owner's own commands (`Company::Unload`, `Trade::Place`), it sells the cargo lot by lot in
  hold order, a tote at a time at the venue's best live bid, until the proceeds cover what is
  owed or the bids run out. Opened life-support totes are kept. The totes not sold are loaded back, and no
  [handling](#fees-by-fee-class) is charged for any of it.
  The company's account then pays what it can of the arrears.
- **Auction.** Cargo enough to cover what is still owed, at the least first bids, then goes to
  [auction](trading.md#auctions) (`Trade::AuctionSeized`), which pays the arrears as it closes and the
  company what is over. What auctions under way promise is not seized for again the next day.

A ship's standing job feels the same rules: seized totes leave its [lot](glossary.md#lot) with
their shares of its cost and charges, and a job left with no lot chooses again
([policies](policies.md)).

### Charges on a job's lot

A ship running a standing [job](glossary.md#job) charges its costs to the lot aboard, so a sale's
floor covers them ([policies](policies.md) owns the floor and the estimate).

- Each hour's berth fee is added to the lot's charges.
- While a lot is aboard, `manifest.lifeSupport` adds the ship's own draw to the job, in kilograms
  and occupant-days, stepped or fast-forwarded alike. When the job next decides, docked, the draw is
  converted into the lot's charges at the company's last prices for the two goods
  (`World::Paid`, set as its buys fill), rounded up, once. An item never bought costs 0.
- A route's estimate (`Policy::EstimateRoute`) adds each leg's docking fee at the ship's fee class
  and its life support: the hull's occupants for the leg's cruise time, at the same prices. Berth
  fees are not estimated, since a job waits docked only when blocked.

### Saves and the snapshot

`LifeSupport`, the hold's opened totes, `Fees`, `Pricing`, a station's [upgrades](#station-upgrades), `Arrears`, `Paid`, `Booking`, `Terms`,
a port site's `Construction`, with the goods delivered to it, and a public port's `Operation`, with its
bids, are saved with the
[hosted world](glossary.md#hosted-world) ([world](world.md),
[persistence](persistence.md)). A load is refused for a reserve below 0 or not a number, a tank or
cartridge the hull does not have or holding more than it does, a connection to no venue, a hold
over its size with opened totes counted, fees of other pad classes, out of order, below 0 or
above the usury limit, a booking whose cap is not its docking fee and hours, past its cap or hours,
of another company than its ship's or of no venue, terms denying a company the world does not
hold, twice or out of order, or with a premium below 0, and a port's construction on no market, of no
company, ending before it starts, holding credits below 0 or once built, begun outside its time, or holding
goods other than while it gathers them, and a public port's operation on a market with a construction, of
an operator or bidder the world does not hold, with bids out of company order, of a share outside 1 to
10,000 or with no tender open, tendered while it is run, or with an operator's terms when none runs it or
a term that ends before it starts, and upgrades no station may hold.

A player's snapshot (`Query::ShipView`) carries each of their ships' `lifeSupport` and
`opened` totes. Each venue they know, the venues they hold a [market report](glossary.md#report-market)
of, carries its `Fees` beside the report (`Query::MarketView::fees`). A venue where a ship of
theirs is docked is among them, since observation reports it at the end of the step the ship docks.
The fees are as posted at the snapshot's step, however old the report, so a change shows from the next
snapshot and a client sees what a journey there would pay before it starts. A private venue's terms come
with them (`MarketView::terms`, none where its owner has set none), and each ship carries its latest
booking (`ShipView::booking`). Every player sees each port site some company holds or has built on
(`Snapshot::ports`): its construction and the goods delivered to it, the credits held for it to its own
company's principal alone. A snapshot names the venues and gates whose charges its player sets
(`Snapshot::operated`): those of the organisations they direct, and the gates their company owns that no
organisation operates. Every player sees each public port's operation (`Snapshot::operations`, L15c):
the operator and its share, the term and the tender's close, and of the sealed bids only their own companies';
the administrator sees them all. The open bookings at the venues in `operated`, any company's, are the venue
owner's to see (`Snapshot::bookings`). The graphical client's owners' screens are built on these
([the graphical client](client.md#screens)).

### Content

- **Venues** (`data/scenarios/*.yaml`) author `lifeSupportCapacity`, the connections a venue
  has, at least 0. A starter venue must be public and operational, with more connections than the
  scenario has NPC traders and more non-display berths the starter fits, so a player can always
  start ([content](content.md)). A port site (`site`, a region of the scenario) is private, names no
  operator, serves its region and only regions a venue before it serves, its market making, wanting and
  holding nothing, one site a region; no grant is at one. A venue's `upgrades` are
  [what its station starts with](#station-upgrades), none at a site.
- **Hulls** (`data/ships/hulls.yaml`) author `occupants`, `oxygenBank` (a tank type of
  `data/ships/oxygen-tanks.yaml` and an endurance above 0, at most 64 tanks) and
  `scrubberCartridges`. A value left out is open, not 0: the long-haul trader authors no cartridges.
- **Tuning** (`data/tuning/balance.yaml`) authors `lifeSupport`, `charges`, `bookings` (windows
  above 0 and at most a year, `priorityBps` at most `maxPriorityBps`, at most 1,000,000), `ports` (a
  cost above 0, `mobilisationBps` up to 10,000, `workDays` above 0 and below `deadlineDays`, at most 36,500,
  and its goods) and `stations` (`operatorShareBps` within `leastShareBps` and `mostShareBps`, from 0 to 10,000, in whole steps of
  `shareStepBps`; `refitDiscountBps` from 0 and below 10,000). Content refuses rates not above 0, a life-support item of no such ID or in another unit, a pad class unknown,
  charged twice or left out, a fee below 0, an arrears rate above the usury limit, a usury limit
  outside 0 to 1,000,000 and a grace outside 0 to 36,500 days.

## Using it

The tuning, from `data/tuning/balance.yaml` (the class rows shortened):

```yaml
lifeSupport:
  oxygenKilogramsPerOccupantDay: 1
  cartridgeOccupantDays: 30
  # What Refill and Replace take from a ship's hold (D-094).
  oxygenItemId: ItemOxygen
  cartridgeItemId: ItemCarbonScrubberCartridge
  exchangeSeconds: 600
  exchangeFee: 25

charges:
  padClasses:
    - {padClass: skiff, dockingFee: 100, berthFeePerHour: 20}
    - {padClass: cruiser, dockingFee: 54000, berthFeePerHour: 10800}
  berthFeePerOccupantHour: 2
  arrearsRateBps: 1000
  maxArrearsRateBps: 3500
  seizureGraceDays: 7
  pricing:
    raiseAboveBps: 7500
    lowerBelowBps: 2500
    stepBps: 1000
    minLevelBps: 5000
    maxLevelBps: 20000
```

The starter's life support, from `data/ships/hulls.yaml`, and a venue's connections, from
`data/scenarios/trading.yaml`:

```yaml
  - hull:
      hullId: HullLoneTraderStarter
      occupants: 1
      oxygenBank: {tankId: TankOxygenCylinder, endurance: 30}
      scrubberCartridges: 1

  - venueId: VenueKaupangr
    public: true
    operational: true
    layout: highport
    lifeSupportCapacity: 15
```

In the [console](console.md), `observe` shows a ship's life support, and `service` queues a
resupply (`source/tools/console/tests/ManifestConsoleTests.cpp`):

```text
> host trading
> provision Ada "Ada Co"
> step
> observe Ada
    life support: 30.000 kg of oxygen in 3 tanks, cartridges of 30.000 occupant-days, connected at VenueKaupangr
> service refill Ada Ship1
> step
Manifest.Company.Refill: CapacityExceeded
```

The tanks are full, so Refill is refused. The console's `fees` sends it, as `fees <principal> <venue> <occupant fee> <arrears bps> <class>
<docking> <berth> ...`; a test sends it in C++ (`source/game/company/tests/CompanyTests.cpp`):

```cpp
World::Fees raised = defaults;
for (World::ClassFees &each : raised.classes)
	each = {each.padClass, each.docking * 5, each.berthPerHour + 30};
raised.berthPerOccupantHour = 3;
const auto set = [&hosted](const Actor &actor, std::string venueId, const World::Fees &fees)
{ return hosted.Run(actor, kSetFees, SetFees{std::move(venueId), fees}); };
```

## Limits and open work

- The station's own oxygen is not modelled: a connection draws on nothing, and stations have no
  outages.
- A ship docked at a venue with no connection free may stay there with no air at no cost.
- Consignment storage fees ([D-171](decision-ledger.md#d-171)) are charged to the owner's account by the economy, not as a lot's charges; tolls
  with gates, [L10](kanban/03-done/space/p2-ft-l10-a-fixed-gate-pair.md), and moongates, [L35](kanban/03-done/space/p3-ft-l35-moongates.md).
- Bookings: one at a time a ship, for docking alone; storage, refuelling and repairs are candidate
  services, and storage would need collection terms a later ban cannot remove: consignment storage
  ([D-171](decision-ledger.md#d-171)) lists goods at any market, with no booking. Their windows are fixed by the
  tuning, not chosen, and an owner cannot favour a company but by denying the rest.
- A failed journey's docking fee is not refunded, and berth fees are not estimated.
- Ports: a built port's broker makes no market; no bot or policy builds one yet (only a
  player's `StartPort`, as the bots' policies hold no such job); no bot bids for a public port's operation, and
  its takings are all its venue's account holds, not its docking and berth fees alone
  ([L85](kanban/03-done/corporate-power/p2-ft-l85-port-leverage-pilot.md)); its looks are
  [L63](kanban/01-to-do/graphical-client/p9-ft-l63-stations-branding.md)'s.

## Decisions

The decisions are under
[Stations: berths, life support and charges](decision-ledger.md#stations-berths-life-support-and-charges)
in the ledger. The key ones:

- [D-045](decision-ledger.md#d-045) and [D-050](decision-ledger.md#d-050): life support outside the
  trade hold, as a bank of separate tanks.
- [D-046](decision-ledger.md#d-046): a connected ship pauses its own use.
- [D-047](decision-ledger.md#d-047): players start connected at a station that can take them.
- [D-094](decision-ledger.md#d-094): connections, resupply from the hold, and no consequence of
  exhaustion yet.
- [D-162](decision-ledger.md#d-162): a bank's size by its crew's endurance, and a tank exchanged at a
  station, every kilogram keeping its owner.
- [D-097](decision-ledger.md#d-097) and [D-098](decision-ledger.md#d-098): each venue's own charges,
  set by its owner.
- [D-100](decision-ledger.md#d-100): fees by fee class, the AI operator's rule, arrears and seizure,
  and transit life support charged to the lot.
- [D-041](decision-ledger.md#d-041), [D-048](decision-ledger.md#d-048) and
  [D-158](decision-ledger.md#d-158): private-port bookings, honoured, and basic access at a public venue.
- [D-016](decision-ledger.md#d-016) and [D-159](decision-ledger.md#d-159): a company's port, one site a
  region, built by deadline and operated as a private venue.
- [D-206](decision-ledger.md#d-206): a station's upgrades, bought by its operator with goods.

How these were built is recorded in
[stage 4's W06](history/stage-4-trading-plan.md#delivered-w06-2026-11-20) and
[W18](history/stage-4-trading-plan.md#delivered-w18-2026-11-21) records.

## Source

| Where | What |
| --- | --- |
| `source/game/company/include/manifest/company/Company.h` | `Service`, `SetFees`, `UpgradeStation`, `UpgradePrice`, `Provision`; `kLifeSupportSystem`, `kPricingSystem`, `kBerthSystem` |
| `source/game/company/src/Company.cpp` | Connections and draw (`Breathe`), `Refilled`, `Replaced`, `Exchanged`, `FeesSet`, `Price`, `Berth`, `Accrue` |
| `source/game/company/src/Ports.cpp` | `StartPort`, `DeliverPort`, `AbandonPort`, `kPortSystem` (`Advance`, `Build`, `Close`) |
| `source/game/travel/src/Travel.cpp` | The docking fee and arrears paid as a journey starts; `SetTerms`, `Book`, `CancelBooking`, the docks' admission and rank (`Admit`, `Rank`), a visit's start, docking fee and queue window |
| `source/game/policy/include/manifest/policy/Policy.h`, `src/Policy.cpp` | `kSeizureSystem` (`Seize`), `EstimateRoute`, the lot's life-support charge |
| `source/game/world/include/manifest/world/State.h`, `World.h` | `LifeSupport`, `ClassFees`, `Fees`, `Pricing`, `Arrears`, `Paid`, `kRateYear`; `Booking`, `Terms`, `Construction`, `PriceOf`, `TermsOf`, `Admits`, `Close` |
| `source/game/content/include/manifest/content/Definitions.h`, `Content.h` | `LifeSupportTuning`, `ChargesTuning`, `PricingTuning`, `PortTuning`, `VenueDefinition::lifeSupportCapacity` and `site`, `FeeClass` |
| `data/tuning/balance.yaml`, `data/ships/hulls.yaml`, `data/ships/oxygen-tanks.yaml`, `data/trade-items/life-support.yaml`, `data/docks/pads` | Rates, charges, hull supplies, the tank types, the two goods, the pad classes |

Suites: `company` (connections, draw, Refill, Replace and Exchange, fees, pricing, arrears, saves; `PortTests.cpp`: a
port started, raced, built and operated, abandoned, expired, through a governor's change, saved and replayed),
`travel` (a journey letting go and connecting, the docking fee, the step's order; `BookingTests.cpp`:
terms, quotes, every outcome, the owner's queue, denial, a job's route, saves and broken loads), `policy`
(transit life support charged to a lot, seizure), `content` (malformed tuning), `query` and
`console` (the view, its fees, and the commands), and `fixture_alone` (an NPC and a player trading alone).
