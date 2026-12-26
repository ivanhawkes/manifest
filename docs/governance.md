# Regions, governors and public projects

A planet's people live in [regions](glossary.md#region). Each region is its own economy, with its
own households, treasury and knowledge, and some organisation may govern it. This document covers
who governs a region, how a player founds a homeworld, and how a region develops: its public
[projects](glossary.md#project), the [tenders](glossary.md#tender) that buy their inputs from
companies, and the sealed [bids](glossary.md#bid), contracts and bonds behind them. It is for a C++
developer new to Manifest. The rules are the `procurement` module's (`source/game/procurement`),
founding is the `company` module's, and the state is the `world` module's.

What households need, earn and pay is in [the regional economy](economy.md). How a tender's budget
is priced is in [prices](pricing.md#prices-for-tenders). How a ship's standing policy bids on
tenders and works its contracts is in [policies](policies.md#contracts).

## Concepts

| Term | What it is |
| --- | --- |
| [Region](glossary.md#region) | `World::Region`: the one owner of a population. It names its [planet](glossary.md#planet), its civilisation and its governor, and holds its population, health and happiness. Its money is in two accounts of its own, `PublicAccount` (the treasury) and `HouseholdAccount`. |
| [Organisation](glossary.md#organisation) | `World::Organisation`: a body that governs a region or operates a station. Its kind is `Polity` or `Corporation`, and its `principalId` names the player who directs it, empty for one the AI runs. |
| [Governor](glossary.md#governor) | The organisation a region's `governorId` names. A region with none is open to founding. |
| [Polity](glossary.md#polity) | An organisation of kind `Polity`: a government. Founding creates one. |
| [Founding](glossary.md#founding) | A company paying a region's treasury to make a new polity, directed by its player, the region's governor: the player's homeworld. |
| [Buying a region](glossary.md#buying-a-region) | A company paying an AI-run region's treasury for its decision rights, the buyer's polity governing it from then on. |
| [Knowledge](glossary.md#knowledge) | `World::Knowledge`: the [skills](glossary.md#skill-node) a region knows and the [recipes](glossary.md#recipe) unlocked there. |
| [Facility](glossary.md#facility) | One of a region's facilities, `World::Facility` in its `World::Facilities`: a `Workshop`, a [power plant](economy.md#power), one of [industry's](economy.md#industry) or a ruined world's [remediation](economy.md#kinds-of-world), operational or not. |
| [Project](glossary.md#project) | `World::Project`: a region's public work, a tuning project by ID. Its delivered inputs are its own, at the station (`World::Stock`) and then on the ground; once they have all landed it works for some days, then unlocks a recipe, teaches a skill or builds a port or a facility in its region. |
| [Development queue](glossary.md#development-queue) | A region's projects in order. Only the head, the first not done, tenders and works. |
| [Tender](glossary.md#tender) | `World::Tender`: a region's public call for a number of [totes](glossary.md#tote) of one item, delivered to one venue, within a budget in whole [credits](glossary.md#credit). Its terms are posted to every player. |
| [Bid](glossary.md#bid) | `World::Bid`: a company's sealed offer to deliver a tender's totes for a total, with the influence it has paid on it. Only its own company sees it. |
| [Corruption](glossary.md#corruption) | A region's `corruption`, 0 to 1: how far [influence](glossary.md#influence) sways its government's awards. Authored, never a player's to set. |
| [Influence](glossary.md#influence) | Credits a company pays with a bid to sway a corrupt government's award: charged as the bid is accepted, removed from the economy, never refunded. |
| Contract | A tender once awarded: the winning company owes the totes by the delivery close and is paid as it delivers. |
| [Performance security](glossary.md#performance-security) | The bond the winner locks at award, a share of its total, returned on full delivery and partly forfeit on default. |
| Relief tender | A tender for an essential its households are short of, delivered to the region's households rather than a project ([relief](glossary.md#relief)). |
| Development policy | `World::Development`: a player governor's standing order for the AI issuer to tender its head project's inputs within a spending limit. |

## How it works

### Who governs a region

The [scenario](glossary.md#scenario) seeds every region with its governor, or none. In the
governance scenario (`data/scenarios/governance.yaml`) Glaukos East, Glaukos West and the Cassiopea
Lowlands are governed by AI-run polities, and Glaukos North and Glaukos South have no governor.

A region has three states, by its governor:

| Governor | Who acts for it |
| --- | --- |
| None (`governorId` empty) | No one. It is open to founding. Its economy still runs. |
| An organisation with no `principalId` | The AI: the AI issuer tenders for its projects and its households' relief. It is for sale. |
| An organisation directed by a player | That player, by command. With a development policy set, the AI issuer also tenders for it, within the policy's limit. |
| A company's puppet government | Its player, by command, as for any polity they direct: a polity with a control link to the company whose [colony](economy.md#a-companys-colony) it governs (`World::Puppet`, [D-161](decision-ledger.md#d-161)). Its treasury stays public money. It is no homeworld and not for sale. |

The rights follow from this. A command that acts for a region (publishing and cancelling tenders,
queueing and cancelling projects, setting the policy, setting its
[wage tax](economy.md#a-regions-wage-tax), its [fines and their forgiving](travel.md#a-governors-fines), its [bans](travel.md#customs)) is the principal's who directs its governor, and no
one's for an AI-run region, whose wage tax the AI steers and whose fines are the tuning's. Bidding, delivering and abandoning are a company's, sent by its
principal. The governor's own player bids through their company like anyone else, and the region's
treasury and the company's account stay separate even when one player controls both.

A new player is not given a region: provisioning gives a company and a ship at the scenario's
[starter venue](glossary.md#starter-venue) ([companies](companies.md#provisioning-a-player)).

### Founding a homeworld

`Manifest.Company.Found` (`Company::Found`) names a region, the founder's company and the new
polity's display name. It checks everything before it writes anything, in this order:

| Refusal | When |
| --- | --- |
| `UnknownTarget` | The region or company does not exist. |
| `NotAuthorised` | The sender is not the company's principal. |
| `MalformedPayload` | The display name is empty. |
| `Governed` | The region already has a governor. |
| `AlreadyFounded` | The sender already directs a region's governor, founded or bought, a colony's puppet aside: one homeworld each. |
| `InsufficientFunds` | The company's account holds less than `company.foundingPrice`. |
| `CapacityExceeded` | The treasury has no room for the price. |

Accepted, the company pays `company.foundingPrice` (`data/tuning/balance.yaml`, a test value)
into the region's `PublicAccount`. This is a one-way transfer: the treasury stays public money. A
new `Polity` organisation is created, its ID issued as `Organisation<n>`, directed by the sender,
and becomes the region's governor in the same step. The region's population, accounts, condition,
knowledge, facilities and projects carry on as they were. Where the planet's main station serves the
region, the new polity also takes over the planet's gates, and the player sets their fares
([gate fares](travel.md#gate-fares)).

Two founders of one region in one step race by request order: the first founds it and the second
is refused `Governed`. No command takes a region from the player who governs it, so a founded or
bought region stays theirs while they are away. When no region is left ungoverned, founding is
refused and the region view lists none open.

A region the frontier [generated](space-plan.md#a-generated-frontier-l12) is founded by the same command, but no one
lives there, so its founder then settles it: `StartColony` and `DeliverColony` are accepted on the
sender's own region while no one lives in it, as they are on one no one governs
([economy: a company's colony](economy.md#a-companys-colony)). Its goods and settlers go by a stargate pair opened to
its system, and once they are in, its company may build its port, which opens its market. The homeworld keeps the
government its founding made, so there is no puppet, and if the colony fails its people leave and the region stays its
founder's to settle again.

#### Region supply

A world keeps some of its regions open to founding as players take them ([D-076](decision-ledger.md#d-076),
[L42](kanban/03-done/corporate-power/p7-ft-l42-region-supply.md)). The share open is the regions no one governs over all its
regions, and a scenario's `openShare` is the range it is kept in; `stargates`, which the servers run, has one, and a
scenario without one never generates for this.

- **As players found.** At the end of each `frontier.intervalDays`, a share below `least` has star systems generated
  until it is reached, `frontier.mostSystems` at most in the interval, so a rush of founders is met over weeks. They
  are the frontier's: beyond the farthest system, made from the world's seed, moving and changing nothing there is.
- **At launch.** The server's `launchRegions` ([the settings file](server.md#the-settings-file)) has a new world make
  exactly that many regions in its first step (`Manifest.Company.LaunchRegions`), fewer if the share reaches `most`.
- **A crowded map** grows its system whatever the share ([D-167](decision-ledger.md#d-167)), so crowding may take the
  share past `most`. That system counts towards the interval's `frontier.mostSystems`.

### Buying a region

A region the AI runs is for sale ([D-147](decision-ledger.md#d-147)). `Manifest.Company.Buy`
(`Company::Buy`) names the region, the buyer's company and the most the buyer will pay. Its price,
`World::RegionPrice`, is worked out in the step the command runs, from `company.regionPrice` in
`data/tuning/balance.yaml`:

- `creditsPerPersonRank` for each of its people for each rank its six best skills have reached on average,
  1 where it knows none;
- less up to `mostUnhappyDiscount` of that as its people's happiness falls from 100 to nothing, so
  a region run down is cheap;
- times `portfolioGrowth` for each region the buyer governs already, so a portfolio grows dearer and
  a newcomer's first stays cheap;
- less what the region owes the buyer's company in default, as far as the price goes, that much of the debt then paid
  ([credit](economy.md#credit)).

At the first guesses, a colony of 50,000 people at rank 1 costs 250,000 credits, and a developed
port of 125,000 at rank 4 costs 2,500,000. The command checks everything before it writes anything,
in this order:

| Refusal | When |
| --- | --- |
| `UnknownTarget` | The region or company does not exist. |
| `NotAuthorised` | The sender is not the company's principal. |
| `NotForSale` | No one governs the region (it is founded, not bought) or a player does. |
| `LimitReached` | The company gained a region on the planet, by founding, buying or a colony, fewer than `company.expansionCooldownDays` (3) ago ([D-161](decision-ledger.md#d-161)). |
| `InvalidPrice` | The price is more than the most named. |
| `InsufficientFunds` | The company's account holds less than the price. |
| `CapacityExceeded` | The treasury has no room for the price. |

Accepted, the price goes into the region's `PublicAccount`, as founding's does, and the polity the
buyer directs governs the region from this step: their homeworld's, or a new one named for their
company where they direct none, so a player has one government however many regions it holds. Only
the decision rights change hands. The treasury stays public money; the companies, ships and stations
in the region keep their owners; its people, condition, knowledge, facilities and projects carry on,
and so do its open tenders, awarded contracts, queue, wage tax, minimum wage, quota and basic income, which the new
governor changes by command. A player's region's development policy is off until they set it, so the AI
issuer tenders nothing more for the region, and its relief tenders stop; a region the world's own trader
bought keeps the AI's, its queue, tenders and reliefs, since its principal sets none
([D-172](decision-ledger.md#d-172)). The planet's gates come with the
region whose main station serves them, as at founding. Two buyers in one step race by request order:
the second is refused `NotForSale`.

**A planet's cooldown.** A company that has just gained a region on a planet, by founding, buying or a
[colony](economy.md#a-companys-colony), may buy another there only once `company.expansionCooldownDays` (3
simulation days) have passed since, so no company takes a new planet at once and its rivals have time to
bid against it ([D-161](decision-ledger.md#d-161)). Holding a port there gives no control of its own.

**NPC companies** buy too, through the same command. As each day's last step ends,
`manifest.purchases` lets each company whose principal is the world's own and governs no region buy
the region the AI runs that costs it least, by region ID of equals, once its account holds
`company.npcReserveTimes` the price. They hold one region each for now.

**No looting.** A governor's tender could otherwise carry the whole treasury as its budget for a few
totes their own company wins. A player's tender's budget is held to `procurement.mostBudgetTimes`
what the AI issuer would offer for the same totes at the same venue (see
[publishing](#a-tenders-life)), for founded homeworlds as for bought regions.

### Projects and the queue

A project is defined once, in the tuning's `projects` list (`Content::ProjectDefinition`): its
required skills, its inputs in whole totes, its `workDays`, its `priorityPremium` (how urgently
its tenders are priced), the `facility` it is worked at, if any, the least AI `capability` its region must have ([compute](economy.md#compute)), and exactly one of `unlocksRecipe`,
`teachesSkill`, `builds`, a kind of facility, or `buildsPort`, its region's [public port](stations.md#public-ports) (L85). One that teaches a skill raises it to its `rank` (1 unless given, at most the skill's
`maxTiers`) and needs the rank below known. A region's `projects` in the scenario seed its queue, in
order, and each may need what one before it teaches.

A project's phase is `World::ProjectPhase`. The diagram shows how it moves.

```mermaid
stateDiagram-v2
    [*] --> Queued: queued behind the head
    [*] --> Tendering: queued as the head
    Queued --> Tendering: becomes the head
    Queued --> Cancelled: CancelProject
    Tendering --> Cancelled: CancelProject
    Cancelled --> Queued: Queue again
    Tendering --> Working: inputs held, skills known, facility up
    Working --> Paused: facility not operational
    Paused --> Working: facility operational
    Working --> Done: last step of work
    Done --> [*]
```

- **The head.** Each region has at most one project under way (`Tendering`, `Working` or
  `Paused`), the lowest `queued` place. As it is done or cancelled, the next `Queued` one
  becomes the head, `Tendering`.
- **Coming down.** What is delivered to a project waits at the station for [the haul](economy.md#the-haul), an hour or
  two, and lands in its `store`. The region's treasury pays, as far as it goes. A cancelled project's goods stay where
  they are.
- **Starting.** `manifest.projects` starts a `Tendering` project the step every input has landed in its `store`,
  its region knows each required skill at its rank, the project's facility is operational and the region has the AI capability it takes. The
  inputs are consumed all at once, and it works from that step.
- **Working.** It works one step at a time while its facility stays operational and its region's AI capability is enough, and is `Paused`
  while not. A region's AI capability adds to a day's work on one that teaches a skill ([compute](economy.md#compute)). `workDays` are whole days at the fixed step.
- **Done.** Its last step of work adds its recipe or skill to its region's `Knowledge`, a
  skill at the project's rank, adds its facility to its region's `Facilities`, or leaves its public port to the ports' system to build. Nothing takes a rank back, the loss of a facility included. A skill taught can start a project queued behind
  it: in the governance tuning, `ProjectSmeltersGuild` teaches `SkillSmelting`, which
  `ProjectBronzeMetallurgy` requires.

A project's goods are its own: nothing acts for a project, so no order or other project can spend
them.

The governor's director manages the queue with two commands. `Manifest.Procurement.Queue` appends
a tuning project at the back (`AlreadyQueued` if it is queued, under way or done there, its rank is known or its facility stands, though one done that built a power plant or a server farm is worked again; a [remediation](economy.md#kinds-of-world) `UnknownTarget` off a ruined world whose market is open; the public port
needs the region's port site, `UnknownTarget` with none and `SiteTaken` where a company holds it); a
`Cancelled` one is taken up again at the back, with what it holds.
`Manifest.Procurement.CancelProject` takes out a `Queued` or `Tendering` project (`Closed` once
it is working, paused or done). Its open tenders are cancelled, their budgets returned. Its awarded
contracts run on and deliver into its `Stock`, which it keeps, with what has come down. There is no reordering: cancel and
queue again.

### A tender's life

A tender is an entity of kind `Tender`, its ID made of its region, its project or need, its item
and a count (`Procurement::TenderId`). Its terms freeze when it is published; a change is a
cancellation and a new tender. The diagram shows its states (`World::TenderState`).

```mermaid
stateDiagram-v2
    [*] --> Open: Publish, budget reserved
    Open --> Cancelled: Cancel before the bid close
    Open --> Unawarded: bid close, no fundable bid
    Open --> Awarded: bid close, winner locks its bond
    Awarded --> Fulfilled: last tote delivered
    Awarded --> Defaulted: delivery close short, or Abandon
```

**Publishing.** `Manifest.Procurement.Publish` names the region, the project, the item, the venue
(one serving the region), the totes, the budget in whole credits, and the bid and delivery windows
in whole simulation days. The totes must be at most what the head project still needs of the item,
beyond what it holds and what its live tenders already call for. Publishing moves the budget from
the region's `PublicAccount` into the tender's own `TenderAccount`, so the money is spent once and
no one else's while reserved. The bid close is the publishing step plus the bid window. Its budget
may be at most `procurement.mostBudgetTimes` what the AI issuer would offer for the totes there
(`Trade::Budget` of the tender price (`Trade::Pricer`), with the project's premium), and an item the venue has no
price for cannot be tendered: both are refused `InvalidPrice` ([D-147](decision-ledger.md#d-147)).

**Bidding.** `Manifest.Procurement.Bid` places a company's one sealed bid on an open tender: a
total from 1 to the budget, for all the totes by the delivery close, and any
[influence](#corruption-and-influence) paid with it. Send revision 0 for a new bid;
a replacement sends the bid's current revision, and a stale one is refused `StaleRevision`.
`Manifest.Procurement.Withdraw` takes it back. Each bid keeps the step and request order it was
last accepted at. No goods or money are reserved for a bid.

**The award.** As the bid close's step runs, after the step's commands, `manifest.tenders` closes
each tender in ID order. The bids are ranked by lowest score, its total less what its influence
sways ([below](#corruption-and-influence)), then earliest accepted, then company ID, and the first
whose company can fund the bond wins (`Award::Lowest`, or `PastUnbonded` when lower bids were
passed over). The contract is at the bid's total, never its score. The bond, `procurement.performanceSecurityRate` of the total rounded
up, moves from the winner's account into the tender's `BondAccount`. Because awards run in order,
an earlier award's bond can spend what a later one needed. The budget beyond the total returns to
the treasury, the delivery window starts, and the winner, total, bond and reason are posted. With
no fundable bid the tender closes `Unawarded` (`NoBids` or `Unbonded`) and its budget returns.
Every bid is dropped either way, so losing bids stay their bidders' alone.

**Delivery.** `Manifest.Procurement.Deliver` unloads the tender's item from the winner's ship,
docked at the tender's venue before the delivery close, straight into the project's `Stock` (or,
for a relief tender, the region's households'). It takes at most the totes still owed and the room
the warehouse has; the rest stays aboard. Goods are the supplier's until accepted. Each delivery is
paid what it adds to `World::Owed`: after q of Q totes the supplier has been paid T q / Q in all,
rounded to the nearest credit, a half up, in exact integer arithmetic. The last tote pays the rest
of T, returns the whole bond, and the tender is `Fulfilled`.

**Default.** At the delivery close, before that step's awards, a contract short of its totes is
`Defaulted`; `Manifest.Procurement.Abandon` makes it so at once. Accepted goods and payments
stand. The tender account's rest returns to the treasury. The bond's undelivered share,
bond (Q - q) / Q rounded down, is forfeit to the treasury, and the rest goes back to the supplier.

The money moves only between accounts, never minted or lost, but for influence, which leaves the
economy. The diagram shows its paths.

```mermaid
flowchart LR
    treasury["Region PublicAccount"] -- "Publish: budget" --> tender["TenderAccount"]
    tender -- "award: budget less total" --> treasury
    tender -- "each delivery: its share" --> company["Supplier CompanyAccount"]
    tender -- "close or default: the rest" --> treasury
    company -- "award: bond" --> bond["BondAccount"]
    bond -- "fulfilled: all; default: delivered share" --> company
    bond -- "default: undelivered share" --> treasury
```

A worked example from the bond's rules: a winning total of 10,000 credits locks a 1,000-credit
bond. Seven of ten totes delivered, then a default: the supplier has been paid 7,000, recovers 700
of its bond and forfeits 300 to the treasury.

#### An expedition's tenders

A region's government may sponsor a stargate expedition
([L88](kanban/03-done/space/p2-ft-l88-expedition-sponsors-and-deadlines.md), [D-168](decision-ledger.md#d-168);
[space plan](space-plan.md#settled-rules-l09)), funded from its `PublicAccount` by the player directing its
governor (`Manifest.Company.FundExpedition` with `regionId`; an AI-run region sponsors none). It has no ships,
so its equipment comes by tender under the rules above, `Publish` naming the expedition's ID as its project:

- **What it takes.** Its equipment (`expeditions.inputs`) while it prepares, at its origin venue alone
  (`WrongVenue` elsewhere), priced at `expeditions.priorityPremium` (0.5, the public port's). Delivered into its
  `Stock`, the last tote starts its origin gate's work, as a company's delivery does (`World::Equip`). Once open,
  its pair's crossing supplies, as many as a warehouse holds, delivered into the pair's own store.
- **Paid from what it holds.** While it prepares, a budget is held from, and returned to, the credits the
  expedition holds, not the treasury: the plan's "delivered equipment is paid from the reserve". A budget it
  cannot cover is refused `InsufficientFunds` until the player raises its cap
  (`Manifest.Company.RaiseExpeditionCap`), moving credits from the treasury. Its open pair's supplies are
  budgeted from the treasury.
- **Cancelled.** An expedition cancelled before launch takes no more: `manifest.tenders` cancels its open
  tenders in the step, their budgets to the treasury, and its awarded ones run on, delivering into the
  cancelled expedition, which holds the goods for the region, as a cancelled project does.

In the `stargates` world, Birka prices every piece of the equipment, fusion pellets included, and Bifrost not
the pellets: tendered at Birka, it came to 11.7 million credits, the quote's 4.2 million held short by 7.5
million that the government raised. Funding holds `expeditions.publicEquipment` (12 million credits) of its
equipment's tenders as well, so it seldom has to raise.

### Corruption and influence

Each region's government has one corruption trait, `World::Region`'s `corruption`, from 0 to 1
([D-157](decision-ledger.md#d-157)). The scenario authors it per region, and a region it gives none
takes `procurement.corruption` (0.1); in the shipped scenarios most are low and a few corrupt
(Glaukos West 0.7, Phestos Deeps 0.6, Briseis Saltworks 0.8). No command sets it, and it stays with
the region whoever governs it. It is saved.

A bid may carry influence, whole credits at least 0. The award scores a bid at its total less the
corruption times its influence, never less than its total less `procurement.maxInfluenceShare`
(0.25) of it. The terms are `Procurement::kScoreVersion`'s, 1: the corruption in basis points to the
nearest, the sway and the bound each rounded down, so a replay scores alike. A change to the terms
takes the next version. With no corruption, influence changes nothing, and the award is the clean
tender's. A worked example at 0.5: a 7,000-credit bid paying 2,002 scores 5,999 and beats a clean
6,000; paying 2,000 it scores 6,000 and the earlier bid wins the tie.

Influence sways preference only. It is checked after everything else a bid is refused for, so it
never makes a late or invalid bid eligible, nor lifts a bid above the budget, and a winner still
funds its bond from what is left. A region a player directs is protected: influence on its tender is
refused `NotAuthorised`, and influence paid before a player came to direct it counts for nothing at
the award.

The company pays it from its own account as the bid is accepted, in the same step, never from public
money; it goes to no account. A replacement's influence adds to what the bid holds. It is not
refunded when the bid is withdrawn or loses or the tender lapses. It is the company's to see alone:
on its own bid in its `CompanyView`, and in the [activity log](persistence.md#the-activity-log) as
an `influence` line, apart from its trading and contract lines; no other player's view or market
report shows it. The request ledger answers a retried `Bid`, so a retry never charges twice, and a
bid with its influence is saved with the world. A ship's standing policy pays influence only from an
allowance its owner sets, none by default ([policies](policies.md#contracts)).

#### What players see of corruption

Every player's snapshot carries each region's corruption as a band, not the trait: Clean, Low,
Moderate, High or Rampant (`World::CorruptionBand`), by `procurement.corruptionBands` in
`data/tuning/balance.yaml`: below `cleanBelow` (0.05) Clean, below `lowBelow` (0.25) Low, below
`moderateBelow` (0.5) Moderate, below `highBelow` (0.75) High, from there Rampant, so a trait on a
threshold is in the band above it. The content validator holds the four ascending and within 0 to 1.
The console's `observe` prints the band with the region's other fields, and the client's regions
screen shows its name in each language, beside health and happiness. It is a top-level view only:
no ledger of corrupt acts is kept for players, nothing says who paid whom, and a company still sees
its own bids' influence alone ([D-157](decision-ledger.md#d-157)). The server's own reading is of the
exact trait, as a standing policy's is.

**Bounds.** `procurement` in `data/tuning/balance.yaml` holds the windows an issuer may set and the
AI's own, and three bounds: a region's live tenders (`maxOpenTenders`, `LimitReached` beyond it),
a tender's bids (`maxBids`) and the closed tenders a region keeps for the record (`keptClosed`, the
oldest closed dropped). Within those, a tender no company was awarded, closed unawarded or cancelled,
is dropped at the first turn's end more than `untakenDays` (1) after it closed, so the AI's daily
reliefs do not crowd the awards out of the record.

### Lobbying a government

A company may lobby a government the AI runs to drive its region's people harder
([L14](kanban/03-done/corporate-power/p3-ft-l14-government-and-media-influence.md),
[D-173](decision-ledger.md#d-173)). An AI governor never sets a [quota](economy.md#overwork) of its own;
a lobby is the one way above the normal rate for a region no player directs. It is public financing,
not a bribe: the company pays the region's treasury, every player sees the region's quota rise, and
the region's corruption plays no part. `Manifest.Company.Lobby` (`Company::Lobby`) names the region,
the paying company and the quota, in basis points of the normal rate. From `company.lobby` in
`data/tuning/balance.yaml`, the price is `perPersonDay` (0.1) for each of the region's people for each
of `termDays` (3), times the share of the most push (`overwork.maxBps`) above the normal rate the quota
is, rounded up: three days of a 100,000-person region at the most cost 30,000 credits, at half of it
15,000. The command checks everything before it writes anything, in this order:

| Refusal | When |
| --- | --- |
| `UnknownTarget` | The region or company does not exist. |
| `NotAuthorised` | The sender is not the company's principal, or the AI does not run the region: no one governs it, or a player does, whose region is protected. |
| `LimitReached` | A lobby already stands on the region, the payer's own or a rival's. |
| `InvalidQuantity` | The quota is not above the normal rate (10,000). |
| `RateTooHigh` | The quota is above `overwork.maxBps`. |
| `InsufficientFunds` | The company's account holds less than the price. |
| `CapacityExceeded` | The treasury has no room for the price. |

Accepted, the price goes into the region's `PublicAccount`, the region works at the quota from that
step, with what [overwork](economy.md#overwork) costs its people, and a `World::Lobbied` on the region
records the company, the quota and the step its term ends. The company gains no right over the region,
and the AI keeps steering its wage tax and basic income, now with the price in its treasury.
`manifest.lobbies` ends a lobby as a day's last step ends:

- **Its term:** at the first day's end at or after its end step, the quota back at the normal rate.
- **Resistance:** at any day's end where the region's happiness is below `resistHappiness` (40), early,
  the quota back at the normal rate. A hard push holds only where people were content.
- **A player's government:** at the first day's end after a player comes to direct the region, by
  buying it, the quota left as it stands, theirs to set.

Nothing renews a lobby; a company lobbies again once the last has ended. The payer's activity log has a
`lobby` line with the price, and `lobby-ended` or `lobby-resisted` as it ends. The lobby is saved with
the region, and a load refuses one on no region, of a company the world does not hold, or for no quota
above the normal rate. The console's `lobby` command sends one; the graphical client has no screen
for it yet.

### The AI issuer

The AI issuer runs inside `manifest.tenders`. It runs as the world starts, on each
[economic turn](glossary.md#economic-turn)'s last step, and in any step a tender's bidding closed
or a tender closed or its contract ended (by the system or by a command earlier in that step).

For each region in the scenario's order, it acts if the AI runs the region's governor, or a
player's development policy has `tender` on. An AI-run region with no project under way first queues
the [power plant](economy.md#power) it needs, then the [facility](economy.md#industry) its industry does, then the AI lab or [server farm](economy.md#compute) it does, then its [public port](stations.md#public-ports) where its port site is open, the world has run `ports.publicAfterDays`
and its treasury holds what the port's goods would be tendered for at its first venue (L85); otherwise
the lowest [rank](glossary.md#rank) of a skill it does not know that it could work today, the project's
inputs all made at some venue; of equals, the first by project ID. It tenders each input of the head project that is
still needed and has no live tender, at the first venue serving the region. The totes are what is
still needed. The budget is `Trade::Budget` of the tender price (`Trade::Pricer`) with the project's
`priorityPremium` ([prices for tenders](pricing.md#prices-for-tenders)). A project with
`lotCredits` is tendered in lots of about that budget, as many at once as it needs, so several small
ships can fill it. The windows are the tuning's `aiBidDays` and `aiDeliveryDays`. A tender the treasury cannot fund from what it holds past
its [debts](economy.md#credit), or that would pass a bound, is not issued, and it is tried again next time. So what closes unawarded or in default is
tendered again at once.

On a turn's last step it also issues the relief tenders `Trade::Pricer`'s `reliefs` calls for, for AI-run
regions with no relief tender open for that need ([the regional economy](economy.md)), on [credit](economy.md#credit) where
the treasury falls short.

### Unattended development

`Manifest.Procurement.SetDevelopment` sets a player's region's `World::Development`: `tender` and a
`limit` in whole credits. With `tender` on, the AI issuer tenders the head project's inputs as for
an AI-run region, priced the same, while the budgets of the region's live tenders (open and
awarded, the new one included) stay within `limit`. A tender that would pass the limit waits with
reason `SpendingLimit`; one the treasury cannot fund waits with `InsufficientFunds`. The reason is
kept on the region until an input is tendered, and a new `SetDevelopment` clears it. The policy
spends the treasury alone, never company funds, and never founds or queues. Relief tenders stay the
AI's. With it off, the default, the player publishes by command.

Together with a ship's standing policy with `contracts` on
([policies](policies.md#contracts)), this develops a region with no client connected: the issuer
tenders, the job bids, buys, carries and delivers, and the project works.

### Where it runs in the step

Both systems run in the simulation phase, after the step's commands
([the step, in order](architecture.md#the-step-in-order)):

1. `manifest.tenders`, after `manifest.expiry`: defaults at their delivery close first (so a bond
   returned can fund an award in the same step), then awards at their bid close, then the AI
   issuer.
2. `manifest.projects`, after it and before `manifest.economy`: starts, works, pauses and
   completes projects in entity order.

A bid or delivery executed at or after its close step is refused `Closed`, however early it was
sent. Each system tells the world its next step to run
([quiet step](glossary.md#quiet-step)): the tenders' next close or turn end, the projects' next
start, pause, resume or last step of work. So [fast-forward](glossary.md#fast-forward) passes over
the rest and leaves the bytes stepping would.

### The region view

The query's `Snapshot` (`Query::Observe`) carries `regions`, one `Query::RegionView` per region
by ID, and `tenders`, the player's own and every one at the venue they watch
([what each actor sees](world.md#how-it-works)). Every player sees a region's planet,
its governor's ID and name, whether a player directs it, its population, health and happiness, and
its wage-tax rate, what companies lend it, and whether it can be restored by a
[remediation](economy.md#kinds-of-world) (`restorable`: a ruined world's, its market open);
a region with no governor is open to founding, and one the AI runs shows its price to that player. The principal directing its governor, and the
Administrator, also see its treasury, what it knows and how well each rank is kept up (`knowledge`), its `facilities`
([D-205](decision-ledger.md#d-205)), its queue (each project's phase, work and stock, in queue
order, done and cancelled ones included) and its development policy with its reason. A company sees
its own bids in its `CompanyView` and no one else's. Household and employer accounts, and another
governor's knowledge, facilities, queue and policy, are not shown.

### Saves

Regions with their corruption, organisations, knowledge, facilities, development policies, projects
and their stock, tenders, bids with their influence, and the tender and bond accounts are all saved. A load refuses a world whose
procurement state breaks its own rules, for example a tender account that is not its reservation
or a project holding what it does not take ([what a load refuses](world.md#what-a-load-refuses)).

## Using it

The console and the TUI send each command: `found`, `buy`, `project queue` and `cancel`, `development`, `tax`,
and `tender publish`, `cancel`, `bid`, `withdraw`, `deliver` and `abandon` ([the console](console.md#the-commands)),
`tenders <venue>` lists a venue's tenders, and `observe` prints the player's own tenders and the regions from the snapshot. A client or a test sends them
through `Command::Requests`. The graphical client queues and cancels a region's projects, and sets
its development policy, in [its skill tree](client.md#the-skill-trees).

A project and its recipe, from `data/tuning/balance.yaml`:

```yaml
projects:
  - projectId: ProjectBronzeMetallurgy
    requires: [{skillId: SkillSmelting}]
    inputs: [{itemId: ItemCopper, totes: 9}, {itemId: ItemTin, totes: 1}]
    workDays: 7
    priorityPremium: 0.5
    facility: Workshop
    unlocksRecipe: RecipeBronze
  - projectId: ProjectSmeltersGuild
    inputs: [{itemId: ItemCopper, totes: 3}]
    workDays: 3
    priorityPremium: 0.5
    facility: Workshop
    teachesSkill: SkillSmelting
```

An AI-run region seeded with that project, from `data/scenarios/governance.yaml` (shortened).
Content refuses a seeded project whose region lacks its skills or its facility, operational:

```yaml
  - regionId: RegionGlaukosEast
    planetId: PlanetGlaukos
    civilisationId: CivilisationGlaukos
    governorId: OrganisationGlaukosEastCouncil
    population: 25000
    publicFunds: 1000000
    skills: [{skillId: SkillSmelting}]
    facilities: [{facilityId: FacilityGlaukosEastWorkshop, kind: Workshop, operational: true}]
    projects: [{projectId: ProjectBronzeMetallurgy}]
```

Founding a homeworld and leaving it to develop with no client, from `source/test/FixtureTests.cpp`
(the development fixture, shortened). Ada founds Glaukos North, queues the guild then Bronze, lets the
issuer spend up to 150,000 credits, and turns her ship's contracts on:

```cpp
hosted.Run(kAda, Company::kFound, Company::kVersion,
    Company::Found{std::string{kNorth}, companyId, "Northern Republic"});
for (const std::string_view project : {kGuild, kBronze})
	hosted.Run(kAda, Procurement::kQueue, Procurement::kVersion,
	    Procurement::Queue{std::string{kNorth}, std::string{project}});
hosted.Run(kAda, Procurement::kSetDevelopment, Procurement::kVersion,
    Procurement::SetDevelopment{std::string{kNorth}, true, 150'000});
hosted.Run(kAda, Manifest::Policy::kSet, Manifest::Policy::kVersion,
    Manifest::Policy::Set{"Ship1", true, 0, 0, 0, true});
```

Sealed bids and their revisions, from `source/game/procurement/tests/ProcurementTests.cpp`:

```cpp
CHECK(bid(kBea, "CompanyB", 8'000, 0) == Result::Succeeded);     // a new bid: revision 0
CHECK(bid(kBea, "CompanyB", 7'000, 0) == Result::StaleRevision);
CHECK(bid(kBea, "CompanyB", 7'000, 1) == Result::Succeeded);     // replaced at its revision
CHECK(bid(kBea, "CompanyB", 10'001, 2) == Result::InvalidPrice); // above the budget
CHECK(bid(kAda, "CompanyA", 9'000, 0) == Result::Succeeded);     // the governor's own company
```

## Limits and open work

- The graphical client lists a market's open tenders, sets a governed region's basic income and buys
  a region; it has no screen to bid, found or govern with otherwise.
- `Found` checks no station, delivery or life-support condition of the region.
- A queue is reordered only by cancelling and queueing again.
- A player's governor cannot publish relief tenders, and a development policy issues none.
- Nothing in the game takes a workshop out of action; only the suite does.
- A region's corruption is not shown to players, nor does the graphical client bid. Lobbying is built
  (above); media, patronage, investigations and scandals are open in the
  [planetary plan](planetary-development-plan.md#l14-influence-over-governments-and-media).
- Selling a region on, a portfolio's upkeep and a region throwing its governor out: not yet planned
  ([planetary plan](planetary-development-plan.md#l03)).
- Private-port bookings are built ([stations](stations.md#private-port-bookings), [L04](kanban/03-done/corporate-power/p1-ft-l04-private-port-bookings.md)),
  and so is corporate port construction on a region's site, which another player's region refuses
  ([stations](stations.md#port-construction), [L05](kanban/03-done/corporate-power/p1-ft-l05-corporate-port-construction.md)); the leverage
  pilot, a region's [public port](stations.md#public-ports) supplied by tender and run under a tendered operating
  contract ([L85](kanban/03-done/corporate-power/p2-ft-l85-port-leverage-pilot.md)); so are a frontier region's
  [concession](glossary.md#concession) and extraction ([economy](economy.md#frontier-concessions-and-extraction),
  [L06](kanban/03-done/corporate-power/p1-ft-l06-resource-concessions-and-colonies.md)); and so is a company's
  colony with its puppet government ([economy](economy.md#a-companys-colony),
  [L87](kanban/03-done/corporate-power/p2-ft-l87-company-colonies-and-puppet-governments.md)) (all in
  the [planetary plan](planetary-development-plan.md)).
- What becomes of an abandoned region is unresolved server policy ([kanban](kanban/README.md)).
- A region's creditors have no say in what its governor does ([credit](economy.md#credit)).

## Decisions

The decisions for this feature are under
[Regions, governors and public projects](decision-ledger.md#regions-governors-and-public-projects).
The key ones:

- [D-042](decision-ledger.md#d-042): the supplier-funded performance security.
- [D-101](decision-ledger.md#d-101): the tender lifecycle, windows, rounding and the AI issuer.
- [D-102](decision-ledger.md#d-102): tenders priced by need.
- [D-089](decision-ledger.md#d-089): no region at provisioning; founding later.
- [D-110](decision-ledger.md#d-110): founding, the queue, the development policy and the region
  view.
- [D-147](decision-ledger.md#d-147): buying an AI-run region, its price, NPC buyers and the cap on
  a player's tender budget.
- [D-157](decision-ledger.md#d-157): corruption and influence on tenders.
- [D-161](decision-ledger.md#d-161): a company's colony and its puppet government, and a planet's cooldown
  on buying.
- [D-173](decision-ledger.md#d-173): lobbying a government the AI runs for a quota.

How it was built is recorded in the stage 4 plan's
[tender contract](history/stage-4-trading-plan.md#tender-contract-w11-2026-11-21) and
[regional governance](history/stage-4-trading-plan.md#regional-governance-w13-2026-11-23)
sections, and the original proposals in
[the procurement plan](history/procurement-and-station-contracts-plan.md).

## Source

| Path | Holds |
| --- | --- |
| `source/game/procurement/include/manifest/procurement/Procurement.h`, `src/Procurement.cpp` | The queue, policy and tender commands, `manifest.tenders` (awards, defaults, the AI issuer) and `manifest.projects`. |
| `source/game/company/include/manifest/company/Company.h`, `src/Company.cpp` | `Found`, `Buy`. |
| `source/game/company/src/Lobbies.cpp` | `Lobby` and `manifest.lobbies`. |
| `source/game/world/include/manifest/world/World.h`, `src/World.cpp` | `RegionPrice`, `GovernedBy`. |
| `source/game/policy/include/manifest/policy/Policy.h`, `src/Policy.cpp` | `manifest.purchases`, the NPC companies' purchases. |
| `source/game/world/include/manifest/world/State.h` | `Region`, `Organisation`, `Knowledge`, `Facilities`, `Project`, `Tender`, `Bid`, `Development`, `Owed`. |
| `source/game/query/include/manifest/query/Query.h` | `RegionView`, `ProjectView`, `TenderView`, `BidView`. |
| `source/game/content/include/manifest/content/Definitions.h` | `ProjectDefinition`, `RecipeDefinition`, `ProcurementTuning`, `CompanyTuning`, `RegionDefinition`. |
| `data/tuning/balance.yaml` (`company`, `procurement`, `projects`, `recipes`), `data/scenarios/governance.yaml` | The founding price, a region's price, tender bounds, projects and the governance world. |

| Suite | What it proves |
| --- | --- |
| `procurement` | Projects, queue, tenders, bids, awards, bonds, delivery, default, the AI issuer and the development policy, with saves; a treasury emptied into a tender refused. Influence: no sway at no corruption, its sway and bound, equal totals, never past eligibility, the budget, the bid close or a protected region, charged once (a retry included) and never refunded, and a save on either side of a swayed award. |
| `company` | Founding: each refusal, a race of two founders, a save. Buying: the price, each refusal, a governor's dearer second, a race of two buyers. Lobbying: each refusal, the price into the treasury, the quota through its term, resistance, a player's purchase, a save and a broken one. |
| `policy` | An NPC company buying the cheapest region at three times its price, and one alone. A job's influence only from its allowance, and only on a government that can be swayed. |
| `query` | The region view for its founder, a rival and the host. |
| `fixture_governance` | Glaukos East's Bronze project tendered, supplied by a ship, worked and unlocked, and its recipe then worked; saved and replayed. |
| `fixture_development` | A founded homeworld developed with no client beside AI neighbours; a late joiner founds; the rest are refused. |
