# Planetary development, corporate power and the frontier

This plan holds the open work by which a trading company turns wealth into power over places:
bribing a government, buying an AI-run region, running a private port on its own terms, building a
port, exploiting a frontier world's resources, settling new worlds and, at the far end, influence
over governments and media. It is for a developer or designer picking up one of these tasks. Each
task has a **Selected** part (what the user has chosen, which the implementation must keep) and an
**Open** part (what must still be designed before or while it is built).

Manifest has no win condition ([scope](scope.md)). These mechanics are how a company builds the
stranglehold on trade, economies and governments that the game is about, and why a dominant
company still has decisions to make.

## What is built already

The tasks below build on the hosted world's regions, governors, tenders and venues. The contracts
live in their feature documents; this table says only what each task can rely on.

| Foundation | What exists | Where it is documented |
| --- | --- | --- |
| [Regions](glossary.md#region) on a [planet](glossary.md#planet) | Several regions share one planet, each the one owner of its population, with its own public and household accounts, health and happiness (`World::Region`). Its [governor](glossary.md#governor) is an [organisation](glossary.md#organisation), empty for a region no one governs. | [Regions, governors and public projects](governance.md) |
| Organisations | A [polity](glossary.md#polity) or a corporation, directed by a player or, with no player, by the AI. | [Regions, governors and public projects](governance.md) |
| [Founding](glossary.md#founding) | A player's company pays `company.foundingPrice` into an ungoverned region's public account, and a new polity the player directs governs it. One homeworld a player; no command takes a governor away. | [Regions, governors and public projects](governance.md), [D-110](decision-ledger.md#d-110) |
| [Tenders](glossary.md#tender) | A region's [project](glossary.md#project) buys its inputs by sealed [bids](glossary.md#bid). The lowest total wins, the earlier of two equal totals first, and the winner locks a [performance security](glossary.md#performance-security). Deliveries are paid as they arrive. | [Regions, governors and public projects](governance.md), [D-101](decision-ledger.md#d-101) |
| [Venues](glossary.md#venue) | A station or port has an operator (an organisation), a `public` flag, the regions it delivers to, and fees its operator sets (`Manifest.Company.SetFees`). | [Stations: berths, life support and charges](stations.md) |
| Docking | Every arrival asks Jettison's docks for a berth (`Dock::RequestBerth`, in `source/game/travel/src/Travel.cpp`); only a new player's starter ship is parked directly (`Docks::Park`, from `source/game/company/src/Company.cpp`). | [Travel and fuel](travel.md), [Jettison docks](../../jettison/docs/docks.md) |
| Concessions and extraction | A frontier region's port grants its company a concession for `concessions.termHours` (72) of the world's running clock; extraction projects take its reserves (L06). | [Economy: frontier concessions and extraction](economy.md#frontier-concessions-and-extraction) |

One gap matters to every task here. The `public` flag is only checked when the scenario names its
[starter venue](glossary.md#starter-venue): a private venue admits every ship today.

## Rules every task keeps

These are selected and cut across the tasks. Each is decided once, in the ledger.

- **Public and company money stay apart.** A player may direct a region and a company, but a
  public account is never a company wallet. Money moves between them only by an explicit
  transaction with its own rules.
- **Public contracts are competitive.** A governor's own company bids in the same tender as every
  other company; a puppet government's control link does not skip it
  ([D-040](decision-ledger.md#d-040)).
- **A player's region is protected.** No one buys or seizes a player-governed region through the
  AI-acquisition mechanic, and no one builds a port in it uninvited
  ([D-015](decision-ledger.md#d-015), [D-016](decision-ledger.md#d-016)). Protection covers
  control, not economic pressure: a rival may still refuse that player's ships new bookings.
- **Accepted bookings are honoured.** An owner's new fees, priorities or exclusions apply to
  future requests only ([D-041](decision-ledger.md#d-041)).
- **Basic access survives.** Basic docking, trading and regional delivery at a public station stay
  open to everyone, at normal charges and within finite capacity
  ([D-048](decision-ledger.md#d-048)).
- **Goods are physical.** Income comes from goods extracted, moved and sold, never from a credit
  bonus with no goods or buyer behind it ([D-020](decision-ledger.md#d-020)).
- **NPCs play by the same rules.** AI companies and governors use the same commands, checks and
  information as players, and a disconnected player's standing policies cannot spend on anything
  they did not explicitly allow.
- **No caps by fiat.** No empire cap or automatic redistribution is chosen. Measure concentration
  and entrants' chances in long runs before choosing upkeep or other balance rules.

The tasks depend on each other in this order. The arrows read "is needed before".

```mermaid
flowchart LR
  W12["Tenders (built)"] --> L02["L02 Corruption"]
  W13["Regions and founding (built)"] --> L03["L03 Buying AI regions"]
  W05["Docking (built)"] --> L04["L04 Port bookings"]
  J["Jettison J35: dock control"] --> L04
  L04 --> L05["L05 Port construction"]
  W12 --> L05
  L05 --> L06["L06 Exploitation and colonies"]
  W13 --> L06
  L06 --> L12["L12 Generated frontier"]
  L06 --> L87["L87 Colonies"]
  L12 --> L13["L13 Settlement"]
  L03 --> L14["L14 Influence"]
  L06 --> L14
```

## L02: corruption and abstract bribery

<a id="l02"></a>Built: [L02](kanban/03-done/corporate-power/p1-ft-l02-corruption-and-bribery.md), 2026-12-12, as
[corruption and influence](governance.md#corruption-and-influence) ([D-157](decision-ledger.md#d-157)). A
government that can be bribed connects commercial wealth to public decisions and makes governments differ.

### Selected

- Each government carries one authoritative corruption trait. It is not a player slider; its
  initial value and any change come from authored or server-side rules
  ([D-040](decision-ledger.md#d-040)).
- A company may pay an abstract influence expense on a tender. With a non-zero trait, it can lift
  a more expensive qualified bid above a cheaper one. With a zero trait it changes nothing, and
  the award is the clean tender's.
- The award is a deterministic score over qualified bids: no officials, no random political
  outcome. Normal bid quality still counts.
- Bribery changes preference only. It cannot make a late or invalid bid eligible, create delivery
  capacity, lift the tender's budget or touch another player's protected region.
- The company pays from its own account, never from the public budget, and the expense goes to a
  recorded destination or sink.
- A standing bid policy needs an explicit influence allowance: disconnecting is not permission to
  bribe.

### Settled (the lead's, 2026-12-12)

- The trait is authored per region, `procurement.corruption` where none is, most low and a few corrupt.
- A bid's influence takes the trait times itself off its scored total, at most `procurement.maxInfluenceShare`
  of it; the lowest score wins, ties as before. The terms are versioned (`Procurement::kScoreVersion`).
- It is charged as the bid is accepted, into no account, never refunded, and shown to its payer alone.
- It is saved with the bid; the request ledger answers a retry.
- A standing policy pays only from an explicit allowance, none by default.

### Open

Patronage, investigations and scandals are later possibilities under
[L14](#l14-influence-over-governments-and-media), not part of this slice.

## L03: buying AI regional control

<a id="l03"></a>Built: [L03](kanban/03-done/corporate-power/p1-ft-l03-ai-regional-control-acquisition.md), 2026-12-09,
as [buying a region](governance.md#buying-a-region) ([D-147](decision-ledger.md#d-147)). Founding gives a player one
homeworld; buying AI-governed regions is how a company grows a portfolio of governments. Player-governed regions are
never for sale ([D-015](decision-ledger.md#d-015)).

### Open

- Selling a region on, and voluntary transfers between players, a separate mechanic not selected.
- A portfolio's upkeep and administration costs, as balance candidates, and per-region portfolio policies.
- A region throwing its governor out.
- NPC companies holding more than one region each.

## L04: private-port bookings and owner policy

<a id="l04"></a>Built: [L04](kanban/03-done/corporate-power/p1-ft-l04-private-port-bookings.md), 2026-12-12, as
[private-port bookings](stations.md#private-port-bookings) ([D-158](decision-ledger.md#d-158)), on Jettison's
[J35](../../jettison/docs/kanban/03-done/simulation/p2-ft-j35-dock-control-a-game-decides.md). A station's owner
may set fees and shipping priority and refuse rivals: the first lever of corporate power over shipping.

### Selected

- Owners set fees and priorities and may deny rivals access. Favouring the owner's own ships is
  allowed: equal priority is not a rule.
- Accepted bookings keep their agreed access, price and priority when the owner changes policy
  ([D-041](decision-ledger.md#d-041)). A quote or a pending request is not yet a booking.
- At a station that offers life support, connected life support is part of the berth fee.
  Oxygen refills and replacement cartridges stay separate purchases ([stations](stations.md)).
- Basic public access stays ([D-048](decision-ledger.md#d-048)): a public station cannot turn a
  player away from basic docking, trading or regional delivery.
- One port may serve several regions on its planet. Each delivery names its destination region
  and travels physically; regions' inventories, households and budgets are never pooled, and
  serving a neighbour gives no rights there. Shared service reveals no other station's live
  market data.
- A ban does not seize anything. A docked ship can always leave through the normal release, and
  its cargo, orders and escrow keep their owners.

### Settled (the lead's, 2026-12-12)

- A booking moves Quote, Pending, Accepted, Visit, Closed, reserving admission, a price and a priority
  class, not a berth or a time; the accepted booking saves its company, ship, venue, services, fee
  cap, class and windows (arrival, queue wait, service), the cap held and only completed service taken.
- A stale quote is refused with the new terms; a technical refusal, a missed arrival, a queue timeout
  and a station that cannot serve (refunded, the breach reported) are distinct outcomes.
- Ties go by accepted order, then ship ID; automation routes round a denying port or reports its
  blocked job's reason, never waiting for ever.
- Owners set fees, priority and denial on a private station they operate; changed terms apply to later
  requests only. The windows are balance numbers (`bookings` in `balance.yaml`).
- Every ordinary arrival, player or NPC, passes the game's admission; `Docks::Park` stays the trusted
  path for the initial world.

### Open

- Storage collection terms that a later ban cannot remove: consignment storage
  ([D-171](decision-ledger.md#d-171)) is open to every company at any market, so none is needed yet.
- Station services beyond docking (storage, refuelling, repairs) as booked services: candidates.

## L05: port construction and corporate leverage

<a id="l05"></a>Queue: [L05](kanban/03-done/corporate-power/p1-ft-l05-corporate-port-construction.md). A wealthy company can build an orbital
spaceport and use it, and the supplies it controls, as leverage.

### Selected

- There is one initial construction opportunity per eligible region: the company's own, an
  AI-governed one or an ungoverned one ([D-016](decision-ledger.md#d-016)). A neighbour's port
  does not use it up. No government permit is needed; another player's region is protected.
- Buying the region first is not required: acquisition and port building are separate routes to
  growth.
- The first site race:
  - The first company to start a funded project secures the site.
  - Starting costs a meaningful non-refundable mobilisation charge and reserves construction
    funds. A request without them holds nothing.
  - The reservation has a fixed completion deadline that token deliveries cannot extend.
  - Abandonment or expiry reopens the site. Unspent funds and unused goods stay the company's.
  - The reservation gives construction priority only, not resources or government.
- The project is physical: funds and supplied goods, saved work, and a port created once however
  often completion is replayed.
- Leverage starts with infrastructure, essential supplies and access contracts; government
  financing and media come later ([L14](#l14-influence-over-governments-and-media)).
- Public money that builds a public asset does not make a company its owner. Operating or supply
  rights come from a separate agreement, won by tender.

### Settled (the lead's, 2026-12-12)

Built by L05 ([D-159](decision-ledger.md#d-159), [stations: port construction](stations.md#port-construction)):

- Mobilisation is 5% of the port's cost (`ports` in `balance.yaml`), paid to no one and never to the
  region's treasury; the rest of its cost is held from the company's account from the start.
- The recipe is authored goods from the industrial chains, delivered physically at a venue serving the
  site's region as projects' goods are.
- The deadline is 30 days from the start on the world's step clock; no delivery extends it.
- Abandonment or expiry reopens the site: the work done is lost, the held funds less what the work spent
  return, and unused goods go to the company's stock where they were delivered.
- A governor change during construction leaves it be.
- Built, the port is a private station operated by the company's Corporation on open terms.

### Settled for the leverage pilot (the lead's, 2026-12-12)

Built by [L85](kanban/03-done/corporate-power/p2-ft-l85-port-leverage-pilot.md) ([D-164](decision-ledger.md#d-164), [stations: public ports](stations.md#public-ports)):

- **Parties and owner:** a region's government builds a public port on its port site with its treasury; the
  port is the region's and public ([D-048](decision-ledger.md#d-048)), never a company's.
- **Supply:** the project's goods, a company's port's, are supplied by tender as a rank's are.
- **The operating contract:** once built, its operation is tendered: companies bid the share of the port's
  takings, in basis points, they will pay the region; the highest share wins, ties as tenders break them, with
  a performance security as [D-042](decision-ledger.md#d-042)'s, for a term of 30 days (`ports.operation`),
  then tendered again. The operator collects the takings and pays the region its share each day; it sets fees
  and a priority premium, never a denial.
- **Failure:** an operator that cannot pay its share is in default: the contract ends, its security is
  forfeit for the share of its term left, and the region runs the port, collecting its takings, until it is
  tendered again.
- **The AI's rule** (a best guess): an AI-run region starts one once the world has run
  `ports.publicAfterDays` (30), the companies' window, where its site is open and its treasury holds what
  the goods would be tendered for; a player governor queues one by command.

### Open

- Measures before choosing balance rules: alternative suppliers and routes, and a port's throughput once
  something draws ships to it. [L85](kanban/03-done/corporate-power/p2-ft-l85-port-leverage-pilot.md)'s first run, recorded on its card, found a public port on a
  site with no market drawing no ship in ten days, its region's spend not recovered.
- Station looks and corporate branding are presentation, under the graphical client
  ([L63](kanban/01-to-do/graphical-client/p9-ft-l63-stations-branding.md), [kanban](kanban/README.md#the-graphical-client)).

## L06: resource exploitation, concessions and colonies

<a id="l06"></a>Built: [L06](kanban/03-done/corporate-power/p1-ft-l06-resource-concessions-and-colonies.md), 2026-12-12, its first
slice: a static, authored planet with one port and one extraction project, as
[frontier concessions and extraction](economy.md#frontier-concessions-and-extraction)
([D-160](decision-ledger.md#d-160)); the colony, its puppet government and labour,
[L87](kanban/03-done/corporate-power/p2-ft-l87-company-colonies-and-puppet-governments.md), 2026-12-12
([D-161](decision-ledger.md#d-161)). A port is an
investment in access to a planet's resources. The frontier's riches start a gold rush: a race for rights and for the costly
infrastructure that makes them pay.

### The core and the frontier

The map has an established core of higher-technology worlds whose resources were exploited long
ago, and a less developed outer frontier with rich remaining deposits
([D-018](decision-ledger.md#d-018)). The core needs frontier imports. Distance from a declared
centre guides the distributions; this is not a star's habitable zone. Production capacity and
remaining deposits are separate values, and past exploitation is authored as depleted reserves,
not simulated. Today's scenarios are authored by hand; the hosted world has no generator.

### Selected: the exploitation concession

A [concession](glossary.md#concession) is a time-limited exclusive right to exploit one region's
eligible resources ([D-030](decision-ledger.md#d-030)). This is the canonical statement of its
rules.

- **Scope.** It names one frontier region and covers its eligible resources. Neighbouring regions
  keep their own eligibility and their own timers.
- **Start.** It starts when the first eligible spaceport there becomes operational and its
  concession activates. A construction reservation alone starts nothing.
- **Term.** `concessions.termHours`, 72 hours as a first balance-testing value, published before
  construction starts.
- **Clock.** Real server-running time, not simulation steps: shutdown pauses it; idle facilities
  and disconnected owners do not.
- **No renewal.** Ownership transfers, rebuilding and government changes cannot restart or extend
  it. Expiry is final for that grant.
- **Expiry.** Rivals may then exploit and build their own ports, even under the incumbent's
  puppet government. The incumbent keeps its infrastructure and may refuse new bookings at its
  own port. Deposits are not replenished for rivals.
- **Separate records.** Resource rights, station ownership, government control and title to the
  planet are distinct; the concession grants none but the first. Home regions keep their own
  protection, and a frontier region's classification is stored, so a rename or new governor
  cannot relabel it a home.

```mermaid
stateDiagram-v2
  [*] --> Reserved: funded construction starts
  Reserved --> Open: abandoned or deadline passed
  Open --> Reserved: another company starts
  Reserved --> Exclusive: port operational, concession active
  Exclusive --> Reopened: term of running time spent
  Reopened --> [*]
```

The diagram shows one region's site and right. `Exclusive` is the only state in which rivals are
kept out of the region's resources.

### Selected: exploitation and colonies

- Extraction runs through the physical economy: sites, extraction projects, local stock,
  surface-to-orbit haul, the port's warehouse, ships and buyers. The haul may be abstracted, but
  what leaves the surface, what is in transit and what the port receives are explicit.
- Returns come from goods sold, not a guaranteed yield.
- A colony needs supplied equipment, a source of people and suitable life support. Its puppet
  government has an explicit company-control link and its own public budget and policies; its
  public money is not company money.

### Settled (the lead's, 2026-12-12)

Built by L06's first slice ([D-160](decision-ledger.md#d-160),
[economy: frontier concessions and extraction](economy.md#frontier-concessions-and-extraction)):

- The running clock is the proposal's: one saved, cumulative clock per world, advanced only by the
  host's observations of its monotonic clock while the world runs, each a journalled request written in
  the batch of the steps it covers. It never goes back; starting, recovering, stopping and downtime are
  not running; a replay reads no clock; a crash loses at most the flush interval of running time, with
  the steps it loses. A grant saves its ID, planet, region, company, scope, original term, the clock at
  the grant, the term left and a revision.
- The term, `concessions.termHours` (72), is in the world from its start with the frontier region's
  reserves, so it is published before anyone builds.
- Extraction is a project started by delivering authored equipment, with a daily credit upkeep, that
  turns the region's authored reserves into surface stock, a haul in transit and goods received in its
  company's warehouse, at a rate in `balance.yaml`. Returns come only from goods sold.
- The right stays with the company granted it: a port changing hands does not move it. Deposits belong
  to one region, and none crosses a boundary.
- After expiry rivals extract too, hauling to a public venue or a port of their own; the incumbent keeps
  its port and may refuse them its bookings. Nothing renews, extends or replenishes.
- Measured: at the server's pace, 72 running hours of extraction return some 85% of the port and the
  project at base prices
  ([L06's record](kanban/03-done/corporate-power/p1-ft-l06-resource-concessions-and-colonies.md)).

### Settled (the user's, 2026-12-12): the colony and labour

Built by [L87](kanban/03-done/corporate-power/p2-ft-l87-company-colonies-and-puppet-governments.md)
([D-161](decision-ledger.md#d-161), [economy: a company's colony](economy.md#a-companys-colony)):

- A colony is new people, not an existing population governed: a fixed number of founders arrive as it is
  founded from its delivered equipment and life support, and it grows slowly while its needs are met, and
  not otherwise. No other region loses people; population stays fixed elsewhere.
- Its puppet government has an explicit control link to its company and governs it with the region's own
  treasury and policies, never the company's money.
- A port confers no formal control over a planet, only the leverage holding its migration and its imports
  of food and fuel gives; on an inhabited AI world it gives nothing more.
- A company with a region on a planet takes others there as any bidder does (buying,
  [L03](#l03)), but only once a cooldown of a few days (`company.expansionCooldownDays`, 3) has passed since it
  last gained one there, so no one takes a new planet at once and rivals keep competing for it.
- Extraction needs labour: workers from its region's people, paid wages as an employer pays them, and robots,
  an authored good, standing in for them to cut the cost.

### Open

- Frontier regions in the world servers play (their ports' sites are
  [L86](kanban/03-done/corporate-power/p2-ft-l86-port-sites-in-the-hosted-world.md)'s, built). The generated
  frontier ([L12](kanban/03-done/space/p2-ft-l12-a-generated-frontier.md), in the
  [space plan](space-plan.md#a-generated-frontier-l12)) gives a colony an uninhabited region to found on; a
  venue there, and with it a port's concession, its extraction and its people's economy, is open.

## L13: settlement and terraforming

<a id="l13"></a>Queue: [L13](kanban/03-done/corporate-power/p3-ft-l13-settlement-and-terraforming.md). Once the frontier grows during play
([L12](kanban/03-done/space/p2-ft-l12-a-generated-frontier.md)), its uninhabited worlds can be settled.

### Selected

- Frontier systems are usually less developed than the core, with exceptions possible, and are
  reached only through a funded stargate ([D-017](decision-ledger.md#d-017),
  [space plan](space-plan.md)). A gate grants no planetary control or concession.
- An uninhabited world has no population, demand or market: it is not a Stone Age civilisation
  of zero people.
- Settlement is physical: equipment, materials, funds, transport and a recorded source of
  settlers. No colony makes cargo, labour or demand from nothing.

### Settled (2026-12-12, best guesses for the user's review)

Built by [L13](kanban/03-done/corporate-power/p3-ft-l13-settlement-and-terraforming.md)
([D-170](decision-ledger.md#d-170), [economy: a company's colony](economy.md#a-companys-colony)): a generated
world is settled before any terraforming, its sealed habitats its life support and its settlers carried as
passengers; with no market there, its people live and grow on what their company delivers. Its settlers are on sale in
the core worlds, whose regions lose them ([D-176](decision-ledger.md#d-176), L90's first part, 2026-12-13).

### Open

Moved to [L90](kanban/01-to-do/corporate-power/p3-ft-l90-terraforming-and-a-colonys-market.md):

- Terraforming: a world's environment as saved state and a project that changes it.
- How the existing habitat and terraform skills (`data/skill-tree/habitats.yaml`) become
  prerequisites: today they are sandbox [definitions](glossary.md#definition), not a mechanic.
- A colony's market: a venue in a generated system, and with it a colony's earnings and returns.
- Saved claim races, environment progress and waiting states.

## L14: influence over governments and media

<a id="l14"></a>Queue: [L14](kanban/03-done/corporate-power/p3-ft-l14-government-and-media-influence.md). The long-term aim is a corporation with power
over governments and media on the scale of Earth's largest ([D-010](decision-ledger.md#d-010)).

### Selected

- Influence must have effects beyond a score. Each channel is an explicit asset or agreement
  with a cost, term, target, measurable effect and rules for resistance or replacement.
- Media influence is neither a production multiplier nor automatic obedience.
- Monopolies and coercive economic power are wanted: withholding supply, exclusive contracts,
  pressure on governments. Combat, conquest and piracy are not required by this goal.
- Influence cannot bypass the protection of a player's region.

### Open

- The first bounded mechanic is built: a company [lobbies](governance.md#lobbying-a-government) a
  government the AI runs, paying its treasury, to drive its people at a quota for a term
  ([D-173](decision-ledger.md#d-173), best guesses for the user's review). Still open: NPC companies
  lobbying, a client screen for it, and the other channels, dominant supply contracts, owning or
  financing media, patronage, investigations and scandals. Regional debt is planned separately
  ([L30](kanban/01-to-do/economy/p5-ft-l30-regional-debt-and-banking.md), [economy plan](economy-and-development-plan.md)).

## Room for players who join later

A server must have room for every player who joins over its life, not only those connected at
once. Founding replaced the old home-region allocation: a player starts with a company and a
starter ship at a neutral public spaceport and later founds a homeworld in an ungoverned region
([D-089](decision-ledger.md#d-089), [D-110](decision-ledger.md#d-110)). The server keeps a share of
regions open to founding by generating more ([D-076](decision-ledger.md#d-076),
[kanban](kanban/README.md#corporate-power-and-planetary-development)).

Open:

- The counts: regions open to founding, a reserve for late joiners, a protected AI economy and a
  pool for acquisition are separate allocations, and none is chosen.
- `Found` checks only that the region is ungoverned and the company can pay. Whether founding
  should also need a reachable public station, as the starter venue does, is open.
- Late joiners enter an evolved economy. Any catch-up help needs an authored source and limits;
  earlier players' development is never undone to even the map.
- Long simulated runs, for short and long server lives, measuring concentration, entrants'
  chances, save growth and recovery time ([L01](kanban/01-to-do/hosting-and-recovery/p1-ft-l01-hardening-capacity-and-a-soak.md)).

## Open engine dependencies

None: L04's admission and rank are Jettison's
[J35](../../jettison/docs/kanban/03-done/simulation/p2-ft-j35-dock-control-a-game-decides.md). Everything else here is
Manifest's: tenders, bribery, offers, concessions and colonies use the
engine's commands, saved world and journal as they are.

## Decisions

The settled choices are in the ledger under
[Planetary development, corporate power and the frontier](planetary-development-plan.md#planetary-development-corporate-power-and-the-frontier).
The key ones are [D-010](decision-ledger.md#d-010) (no win condition),
[D-015](decision-ledger.md#d-015) (acquisition and protection), [D-016](decision-ledger.md#d-016)
(port construction), [D-018](decision-ledger.md#d-018) (core and frontier),
[D-030](decision-ledger.md#d-030) (the concession's clock), [D-040](decision-ledger.md#d-040)
(competitive bids, then corruption), [D-041](decision-ledger.md#d-041) (protected bookings) and
[D-048](decision-ledger.md#d-048) (basic public access).

## Source

What these tasks extend:

- `source/game/world/include/manifest/world/State.h`: `Region`, `Organisation`, `Tender`,
  `Bid`, `Fees`.
- `source/game/company/include/manifest/company/Company.h`: `Found`, `SetFees`.
- `source/game/procurement`: tenders and awards, where bribery joins.
- `source/game/travel/src/Travel.cpp`: where every arrival asks for a berth.
- `source/game/content/include/manifest/content/Definitions.h`: `VenueDefinition`,
  `ConcessionTuning`.
- `source/game/company/src/Concessions.cpp`, `source/game/host/include/manifest/host/RunningTime.h`: the
  concession, extraction and the running clock (L06).
- `data/scenarios/governance.yaml`, `data/tuning/balance.yaml` (`concessions`, `extraction`).
