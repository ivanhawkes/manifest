# Companies, ships and cargo

A player trades through a company. The company holds the credits, owns goods at the venues where
it trades and owns the ship that carries them between. This document covers how a player gets a
company and a ship, how goods move between a venue's warehouse and a ship's hold, and how a company
buys its ship bigger holds or tanks. It is for a C++ developer new to Manifest; the rules here are
the `company` module's, `source/game/company`, and the ship data in `data/ships` and `data/offers`.

Buying and selling goods is the order book's work ([trading](trading.md)). Life support, berth fees
and station charges, which the same module runs, are in [stations](stations.md). Flying and fuel are
in [travel](travel.md). Founding a homeworld, a command of this module, is in
[governance](governance.md).

## Concepts

| Term | What it is |
| --- | --- |
| [Principal](glossary.md#principal) | A player's control identity in the world, by an ID the host chooses. Commands are sent as one. |
| [Company](glossary.md#company) | A player's trading company: `World::Company`, its ID `Company<n>` issued by the world, naming the principal that directs it. |
| [Account](glossary.md#account) | A company's money, `World::Account`, in whole [credits](glossary.md#credit), on its own entity of kind `CompanyAccount`. |
| Holding | The company's goods of one item at one venue's warehouse, in [totes](glossary.md#tote): `available` and `reserved` (backing a sell order). All of a company's holdings are its `World::Stock`. |
| Ship | `World::Ship`, its ID `Ship<n>`: its company, its hull and the venue it is docked at, empty while it is away. |
| Hull | What a ship is built on, a record in `data/ships/hulls.yaml` (`Content::ShipClassSpec`): its base stats, slots, occupants, oxygen bank, cartridges, pellet magazine and mass. |
| Hold | How many totes a ship carries: its hull's `CargoVolume` with its systems' effects. |
| Lot | The totes of one item in a ship's hold, `World::Lot`. A ship's lots, with the totes opened for its life support, are its `World::Cargo`. |
| System | A tier of a ship [skill node](glossary.md#skill-node) the company bought for the ship, a `World::Fitting` in the ship's `World::Systems`. |
| Offer | A record in `data/offers` (`Content::OfferDefinition`) that sells the tiers of one ship system for credits. |
| [Starter venue](glossary.md#starter-venue) | The neutral public station a [scenario](glossary.md#scenario) starts every player at, its `starterVenue`, with its `starterHull`. |

Goods are always counted in whole totes, a 0.125 m³ container, eight to the
[IBC](glossary.md#ibc) ([D-087](decision-ledger.md#d-087)). A hold, a warehouse and an order all
count totes, so an expensive good is bought in small amounts; the dearest are counted in
[cases](glossary.md#case) of a litre, 125 to the tote ([D-104](decision-ledger.md#d-104)).

The diagram shows what a provisioned player owns and where each piece lives in the registry.

```mermaid
flowchart LR
    P["Principal 'Ada'"] -->|directs| Co["Company1"]
    Co --- Acc["Account: credits"]
    Co --- St["Stock: holdings by venue and item"]
    Co -->|owns| Sh["Ship1 on a hull"]
    Sh --- Cg["Cargo: lots and opened totes"]
    Sh --- Sy["Systems: tiers bought"]
    Sh --- LS["LifeSupport and Fuel"]
    Sh -.->|docked at| V["Venue"]
    St -.->|at| V
```

## How it works

Every change below is a command on the world's one admission path: a [request](glossary.md#request)
is admitted, queued and run at the start of the next [step](glossary.md#step), and its result is
kept in the [request ledger](glossary.md#request-ledger), so a retried request runs once
([the hosted world](world.md)). Each command checks everything before it writes anything: a refused
command changes nothing.

### The commands

| Command | Payload | Sent by | Covered in |
| --- | --- | --- | --- |
| `Manifest.Company.Provision` | `Provision` | the Administrator, or a player for themselves | [Provisioning](#provisioning-a-player) |
| `Manifest.Company.Load`, `Unload` | `Move` | the ship's owner | [Loading and unloading](#loading-and-unloading) |
| `Manifest.Company.Upgrade` | `Upgrade` | the ship's owner | [Upgrades](#upgrades) |
| `Manifest.Company.BuyShip` | `BuyShip` | any player with a company | [Buying a ship](#buying-a-ship) |
| `Manifest.Company.SellShip` | `SellShip` | the ship's owner | [Selling a ship](#selling-a-ship) |
| `Manifest.Company.RenameShip` | `RenameShip` | the ship's owner | [Naming a ship](#naming-a-ship) |
| `Manifest.Company.ModerateShipName` | `RenameShip` | the Administrator | [Naming a ship](#naming-a-ship) |
| `Manifest.Company.Refill`, `Replace`, `Exchange` | `Service` | the ship's owner | [stations](stations.md) |
| `Manifest.Company.SetRefuel` | `SetRefuel` | the ship's owner | [travel](travel.md) |
| `Manifest.Company.SetFees` | `SetFees` | the venue operator's principal | [stations](stations.md) |
| `Manifest.Company.UpgradeStation` | `UpgradeStation` | the venue operator's principal | [stations: station upgrades](stations.md#station-upgrades) |
| `Manifest.Travel.SetTerms` | `Travel::SetTerms` | a private venue operator's principal | [stations: private-port bookings](stations.md#private-port-bookings) |
| `Manifest.Travel.Book`, `CancelBooking` | `Travel::Book`, `Travel::CancelBooking` | the ship's owner | [stations: private-port bookings](stations.md#private-port-bookings) |
| `Manifest.Company.Found` | `Found` | the company's principal | [governance](governance.md) |
| `Manifest.Company.Claim` | `Claim` | the company's principal | [Hull grants](#hull-grants) |
| `Manifest.Company.Apply` | `Apply` | the company's principal | [Licences](#licences) |
| `Manifest.Company.SetLicence` | `SetLicence` | the polity's director | [Licences](#licences) |

### Hull grants

A scenario authors `grants`, each a `grantId`, `hullId`, `venueId` and `price`: the scenario
chooses the hull and the venue, a player only whether and when to claim. `Claim{grantId}`, sent by a
company's principal, makes a ship of the grant's hull at its venue as provisioning makes the starter
(one helper serves both): life support, tanks and magazine full, parked on the smallest free pad it
fits, connected if a connection is free. The price is paid to no one. Each grant
once a company, its claims the company's `World::Claims`, shown in its snapshot. Refused
`UnknownTarget`, `AlreadyClaimed`, `NoPadFree` and `InsufficientFunds`. Content refuses a grant
whose hull has no `mass`, is not one of the game mode's hulls, or fits no pad of its venue, display
aside. The trading scenario grants the medium freighter at Phestos's highport for 400,000 credits and the
pulse carrier at Phestos's yards for 6,000,000; a company then owns two ships or more.

### Buying a ship

A station with a [Dry Dock](stations.md#station-upgrades) sells whole ships ([D-208](decision-ledger.md#d-208)): the
game mode's hulls that author a `price` (`ContentSet::hullsForSale`, the cheapest first), each at its pads' size.
`BuyShip{venueId, hullId, price, name}`, sent by a company's principal wherever its own ships are, makes the ship as a
claim does, new and full, on the smallest free pad it fits. `Company::HullPrice` is what it costs: the hull's list
price with the operator's [posted share](stations.md#setting-fees-the-operators-command) of ships, `shipShareBps`, charged as
an [upgrade's](#upgrades) is and moved by no share of upgrades, the share into the station's account and the rest to no one. Refit Docks take nothing off a hull.

| Hull | At a 5% share | At 20%, its list price | At 35% |
| --- | --- | --- | --- |
| `HullCompactSingle` | 29,750 | 35,000 | 40,250 |
| `HullLoneTraderStarter` | 51,000 | 60,000 | 69,000 |
| `HullFreighterMedium` | 340,000 | 400,000 | 460,000 |
| `HullPulseCarrier` | 5,100,000 | 6,000,000 | 6,900,000 |

No licence is needed for a hull, nor a docking fee paid for the ship made there; its berth is charged by the hour as any
is. It has the [name](#naming-a-ship) given, or the next of the company's for none. Checked in order, writing nothing
when refused:

| Result | When |
| --- | --- |
| `UnknownTarget` | The sender has no company, or no such venue or hull |
| `NotForSale` | The hull has no price, or the mode leaves it out |
| `WrongVenue` | The station has no Dry Dock |
| `NotAuthorised` | A private port that denies the company |
| `LimitReached` | The company has `company.mostShips` (6) already; a grant counts and is never refused by it |
| `NoPadFits`, `NoPadFree` | No pad there takes the hull, or none that does is free |
| `NameTooLong`, `NameNotPrintable` | The name is not one a ship may have |
| `InvalidPrice` | The price is not the station's now |
| `InsufficientFunds` | The company's account holds less |

### Naming a ship

A ship's name is what the screens show, and nothing looks a ship up by it. Its company names it as they found the company
([provisioning](#provisioning-a-player)) or buy the ship, and may rename any of their ships at once, wherever it is and
at no cost: `RenameShip{shipId, name}` ([D-123](decision-ledger.md#d-123)). An administrator may rename any ship by the same
payload under `ModerateShipName`; from then on the name is locked (`World::Ship::nameLocked`, saved with the ship), and
only an administrator changes it. Refused, in order: `UnknownTarget` for no such ship, `NotAuthorised` for another
company's, `NameLocked` for a company's rename of one an administrator has named, and the name's own refusals.

A company's or a ship's name is trimmed of spaces (the ASCII space and the ideographic space) and stored so. It is
refused `NameEmpty` when nothing is left, `NameTooLong` for more than `Company::kMaxNameCodePoints`, 32 code points, so
that a Japanese name counts a character each, and `NameNotPrintable` for bytes that are not UTF-8 or a control character
(C0, DEL or C1). The company's name does not change.

A ship no one names, or one bought with an empty name, takes `Company::NextShipName`'s: its company's name and the
first numeral past the company's ships that none of them has, the company's name cut short at a code point to keep the
whole within the bound. A scenario's [NPC traders](glossary.md#npc-trader) are provisioned so (`Nia Freight 1`), a claimed
grant's ship is named so (`Ada Co 2`), and the console's `provision` names the ship so when it is given no name.

### The word filter

A server refuses the names its word filter holds, `NameNotAllowed`, whoever sends them: a company's and its first
ship's as it is founded, and a ship's as it is bought or its company renames it ([D-213](decision-ledger.md#d-213)). A name
an administrator gives a ship is not asked. The refusal goes to the sender alone, as a command
[never admitted](world.md#admission), and does not say which word it was.

The words are `mods/manifest/filters/names.yaml`, by language, short lists of English, French, German and Japanese to
start with; a name is held to all of them. A server changes them with an overlay's `filters/names.patch.yaml`, read as it
starts ([the word filter](server.md#the-word-filter)). They are no world content: a client's may differ.

| Listed as | Refuses |
| --- | --- |
| `word` | The word alone, or as one word of a name |
| `word*`, `*word` | What starts with it too, or ends with it |
| `*word*` | Any name that holds it, across a change of script too |

`Content::NameFilter` reads a name so, the same on every machine:

- Case, accents, wide and narrow forms make no difference, nor does katakana for hiragana; `ß` is `ss`, `æ` is `ae`.
- Digits and symbols stand for the letters they resemble (`0 1 2 3 4 5 6 7 8 9 @ $ € £ ! | +`), if no more than half of
  the word is of them: `T17` is no word. The name is read again with them as no letters, so a number after a word
  hides nothing.
- A word spelled in pieces of one or two letters is read together: `f u ck`, `f.u.c.k`. Longer pieces are words of
  their own, since a French `Mer de Glace` is innocent.
- An apostrophe, a soft hyphen or a zero-width character parts nothing. Where scripts change a word ends, as Japanese
  writes no spaces.
- An innocent word that holds a listed one is not refused for it: Scunthorpe, Essex, Dickens, a German compound.

It does not catch a word cut once into longer pieces (`fu cking`), a letter repeated (`fuuuck`), a Cyrillic or Greek
letter that looks like a Latin one, or a phrase of innocent words: an administrator renames those ships. The names of
polities and colonies are not asked.

### Selling a ship

`SellShip{shipId}` sells a ship docked at a station with a Dry Dock ([D-208](decision-ledger.md#d-208)) for
`Company::ResalePrice`: `stations.resaleBps`, half, of its hull's list price and of each tier fitted, whatever the
station's share, so a starter fetches 30,000 and one with cargo holds 43,500. The credits are made, as buying burned
more: content holds the resale below the least anyone can have paid, an operator who pays their share to themselves
included. The station takes nothing of it.

The ship leaves the world with its systems, its fuel and air, and what is left of a tote opened for them, which nothing
unloads. Its helm and its policy go with it, a protected return it holds through a [stargate pair](travel.md#stargate-pairs)
is given back as when a ship leaves another way, and its pad is free from the next step. A tender its company won is the
company's still, for another of its ships to work. Its ID is given to no other ship, and a closed freight contract keeps
it as a record. Checked in order, writing nothing when refused:

| Result | When |
| --- | --- |
| `UnknownTarget`, `NotAuthorised` | No such ship, or another company's |
| `NotDocked` | It is on its way, flown by hand or [under tow](travel.md#rescues) |
| `Travelling` | It sets out in this step |
| `InService` | A tank of its oxygen is being exchanged |
| `WrongVenue` | The station has no Dry Dock |
| `NotForSale` | Its hull has no price, or it is its company's last ship |
| `Encumbered` | Something of its own is unsettled: cargo, freight or [passengers](travel.md#passengers) aboard, arrears, a repair bill, a booking or a freight contract still open, a raid's insurance claim unpaid |

### Licences

A [polity](glossary.md#polity) licenses a company to buy the licensed goods its venues sell, the pulse
drive's units alone so far (an item's `licensed`, `data/trade-items/fuels.yaml`). Content refuses a
market row of a licensed item at a venue whose operator is not a polity. `Trade::Post`, which every
buy passes, a command's and a refuel's, refuses `NotAuthorised` a company's buy of one unless the
company holds the venue operator's licence (`Trade::MayBuy`), and any company's sell of one: only the
venue sells them. A standing policy never trades a licensed item, and estimates a venue's licensed
fuel only where its company may buy it.

- `Apply{organisationId}`, sent by a company's principal to a polity the AI runs, is granted at once
  for `licence.feeCredits` (50,000) in `balance.yaml`, paid evenly to the public accounts of the
  regions the polity governs, or to no one where it governs none (the Port Authority's). Refused
  `UnknownTarget`, `NotAuthorised` (a player directs the polity), `AlreadyLicensed` and
  `InsufficientFunds`, for the fee or for a [fine owed](#fines-owed) to the polity.
- `SetLicence{organisationId, companyId, granted}`, sent by a player's polity's director, grants or
  revokes, free. A grant to a company that owes the polity a fine is refused `InsufficientFunds`.
- Revoking (`Company::Revoke`) cancels the company's resting orders of licensed items at the polity's
  venues, their escrow returned. Units carried without a licence are contraband, which
  [customs](travel.md#customs) search for.

The licences are the company's `World::Licences`, in the order granted, shown in its snapshot.

### Fines owed

What a company cannot pay of an [override's fine](travel.md#the-emergency-override), of a
[rescue's fee](travel.md#rescues), of [fuel brought to it](travel.md#fuel-brought-to-a-ship) or of [customs'](travel.md#customs), it owes
(`World::Debts`, [D-140](decision-ledger.md#d-140)): an entry for each venue's or region's account, with
the polity or other organisation that ran it when the fine was made.

- **Paid first.** As each hour ends its account pays all it can of them, in the order first owed, before any
  berth fee (`manifest.berths`), wherever its ships are.
- **Interest.** As each day ends they grow by `charges.arrearsRateBps`, 10% a year, as
  [arrears](stations.md#arrears-and-seizure) do. They hold no ship, and no cargo is seized for them.
- **No licence.** No polity the company owes licenses it until that is paid.
- **Forgiven.** The player governing a region can forgive what a company owes it, whole, at any time
  ([a governor's fines](travel.md#a-governors-fines)).
- **Saved.** A load refuses one owed to no venue or region, of nothing, or twice to the same account.

A command on a ship is the owner's alone: the sender must be the principal its company names, or
it is refused `NotAuthorised`. An unknown ship, item or offer is `UnknownTarget`.

### The social score

Every company, a player's and an NPC's alike, has a social score ([D-215](decision-ledger.md#d-215)): from 0 to
1,000, 500 for everyone at the start. A mark moves it, for conduct the world settles at one place:

| Conduct | Points | Worth, for a good mark | Where |
| --- | --- | --- | --- |
| A freight contract failed, or delivered | -40, +10 | its fee | the contract's end (`Freight::Settle`) |
| A public tender's contract failed, or fulfilled | -40, +10 | its total | the contract's end (`Procurement::Settle`) |
| A loan defaulted on, or repaid | -50, +10 | what was borrowed | the loan's end |
| [Passengers](travel.md#passengers) not brought where they were going, or brought in time | -20, +10 | their fare | as they leave the ship |
| Contraband found by [customs](travel.md#customs) | -60 | | as the ship docks |
| A fine for an [override](travel.md#the-emergency-override) | -40 | | as the journey starts |

- **It drifts** a twentieth of the way back to 500 each day, a point at least, so half of a mark is lived down in
  two weeks. The drift is worked out as the score is read (`World::ScoreOf`), not stepped.
- **It is not farmed.** A good mark is made only for a deal of 1,000 credits, and once a week for each kind, so
  arranged deals hold a company at most 25 points a kind above the start. A company's own freight,
  and a tender of the government its principal directs, mark nothing. A contract short only by what
  was taken from it on the way is no failure.
- **Nothing reads it**: no price, refusal, choice or licence. `policy` holds a world of other scores to the same steps.
- **Who sees it.** Everyone sees every company's score, and the score of the company whose player directs a government;
  its own company alone sees its latest twelve marks and their reasons.

The score is `World::SocialScore` on the company once it has a mark (`manifest/world/Social.h`); the numbers are
`social` in `balance.yaml`.

### Provisioning a player

A player starts with a company, credits and one ship parked at the scenario's starter venue,
trading at once; no region or [polity](glossary.md#polity) is made for them
([D-089](decision-ledger.md#d-089)). `Provision` names the new principal's ID, display name,
company name and ship name ([naming a ship](#naming-a-ship)). The host sends it as the Administrator, for anyone. A player sends it for themselves
alone, as a server's player does from the graphical client ([D-122](decision-ledger.md#d-122)): it is
the one command admission takes from a principal the world does not have yet
(`Command::Newcomers::Admitted`), and it is rejected `NotAuthorised` when it names another
principal, so the principal is always the sender's, never the payload's. It makes, in one step:

- the principal, with its starting market [reports](glossary.md#report-market) (`Trade::Seed`;
  see [trading](trading.md));
- the company, with an empty stock and an account of `company.startingCredits` from
  `data/tuning/balance.yaml` ([D-077](decision-ledger.md#d-077));
- a ship of the scenario's `starterHull`, its hold empty, every oxygen tank full, every scrubber
  cartridge fresh, its reaction mass tanks and pellet magazine full, connected to the venue's
  [life support](glossary.md#life-support), and parked on a free pad of the starter venue that its
  hull fits (`Travel::Fleet::Park`).

Where a scenario lists `starterVenues`, the player starts at whichever of them and the starter venue
has room and the least busy planet. A planet is as busy as the ships docked there or on their way, over
its pads, and each stargate out from the starter venue's planet counts as a tenth more
(`company.starterGateShare`). So players start at the hub and then farther out as it fills.

It is refused `MalformedPayload` for an empty principal ID or one longer than admission allows. The
company's name and then the ship's are refused as [names](#naming-a-ship) are. Then
`AlreadyProvisioned` for a principal the world has, `NoPadFree` when no pad at the venue fits the
starter, and `NoServiceFree` when every life-support connection there is taken. A refusal issues
no ID. One principal has one company.

Content checks the starter venue when it loads ([content](content.md)): it must be one of the
scenario's venues, public and operational, with more life-support connections and more pads the
starter fits (display pads aside) than the scenario has [NPC traders](glossary.md#npc-trader), so a
player always has one left. The starter hull must have a `mass` to fly with. Both scenarios start
players in `HullLoneTraderStarter`, at Kaupangr (`trading`) and Jorvik (`governance`).

### Holdings and the hold

A company's goods are in one of two places. At a venue they are a holding in the company's stock,
owned there whether or not a ship is docked. Aboard a ship they are a lot in its cargo, the
company's still, at no venue. Trading only ever touches holdings: a fill adds to or takes from the
holding at the order's venue ([trading](trading.md)). The ship is how a holding at one venue becomes
a holding at another.

A ship's hold is computed, never stored. It is its hull's `CargoVolume` stat with each fitted
system's effect at its tier, as the effect catalogue says (`Core::ShipStat`), and must be a whole
number of totes up to `kMaxHoldTotes`. The loader, the commands, the save check and the query all
read it through `World::Identities::Hold`, which `RegisterCommands` installs; `Room` says what is left of it
for an item, by volume. Only the systems a
company bought count.

The bounds, in `source/game/config/include/manifest/config/SimulationConfig.h`:

| Constant | Value | What it bounds |
| --- | --- | --- |
| `kTotesPerIbc` | 8 | Totes to the cubic metre. |
| `kLitresPerTote`, `kLitresPerCase` | 125, 1 | What each takes of a hold. |
| `kMaxHoldTotes` | 11,520,000 IBCs in totes | A ship's hold: the largest hull class's envelope. |
| `kMaxWarehouseTotes` | 100 holds | One owner's holding of one item at one venue. |

### Loading and unloading

`Load` moves totes of an item from the company's holding at a venue into the ship's hold; `Unload`
moves them back. Neither changes the goods' owner or their total. The payload names the ship, the
venue the sender believes it is at, the item and a count. The checks, in order:

1. The ship exists and the sender's company owns it.
2. It is docked (`NotDocked`) at that venue (`WrongVenue`).
3. The item is one of the scenario's, and the count is above 0 (`InvalidQuantity`).
4. Enough is there to move (`InsufficientStock`). Loading counts only available totes: totes
   reserved by a sell order stay in the warehouse.
5. There is room (`CapacityExceeded`). Loading needs free hold: the hold less every lot and one tote
   for each tote opened for life support. Unloading needs room in the warehouse:
   `kMaxWarehouseTotes` less what the holding has and what the company's resting buy orders for the item there may still
   fill.

Moved, the goods are charged the venue's [handling](stations.md#fees-by-fee-class), once at each end.

An emptied holding or lot is removed, so nothing is kept as a record of zero.

The sequence shows a player's first run with these commands and the order book's.

```mermaid
sequenceDiagram
    participant H as Host
    participant P as Player
    participant W as World
    H->>W: Provision (company, credits, ship at Phestos)
    P->>W: Trade.Place buy at Phestos
    W-->>P: fill: holding at Phestos
    P->>W: Company.Load into the hold
    P->>W: Travel.Travel to Briseis
    W-->>P: journey Arrived
    P->>W: Company.Unload: holding at Briseis
    P->>W: Trade.Place sell at Briseis
    P->>W: Company.Upgrade with the profit
```

### Upgrades

A company spends its credits on its ship's systems: a bigger hold, bigger reaction mass tanks, a longer
oxygen bank and an algae recycler ([D-096](decision-ledger.md#d-096), [D-202](decision-ledger.md#d-202)). An offer sells the tiers of one ship skill node at a cost a
tier. `Upgrade` names the ship, the offer and the tier bought, which must be one above the ship's,
so a request repeated for a tier the ship has is refused `AlreadyFitted` and pays nothing. The
ship must be docked, at a station with [Outfitting Lines](stations.md#station-upgrades). The checks, in order:

1. The ship and its owner; the offer, a ship's, of a skill of the [game mode](glossary.md#game-mode)
   (`UnknownTarget`).
2. Docked (`NotDocked`), at a station with Outfitting Lines (`WrongVenue`); a tier above 0 (`InvalidQuantity`); not fitted already (`AlreadyFitted`).
3. The next tier, at most the offer's `maxTier`, and the systems with it fit the hull
   (`NotFittable`).
4. The hold it would give is a whole number of totes up to the largest and still holds what is
   aboard (`CapacityExceeded`).
5. The price is the one `Upgrade` quotes (`InvalidPrice`): it has moved since the buyer saw it.
6. It is in the company's account (`InsufficientFunds`).

It then pays the price and fits the tier ([D-206](decision-ledger.md#d-206)). The *list price* is the offer's cost, less
a tenth (`stations.refitDiscountBps`) where the station has Refit Docks. The station's operator posts their share of it,
`upgradeShareBps` among the station's [fees](stations.md#setting-fees-the-operators-command), a fifth until they post another, which goes into the
station's account. The rest of the list price at a fifth, 80%, is the same whatever the share, is paid to no one
and leaves the economy, so a lower share is a lower price. `Company::UpgradePrice` gives both, for a tier of cargo
holds at a station without Refit Docks:

| Share | Price | The operator's |
| --- | --- | --- |
| 5% | 22,950 | 1,350 |
| 20% | 27,000 | 5,400 |
| 35% | 31,050 | 9,450 |

The graphical client buys from
[the ship's skill tree](client.md#the-skill-trees).

What a ship may carry is one rule, `Fits` in `Company.cpp`, which the purchase and the save check
share. Each system must be a Skill node of the game mode that targets a ship
[effect](glossary.md#effect), at a tier up to its `maxTiers`. No two systems may share an effect or
an exclusive group. The hull must list the effect in its `fitableEffects`, and every prerequisite
must be fitted at its tier.

Four offers are a ship's; the rest are a [station's](stations.md#station-upgrades):

| Offer | Skill | Effect a tier | Cost a tier | Tiers |
| --- | --- | --- | --- | --- |
| `OfferCargoHolds` | `SkillShipCargoHolds` | `CargoVolume` +2,400 totes | 27,000 | 1 |
| `OfferFuelBunkers` | `SkillShipFuelBunkers` | `FuelCapacity` +18 t of reaction mass | 30,000 | 1 |
| `OfferLifeSupport` | `SkillShipLifeSupport` | 15 days more in the oxygen bank, its tanks arriving empty | 9,000 | 3 |
| `OfferAlgaeRecycler` | `SkillShipAlgaeRecycler`, on Life Support | 25%, 40%, 50% of the oxygen and scrubbing supplied | 12,000 | 3 |

The cargo-hold price is above a new company's starting credits and within what one good run
leaves, so the first upgrade is earned by trading. The starter's 160-tote hold becomes 2,560 with
it. The effects' amounts are in `source/game/effects/src/EffectCatalogue.cpp`; the skills are in
`data/skill-tree/spaceship.yaml`.

### Hulls

`data/ships/hulls.yaml` authors each hull as built, before any system. A value the design has not
chosen is left out, not guessed.

| Field | Meaning |
| --- | --- |
| `baseStats` | Stats by `EffectStat` name. `CargoVolume` is the hold in totes; `FuelCapacity` the reaction mass tanks in tonnes. |
| `fitableEffects` | The effects it has a slot for; none means no upgrade. |
| `occupants` | The people aboard on a long journey; life support and berth fees scale with them. |
| `oxygenBank` | Its [oxygen tanks](glossary.md#oxygen-tank)' type (`data/ships/oxygen-tanks.yaml`) and its endurance in days, from which content makes its tanks: as many as its occupants breathe in that time, never fewer than two ([D-162](decision-ledger.md#d-162)). Outside the hold. |
| `scrubberCartridges` | The [cartridges](glossary.md#cartridge) its scrubber holds. |
| `pelletMagazine` | The pellets its drive's magazine holds, in kilograms, outside the hold: [fusion pellets](glossary.md#fusion-pellets) for the torch, deuterium for the hauler, pulse units for the pulse drive. |
| `mass` | Kilograms, felt only in collisions. Required of a scenario's starter hull. |
| `price` | Its list price in credits, for which a dry dock [sells it](#buying-a-ship); left out, it is not for sale. |

| Hull | Hold | Notes |
| --- | --- | --- |
| `HullLoneTraderStarter` | 160 totes | The starter: one occupant, three 10 kg cylinders of oxygen, one cartridge, 4 t of tanks, a 12.5 kg magazine, 20 t; slots for cargo holds, fuel bunkers, life support and an algae recycler. |
| `HullCompactSingle` | 32 totes | A personal shuttle ([ships plan](ships-plan.md#the-compact-ship)): one occupant, two standard oxygen tanks and four cartridges for 120 days, 1.5 t of tanks, a 12.5 kg magazine, 8 t, on a shuttle's pad; slots for fuel bunkers, life support and an algae recycler, and none for cargo holds. |
| `HullTraderLongHaul` | 7,200 totes | The hull the full ship skill tree is balanced against, six crew and two standard oxygen tanks; no scenario starts a player in it or sells its tiers. |
| `HullFreighterMedium` | 4,000 totes | A 2,500 t freighter on the hauler fusion drive, four crew, two standard oxygen tanks; the trading scenario grants one ([Hull grants](#hull-grants)). |
| `HullPulseCarrier` | 160,000 totes | A 12,000 t bulk carrier on the pulse drive, twelve crew, six standard oxygen tanks, a 25,000-unit magazine and no reaction mass tanks; on a cruiser pad, so it docks only at a dry dock ([ships plan](ships-plan.md#the-pulse-carrier)). |
| `HullShuttle` to `HullTitan` | 21 to 1.7 million totes | One military type for each [pad class](glossary.md#pad-class); a name, a description, a drive and a first-guess hold alone. |
| `HullSloop`, `HullBrig`, `HullGalleon`, `HullFreighter`, `HullHauler`, `HullBarge`, `HullCarrier`, `HullSupercarrier`, `HullArk` | 270 to 20 million totes | Civilian and merchant types, each on the smallest military class it fits, as sparsely authored. |

A hull's size and the berth class it docks at are a separate record of the engine's, a
`Dock.VehicleDefinition` in `data/docks/hulls/` (the starter is a skiff, the compact single-seat a
shuttle), and its drive is in
`data/docks/drives/`. Which berth a hull fits is Jettison's rule
([docks](../../jettison/docs/docks.md#which-berth-a-vehicle-fits)); the drives are in
[travel](travel.md).

### Saves

A company's components (`Company`, `Account`, `Stock`, `Ship`, `Cargo`, `Systems`) are world state
and saved with it ([persistence](persistence.md)). A save that breaks a rule above does not load:
a ship carrying more than its hold, systems that do not fit, out of order or below tier 1, a
holding past `kMaxWarehouseTotes`.

## Using it

### From the console

The development console sends these commands on a hosted world
([the console](console.md)). As the host, without a connection, a player's command names the
principal first:

```text
host trading
provision Ada "Ada Co"
step
observe Ada
trade buy Ada VenueKaupangr ItemFurs 2 <ask>
step
cargo load Ada Ship1 VenueKaupangr ItemFurs 2
step
fit Ada Ship1 OfferCargoHolds 1
step
```

`observe Ada` shows the company (`Company1 'Ada Co': 25000 credits`), its holdings by venue, and
each ship with its dock, cargo and `hold of 160 totes`. On a new company the `fit` line steps to
`Manifest.Company.Upgrade: InsufficientFunds`. These lines are from
`source/tools/console/tests/ManifestConsoleTests.cpp`.

### From C++

A test or a tool admits the payload as a request and steps the world; the receipt's outcome is the
`Result`. From `source/game/company/tests/CompanyTests.cpp`, where `Run` admits as the actor's next
request and steps once:

```cpp
REQUIRE(hosted.Provision("Ada") == Result::Succeeded);
const Upgrade holds{"Ship1", "OfferCargoHolds", 1};
CHECK(hosted.Run(kAda, kUpgrade, holds) == Result::InsufficientFunds);

Credits(hosted, "Company1").balance = 29590;
CHECK(hosted.Run(kAda, kUpgrade, holds) == Result::Succeeded);
CHECK(hosted.Seen(kAda).ships[0].hold == 2560);
```

A player reads their company through their [snapshot](glossary.md#snapshot-query): `Query::Observe`
returns a `CompanyView` (credits, holdings, ships, orders, bids), each ship a `ShipView` with its
cargo, hold, systems, life support and fuel ([the hosted world](world.md)).

### Authoring an offer

An offer is a versioned record under `data/offers/`, `data/offers/offer-cargo-holds.yaml`:

```yaml
version: 1
offerId: OfferCargoHolds
skillId: SkillShipCargoHolds
target: Ship
cost: 27000
maxTier: 1
```

Content refuses an offer with no ID or target, a cost below one credit, a skill that is not a ship
system, or a `maxTier` outside 1 to the skill's `maxTiers`. `Ship` is the only target. To let a
hull take it, list the skill's effect in the hull's `fitableEffects`.

## Limits and open work

- One company a player, and no command transfers a ship to another. The client flies the first of a company's ships
  alone; the rest trade by their policies.
- No command refits or removes a system but with its whole ship, and a system adds no mass.
- Only tier 1 of two systems is on sale; the long-haul trader's tiers are not offered.

## Decisions

The decisions for this feature are in
[the decision ledger](decision-ledger.md#companies-ships-and-cargo). The key ones:
[D-077](decision-ledger.md#d-077) (starting credits), [D-087](decision-ledger.md#d-087) (totes),
[D-089](decision-ledger.md#d-089) (a company and a ship at a neutral spaceport),
[D-096](decision-ledger.md#d-096) (upgrades), [D-215](decision-ledger.md#d-215) (the social score), [D-044](decision-ledger.md#d-044) and
[D-045](decision-ledger.md#d-045) (the compact ship and the starter's life-support space). How they
were built is in [history](history/stage-4-trading-plan.md#delivered-w16-2026-11-20) (onboarding)
and [history](history/stage-4-trading-plan.md#delivered-w08-2026-11-20) (upgrades).

## Source

| Where | What |
| --- | --- |
| `source/game/company/include/manifest/company/Company.h` | The payloads, command names, system names and `RegisterCommands`. |
| `source/game/company/src/Company.cpp` | The commands, `Fits`, the hold and fuel-tank rules, and the stations' systems. |
| `source/game/world/include/manifest/world/State.h` | `Company`, `Account`, `Ship`, `Holding`, `Stock`, `Lot`, `Cargo`, `Fitting`, `Systems`. |
| `source/game/content/include/manifest/content/Definitions.h` | `OfferDefinition`, `CompanyTuning`, the scenario's `starterHull` and `starterVenue`. |
| `data/ships/hulls.yaml`, `data/offers/`, `data/tuning/balance.yaml` (`company`) | The hulls, the offers, the starting credits and founding price. |
| ctest `company` (`source/game/company/tests/CompanyTests.cpp`) | Provisioning, moves, upgrades, saves; also `content`, `data`, `query` and `console`. |

The module depends on `content`, `world`, `command`, `trade` and `travel`
([architecture](architecture.md)).
