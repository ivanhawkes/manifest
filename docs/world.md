# The hosted world: state, commands and queries

The [hosted world](glossary.md#hosted-world) is the one authoritative copy of a Manifest game: a
single Jettison `SimWorld` that the [host](host.md) starts and steps. Every company, ship, order,
region and account lives in it as an [entity](../../jettison/docs/glossary.md#entity) with
[components](../../jettison/docs/glossary.md#component), and nothing else holds game state. This
document covers the three modules that frame it:

- `world` defines the state: the entities' kinds and names, the components, the initial state a
  scenario seeds, and the rules a save must keep to load.
- `command` is the one way in. A player's intention is a [request](glossary.md#request), admitted
  in order, run at the next [step](glossary.md#step) and answered with a structured result.
- `query` is the one way out. A [snapshot](glossary.md#snapshot-query) copies what one actor may
  see, at a completed step.

The [development sandbox](sandbox.md) is a separate simulation; no hosted command reads or writes
it.

The picture below shows the path a request takes, and how what it changed comes back to the player.

```mermaid
flowchart LR
    F["Frontend: console or remote server"] -- "Admit(actor, sequence, command, payload)" --> A["Requests (admission)"]
    A -- "Receipt: queued, completed or refused" --> F
    A -- "Request, in global order" --> Q["World's command queue"]
    Q -- "start of the next step" --> E["Requests::Execute: the command's handler"]
    J["A standing policy's job"] -- "Requests::Act" --> E
    E -- "writes" --> S["Components and services"]
    E -- "Completed result" --> L["Request ledger"]
    S -- "Query::Observe(actor)" --> V["Snapshot"]
    L -- "Outcome(actor, sequence)" --> F
    V --> F
```

## Concepts

**Kind and identity.** Every hosted entity carries an `Identity`: its `World::Kind` and a text
ID, given when it is created and never changed. The kind is part of the name, so a company and an
organisation both called `Shared` are two entities, and a region's public and household accounts
both carry the region's ID. The `Identities` [world service](../../jettison/docs/glossary.md#world-service)
looks an entity up by kind and ID, and issues new IDs.

**Accounts.** An [account](glossary.md#account) is an entity of its own, of an account kind, named
by its owner's ID; its `Account` component holds a balance in whole
[credits](glossary.md#credit). Money moves between accounts, never inside an owner's component.
`World::AccountOf` gives an owner kind's account kind (a `Broker`'s is a `BrokerAccount`).

**Principal and actor.** A [principal](glossary.md#principal) is a player's control identity in the
world: a `Principal` entity with a display name, and `npc` set for one the world runs
([D-097](decision-ledger.md#d-097)). Credentials and connections are not world state. An
[actor](glossary.md#actor) is who sends a request, as the trusted caller resolved it: a principal
by its ID, or the `Administrator`, the host itself. An actor is never read from a payload.

**Request, admission and receipt.** A [request](glossary.md#request) names a command and its
version, carries its payload as canonical binary bytes, and is numbered by its actor's own
sequence. [Admission](glossary.md#admission) checks it, gives it the next global order and queues
it; the [receipt](glossary.md#receipt) says it was queued, already completed, or refused and why.

**Request ledger.** The [request ledger](glossary.md#request-ledger) is the `Requests` service's
saved record of every actor's progress: the next sequence and the last 256 completed requests with
their results. The requests pending are the world's queue's alone. It is what makes a retry safe.

**Snapshot.** A [snapshot](glossary.md#snapshot-query) is a value copy of what one actor may see:
their own company, every market's published report, live where their fleet is docked, the tenders
they may see and every region. Nothing in it points back into the world.

## How it works

### Registering a world

The host builds the world in a fixed order, because registration order is the save's order
(`source/game/host/src/Start.cpp`):

1. `World::RegisterWorld` registers the hosted components, in the order the host suite pins
   ([the state inventory](#the-state-inventory)), and adds `Manifest.Identities`.
2. `Command::RegisterRequests` registers `Command::Request` as the world's one queued command
   type and adds `Manifest.Requests`.
3. `Travel::Register`, `Company::RegisterCommands`, `Trade::Register`, `Policy::Register` and
   `Procurement::Register` register their systems, their commands' handlers on `Requests`, and the
   rules `Identities` holds a load to.
4. For a new world, `World::CreateInitialState` seeds the scenario, then the travel, trade and
   policy modules open the stations, post the brokers' first quotes and provision the NPC traders.

Each module's rules and lookup tables are rebuilt from the content at every start, not saved. That
is why the journal recovers a world only under the exact content and command versions it was saved
with ([D-111](decision-ledger.md#d-111), [persistence](persistence.md)); a plain `SimWorld::Load`
compares neither.

### Kinds and their IDs

The kinds, and where each ID comes from:

| Kind | ID | Made by |
| --- | --- | --- |
| `Principal` | the principal's own ID | provisioning ([companies](companies.md)), or a scenario's NPC trader ([policies](policies.md)) |
| `Company`, `CompanyAccount` | issued `Company<n>` | provisioning |
| `Organisation` | the scenario's, or issued `Organisation<n>` | the scenario, or founding a homeworld, buying a region or founding a colony ([governance](governance.md)) |
| `Region`, `PublicAccount`, `HouseholdAccount`, `Household`, `Employer`, `EmployerAccount` | the region's ID | the scenario |
| `Ship` | issued `Ship<n>` | provisioning |
| `Broker`, `BrokerAccount`, `VenueAccount`, `Market` | the venue's ID | the scenario |
| `Order` | issued `Order<n>` | placing an order ([trading](trading.md)) |
| `Project` | `<region>:<project>` (`World::ProjectId`) | the scenario, or queueing a project |
| `Tender`, `TenderAccount`, `BondAccount` | the tender's ID, from the tender counter | publishing a tender ([governance](governance.md)) |
| `Bid` | `<tender>/<company>` (`World::BidId`) | bidding |
| `Concession` | issued `Concession<n>`, kept in the `Concession` on its region's entity: no entity of its own | a port built on a frontier region ([economy](economy.md#frontier-concessions-and-extraction)) |
| `Extraction` | issued `Extraction<n>` | starting an extraction project |
| `Colony` | issued `Colony<n>` | starting a company's colony ([economy](economy.md#a-companys-colony)) |
| `Expedition` | issued `Expedition<n>` | funding a stargate expedition ([space plan](space-plan.md#settled-rules-l09)) |
| `Party` | issued `Party<n>`, kept in the `Parties` on its station's market or its ship: no entity of its own | a station listing [people who want a ride](travel.md#passengers) |
| `Clock` | `Running` (`World::kRunningClockId`), one | the first running-time observation |

`Identities::Issue` counts each issued kind up from 1, skips an ID the kind already holds, and never
hands one out twice: the counters are saved, so a load carries on from them. The number is spent
when it is issued, so a handler checks everything that could refuse the action first. An exhausted
counter is not a refusal: the handler throws, which stops the step. `Identities::Create` is the
only way to make a named entity, and `Destroy` the only way to remove one (a filled or expired
order is removed so). The lookup is hashed by kind and ID, since every step resolves its regions,
owners and accounts through it, and nothing walks it in order. It is not saved; every load rebuilds it
from the loaded `Identity` components and refuses two entities of one kind and ID, or an empty ID.

### The state inventory

Every authoritative value is in a registered component or a world service. The components, by the
entity that carries them (`source/game/world/include/manifest/world/State.h`):

| On | Components | Holds | Explained in |
| --- | --- | --- | --- |
| every hosted entity | `Identity` | its kind and ID | this document |
| a principal | `Principal` | the display name and `npc` | [trading](trading.md) |
| a company | `Company`, `Stock`, `Paid`, `Licences`, `Claims`, `Debts`, `SocialScore`, `Scouted` | its principal and name; its goods at each venue, available and reserved, and the loose oxygen of the tanks its ships exchanged there; the last price it paid for each item; the polities licensing it; the grants it has claimed; the fines it owes; its social score and latest marks; the markets its ships scouted lately, and when | [companies](companies.md), [policies](policies.md#scouting) |
| an organisation | `Organisation`, `Bans`, `Puppet` | its kind and name, and the principal who directs it (empty for the AI's); the goods a polity bans, each from a step; a colony's puppet government's company | [governance](governance.md) |
| a region | `Region`, `Knowledge`, `Facilities`, `Development`, `Fines`, `Deposits`, `Concession`, `Acquired`, `Borrowing` | planet, civilisation, governor, population, health, happiness, wage-tax rate, corruption; skills and recipes; facilities; a player governor's development policy; its override fine rate and the fines it forgave; whether it is frontier, its concession's published term, its reserves and its kind of world; its concession, once granted; the company that last gained it and the step; what companies lend it and are owed | [governance](governance.md), [economy](economy.md) |
| an extraction project | `Extraction`, `Stock` | its company, region and venue, phase, what is on the surface, in transit and received, its robots; its equipment while it is delivered | [economy](economy.md#frontier-concessions-and-extraction) |
| a colony | `Colony`, `Stock` | its company, region and name, phase, and what its households had gone without at the last day's end; its goods while they are delivered | [economy](economy.md#a-companys-colony) |
| a stargate expedition | `Expedition`, `Stock`; its carrier's `Sim::Transform` and `Sim::InFrame` | its sponsor, a company or a region's government (L88), origin venue and jump point, target system and jump point, phase, the credits held, the step its origin gate's work began, the step its preparation pauses at, its launch's frozen terms and its arrival on the running clock; its equipment while it is delivered, and once cancelled what its sponsor has no store for; a government's open pair's crossing supplies; in flight and commissioning, where its carrier is | [space plan](space-plan.md#settled-rules-l09) |
| a joined stargate pair | Jettison's `Transit::Link` | its two jump points, each a system's frame and a name, and the seconds to cross it | [space: routes](space.md#routes) |
| a star system's gate sites added while the world runs | Jettison's `Physics::RunTimeFrame`, `Space::GateSites` | the system's frame and its revision; each gate site a rival expedition's carrier made there, a jump point as a system file has one | [space: gate sites](space.md#gate-sites-added-while-the-world-runs) |
| a star system generated while the world runs | Jettison's `Physics::RunTimeFrame`, `Space::GeneratedSystem` | the system's frame; its definition, as a system file gives one, and its place in the galaxy; its gates and regions are entities of their own | [space: systems generated](space.md#systems-generated-while-the-world-runs) |
| the running clock | `RunningClock` | the milliseconds the server has run the world | [persistence](persistence.md#the-running-clock) |
| a gate | `GateFare` | its name, operator and kind, its fare scale and the company that owns it | [travel](travel.md#gate-fares) |
| an account | `Account` | whole credits | this document |
| a ship | `Ship`, `Journey`, `Cargo`, `LifeSupport`, `Fuel`, `Refuel`, `Insurance`, `Systems`, `Arrears`, `Policy`, `Job`, `StandingRoute`, `HelmLease`, `Damage`, `Booking`, `Parties` | hull and dock; journey leg, the fuel it paid, an override's fine, its docking fee and whether it is paid, and the gates of the route it was admitted on; lots and opened totes; tanks, cartridges, connection and a tank exchange's end; fuel; the refuel choice; systems bought; berth debt; standing policy and job; its standing route and where it is on it; the step its player's helm is left at; the repair bill not yet docked; its latest booking at a private venue, its price, windows, cap and what it took | [companies](companies.md), [travel](travel.md), [stations](stations.md), [policies](policies.md) |
| a broker | `Broker`, `Stock` | the venue's operator; the broker's goods | [trading](trading.md) |
| an employer, a household | `Stock`, `Production`, `Pantry` | goods; batches under way, goods on the ground and on their way up or down, and the tax carry; opened totes, unmet needs and pressure | [economy](economy.md) |
| a market | `Sales`, `Fees`, `Pricing`, `Terms`, `Construction`, `Operation`, `Stock`, `Parties` | ships' recent trades and last sales; posted charges; the fee level; a private venue's booking terms, once its owner sets them; a port site's construction, and the goods delivered to it while they are gathered; a public port's operation, its contract and its operating tender's bids | [trading](trading.md), [stations](stations.md) |
| the published reports, one entity of no ID ([D-131](decision-ledger.md#d-131)) | `Reports` | every market's report as published, those waiting out the delay and the older ones, and the steps a sales window spans | [trading](trading.md) |
| an order | `Order` | its terms, what remains, its escrow, its expiry and the request that placed it | [trading](trading.md) |
| a warehouse receipt | `Warrant` | its holder, venue, item, totes and asking price | [trading](trading.md#warehouse-receipts) |
| a forward contract | `Forward`, with its margins' `BondAccount` | its seller, buyer, venue, item, totes, price, margin and due step | [trading](trading.md#forward-contracts) |
| a loan | `Loan` | its borrower, lender, receipt, principal, interest, days and due step | [trading](trading.md#loans-against-receipts) |
| an auction | `Auction`, with its leading bid's `BondAccount` | its debtor, the ship seized from, venue, item, totes, the storage owed, bidder, bid, least next bid and last step | [trading](trading.md#auctions) |
| a project, a tender, a bid | `Project`, `Stock`, `Tender`, `Bid` | phase, work and queue place, and delivered inputs, at the station and brought down; terms, closes, award and deliveries; a sealed total, revision and influence paid | [governance](governance.md) |

Goods are counted in whole [totes](glossary.md#tote) and money in whole credits; a price is a
[decimal price](glossary.md#decimal-price) saved as its raw microcredits, never as a `double`.
`Travel::Register` attaches 25 engine components after these, a ship's place in space (transforms,
who holds its helm, bodies, docking, lanes and cruise, and the mark of a ship that came out of a cruise at rest; see
[travel](travel.md) and [space](space.md#cruising)), and the gate sites added to a star system while the world runs. The world's three services, in the
order they are added, are `Manifest.Identities` (the ID counters), `Manifest.Requests` (the
request ledger) and Jettison's `physics`. The host suite pins both lists
(`source/game/host/tests/HostTests.cpp`).

Some things are deliberately not state: the token file, the server's sessions and unsent replies,
the pause and time compression, the event queue, the frontends' own state and every wall-clock
time. Timing lives in the clock's step and in steps written into state (an order's expiry, a
tender's closes, a job's retry), so no system keeps a timer of its own.

### The initial state

`World::CreateInitialState` seeds a new world from the selected [scenario](content.md), in its
authored order, so the same content always makes the same world (the `world` suite compares two
worlds' [state hashes](../../jettison/docs/glossary.md#state-hash)):

1. Each organisation, directed by no player.
2. Each region, with its `Knowledge` and `Facilities`, its public and household accounts at their
   authored funds, its `Household` (an empty `Stock` and `Pantry`), its `Employer` (`Stock`,
   `Production`) and employer account, and its projects. The first project is `Tendering`, the
   rest `Queued` behind it ([D-110](decision-ledger.md#d-110)).
3. Each venue: a [broker](glossary.md#broker) holding the venue's authored stock, the broker's
   account at `brokers.treasury` in `data/tuning/balance.yaml`, the venue's empty account, and the
   `Market` with its `Sales`, its `Fees` from the tuning's `charges` and its `Pricing` level.

It throws `std::invalid_argument` for a content set with no scenario selected, or a world that
already holds any of these entities. No player exists yet: players arrive by provisioning.

### The content a world grows

A world that generates systems as it runs ([L12](kanban/03-done/space/p2-ft-l12-a-generated-frontier.md)) reads
them where it reads the scenario's: each world has a [content set](content.md) of its own, copied from the loaded
one as its modules are registered (`Identities::SetContent`), and `Identities::Grow` makes its systems, galaxy,
venues and regions again as a system is added or a colony's port on one is built: the loaded ones, then each generated
one by its count, a built colony port's venue with its [kind of world's](economy.md#kinds-of-world) market and its region among the scenario's
([D-188](decision-ledger.md#d-188); `Content::GrownBy`).

- **Nothing of it is saved.** It is worked out from the saved `Space::GeneratedSystem`s and the built ports'
  `World::Construction`s, so a load gives the set the save's own: made in `Prepare`, put in place in `Commit`, and a
  load that fails leaves the old one whole.
- **Its address, and all but those four lists, never move.** A pointer, reference or view into the lists is good
  only until the set grows, so none is kept across steps: what a module works out from them it keeps as a
  `World::FromContent`, made again as it is next asked for once `ContentVersion` has moved.
- **It grows on the stepping thread,** in the frontier's and the ports' systems, when no pass shared over threads is
  under way; what reads it reads it there, between steps or in them.

### What a load refuses

A save is the world's own (`SimWorld::Save`); how the engine checks and commits one whole is in
[Jettison's persistence](../../jettison/docs/persistence.md#the-worlds-save). On top of that,
`Identities::Prepare` holds the staged entities to Manifest's rules, and `Identities::Commit` puts its
counters and rebuilt lookup in place only once every service and load check has taken the save. A
save that breaks one fails as a `FormatError` and leaves the running world as it was. Each
component type has a `World::Broken` check for its own rules (sorted, none twice, no empty
holding, finite and not below 0), and the cross-entity rules include:

- every sell order's remaining totes are exactly what its owner reserves at that venue, and the
  reverse;
- an order's owner, the owner's account and the venue's account exist;
- arrears are owed only by a docked ship, and a ship's life support is connected only to a venue
  the world holds;
- a region works at most one project at a time, and each project has its `Stock` and its region;
- an open tender's account holds its budget, an awarded one's holds its total less what it has paid,
  and its bond is in its `BondAccount`; a bid is on an open tender, within its budget;
- a party of passengers is in one place, its ID one issued, its region and stations the world's;
- a market report is of a venue the world holds.

The rules that need content are given to `Identities` by the modules that own them, at
registration:

| Setter | Given by | Then a load also checks |
| --- | --- | --- |
| `SetHolds` | `company` | each ship's cargo fits its hull and systems |
| `SetFuelTanks` | `company` | each ship's fuel fits its tanks |

Without a setter, as in a test world with no company commands, a load checks that component's own
rules alone. A rule that needs only its own module's content is that module's load check
(`SimWorld::AddLoadCheck`), added at registration and run after every service's `Prepare`:
`trade`'s, that an opened tote, in a hold or a pantry, holds no more than one tote of its item;
`procurement`'s, that each project is one the content defines, worked within its steps, holding only
what it needs; and `company`'s, that every market has `Fees` for every pad class, within the usury
limit, that a company claims only the scenario's grants, and that each tank and cartridge holds no more
than its hull's.

### Admission

`Requests::Admit` is the only way a request reaches the world. A frontend calls it with the actor
it has resolved, the actor's sequence, the command's name and version and the payload bytes. The
console resolves the actor from its command line and the [server](server.md) from the session's
[token](glossary.md#token). Admission checks, in this order:

1. The actor: an ID of 1 to 256 bytes (`kMaxActorIdBytes`) and, for a principal, one the world
   has, unless the command admits newcomers (`Newcomers::Admitted`: `Provision` alone, a player's
   own start, [D-122](decision-ledger.md#d-122)). Otherwise `NotAuthorised`.
2. A sequence the actor has already used is answered from the ledger, or from the world's queue
   while it is pending, before any handler is asked.
   Below the retained range it is `RequestTooOld`. Otherwise an identical request (same command,
   version and bytes) gets its original receipt, `Queued` with its order or `Completed` with its
   result and step, and a different one is `RequestConflict`.
3. The command: registered at exactly this version (`UnsupportedCommand`), sendable by this
   actor's kind, or by any principal where it admits newcomers (`NotAuthorised`), a payload of at most 4,096 bytes (`PayloadTooLarge`) that
   decodes as the command's type (`MalformedPayload`), and its screen where it has one (`Requests::Screen`): what
   the server asks of a payload by its own settings, as the [word filter](companies.md#the-word-filter) does of a name
   (`NameNotAllowed`). Nothing asks it again, so no save, journal or replay rests on those settings.
4. The sequence: exactly the actor's next (`SequenceGap`), with room left to count
   (`SequenceExhausted`).
5. Room: at most 32 pending requests for the actor and 1,024 in the world's queue, its last place the
   host's clock's (`QueueFull`).

A refusal consumes no sequence and writes nothing. A request that passes gets the next global order
and is pushed onto the world's command queue as a `Command::Request`. It runs at the start of the
next step. Admission promises nothing about the outcome: a request admitted now may still be
rejected when it runs, because earlier requests in the same step can spend the money or take the
pad it needed.

The limits are constants in `source/game/command/include/manifest/command/Request.h`, and a save
is held to them:

| Constant | Value | Bounds |
| --- | --- | --- |
| `kRetainedResults` | 256 | completed results kept per actor |
| `kPendingPerActor` | 32 | an actor's requests admitted and not yet run |
| `kQueueCapacity` | 1,024 | requests queued on the world |
| `kMaxPayloadBytes` | 4,096 | one request's payload |
| `kMaxActorIdBytes` | 256 | an actor's ID, so a journal batch of the most requests stays readable |

### Running a request

`SimWorld::Step` first applies the queued commands in queue order, which is admission's global
order, then runs the systems ([the step, in order](architecture.md#the-step-in-order)). Each
request goes to `Requests::Execute`, which checks it is the actor's next pending sequence, adds it
to their completed list and calls the command's handler with the actor. The handler checks the
world as it is now, not as it was at admission: ownership, docking, funds, stock and capacity. Its `Result` is
recorded with the step it ran at, which is the clock's step before the step advances it.

While a handler runs, `Requests::Running()` and `RunningOrder()` give its request's sequence and
global order, so an order can record the request that placed it and a bid the order it was accepted
at.

`Command::Result` lists every outcome. `Succeeded` and the admission codes above belong to this
module; the rest are the commands' own (`InsufficientFunds`, `NotDocked`, `BookFull`,
`Governed`, ...), and each feature document lists its command's codes. A rejection is an expected
answer, not an error, and the frontend owns its wording.

### Retries and the ledger

An actor numbers their requests 1, 2, 3, ..., and a frontend that does not know where it is asks:
`Requests::NextSequence(actor)` is advertised when a remote client connects and with every reply.
Retrying a sequence is always safe: it never runs twice. Sessions of one actor share the sequence,
so two frontends that clash get `RequestConflict` ([D-082](decision-ledger.md#d-082)).

The life of one sequence is shown below. Every sequence below the actor's `next` was admitted;
those from `floor` are completed and then pending; those below `floor` were pruned.

```mermaid
stateDiagram-v2
    [*] --> Unused
    Unused --> Unused: "refused at admission (no sequence spent)"
    Unused --> Pending: "admitted: next global order"
    Pending --> Completed: "run at the next step, result recorded"
    Completed --> Pruned: "256 newer results kept"
    Pending --> Pending: "identical retry: Queued"
    Completed --> Completed: "identical retry: Completed, same result"
    Pruned --> Pruned: "any retry: RequestTooOld"
```

A request with the same sequence but another command or payload is `RequestConflict` while it is
pending or completed. Pruning is by count, never by time, and `floor` is saved, so a pruned
sequence is still too old after a restart. A rejected request still spends its sequence.

`Requests::Outcome(actor, sequence)` returns a completed request's result while it is retained.
It is the sender's alone, as a snapshot is.

A receipt is not a durable acknowledgement. A server's crash loses what ran since its journal's last
flush, and those sequences are then free again ([D-113](decision-ledger.md#d-113),
[saves and the journal](persistence.md)).

### Acting for the world's own agents

A standing policy's job trades for its ship's owner, a player's or an NPC's, through the same
commands a player sends ([D-097](decision-ledger.md#d-097)). It calls `Requests::Act`, which checks
the command, version, actor and the payload's type and runs the handler at once on the payload as it
is, never written and read. There is no admission,
sequence, ledger entry or queue, and nothing is recorded, because the state that made the job act
makes it act again in a replay, as Jettison's `SimWorld::Apply` does
([commands](../../jettison/docs/simulation.md#commands-controllers-and-the-helm)). `Running()` is 0
while it runs. NPC traders are provisioned the same way, with the `Administrator` acting.

### Saves and replay

The ledger is saved as one `Command::RequestLedger`: the last global order and each actor's
`next`, `floor` and completed requests. The pending requests are saved once, in the world's queue.
A save loads only if the queue holds exactly every actor's pending sequences, those from their last
completed to `next`, in sequence and admission's order, each one a payload its command can read. A
pending sequence the queue lacked would answer its retry as queued for ever.

With recording on, the world keeps every request it ran with its step
([replay](../../jettison/docs/simulation.md#saving-hashing-and-replay)). Fed back to a world
loaded from the same start, `Execute` rebuilds each actor's ledger as it runs them, without
admission, and skips one already completed. A request no admission could have made (out of
sequence, or out of admission's order) throws `std::logic_error` and stops the step. The journal
([persistence](persistence.md)) is built on this: it writes the requests of each run of steps, and
a restart replays them over the last snapshot.

### Transaction boundaries

Jettison leaves a world part-way through a step when a command or a system throws, and only a load
recovers it ([a step](../../jettison/docs/simulation.md#a-step)). So every expected failure is a
`Result` decided before the first write, and a throw means an invariant broke:

| Unit | Plans before writing | On an expected failure |
| --- | --- | --- |
| one admitted command | everything it will write: reservations, its whole matching pass, fees, refunds, counters | refused with no business write; only the clock and the ledger's outcome change |
| the expiry sweep, once a step | every refund of the step's expiries | none expected: the refunds are already escrowed |
| one broker's requote | cancelling its orders, their refunds, its new orders and their matching | it posts what it can fund |
| one travel transition | the journey's next leg and the engine command that leads to it | the journey records the refusal and waits or fails, the cargo kept |

Each command's rules are in its feature document: [trading](trading.md) for matching and
settlement, [travel](travel.md) for journeys.

### Queries

`Query::Observe(world, identities, actor, watched)` copies out a `Snapshot`. It is called between steps,
never from a handler, so it reads only completed state, and observing changes nothing (the `query`
suite checks the state hash). What each actor sees:

| Part | A principal | The `Administrator` |
| --- | --- | --- |
| `step` | the steps completed | the same |
| `companies` | their own company, none before provisioning: credits, holdings, ships (name, dock, cargo, journey, life support, hold, systems, policy, job, standing route, fuel), resting orders oldest first, sealed bids | every company |
| `markets` | every market's published [report](glossary.md#report-market), `live` in its place where a ship of theirs is docked, observed at this step | none: it has no fleet |
| `tenders` | open or kept closed: those their company bid on (while the bid stands) or was awarded, those of a region they direct, and every one at the `watched` venue, which `tendersAt` names | every tender |
| `regions` | every region with its governor and condition; the treasury, queue and development policy only of a region they direct | every region in full |
| `gates` | every gate's operator, kind and fare scale | the same |

A principal the world does not have sees no company and no market, but still the regions and,
watching a venue, its tenders. How late a published report is, and when one is live, is in
[trading](trading.md#market-observations); no other company's stock, credits or orders are ever in a
snapshot. A snapshot is of the step it was taken after; how often the [server](server.md#a-sessions-life) sends
one to a session is its own cadence. Frontends own all wording.

## Using it

### From the console

The console's hosted commands go through the same admission. This session is the console suite's
(`source/tools/console/tests/ManifestConsoleTests.cpp`), with output shortened; see
[the console](console.md) for every command.

```text
> host trading
> provision Ada "Ada Co" "Kestrel"
Queued Host's request 1 in order 1: it runs at the next step.
> step
... Manifest.Company.Provision: Succeeded at step 0
> observe Ada
... Company1 'Ada Co': 25000 credits
... Ship1 'Kestrel' HullLoneTraderStarter, docked at VenueKaupangr
> cargo load Ada Ship1 VenueKaupangr ItemCopper 3
Queued Ada's request 1 in order 2: it runs at the next step.
> step
... InsufficientStock at step 1
> cargo load Bea Ship1 VenueKaupangr ItemCopper 3
Refused: NotAuthorised.
```

The load is admitted and then rejected by the command's own rules (Ada's company holds no copper
there). Bea's is refused at admission: the world has no principal `Bea`, so nothing is queued.

### Registering a command and admitting it

A module registers each command once, with its payload type, version and the one actor kind that
may send it. This is the command suite's test command
(`source/game/command/tests/CommandTests.cpp`):

```cpp
requests.Register<Grant>(
    "Test.Grant", grantVersion, ActorKind::Principal,
    [this](SimWorld &target, const Actor &actor, const Grant &grant)
    { return ApplyGrant(target, actor, grant, identities); });

const std::vector<std::byte> payload =
    BinaryArchive::Write(Grant{"RegionA", amount}, FormatVersion{kGrantVersion});
const Receipt receipt =
    requests.Admit(world, actor, sequence, "Test.Grant", kGrantVersion, payload);
```

The payload type is registered with Reflect, and its version is the binary archive's
[format version](../../jettison/docs/glossary.md#format-version). A handler returns a `Result` and,
for anything but `Succeeded`, has written nothing.

### Observing

From `source/game/query/tests/QueryTests.cpp`:

```cpp
const Snapshot adas = Manifest::Query::Observe(world, identities, kAda);
REQUIRE(adas.companies.size() == 1);
CHECK(adas.companies[0].companyId == "Company1");
```

### The registered commands

Each feature registers its own commands, with their versions, senders and rules, beside its handlers
(`Register` in `source/game/<feature>/src`, explained in that feature's document). The build's names
and versions are `Requests::Commands()`, in name order, which a world's `identity` file records
([D-111](decision-ledger.md#d-111)); no list is kept here, as one by hand falls behind.

## Limits and open work

- One world per host: a request carries no world ID, and none is needed until a host runs more
  than one world.
- Snapshots are whole, sent after each step; deltas wait until a measurement shows they are needed.
- A receipt is not durable: see [saves and the journal](persistence.md#what-a-crash-loses).
- A command's version is fixed for a world's life until player testing: the journal refuses to
  recover a world under a build with another version ([D-111](decision-ledger.md#d-111)).

## Decisions

The decisions are under [the hosted world](decision-ledger.md#the-hosted-world-state-commands-and-queries)
in the decision ledger. The key ones: [D-082](decision-ledger.md#d-082) (sessions share an actor's
sequences), [D-089](decision-ledger.md#d-089) (a new player gets a company and a ship, no region),
[D-097](decision-ledger.md#d-097) (jobs act through the players' commands),
[D-111](decision-ledger.md#d-111) (a world loads only under its own content and command versions)
and [D-113](decision-ledger.md#d-113) (what a crash may lose). How the boundary was designed is in
[the Stage 3 record](history/stage-3-authority-plan.md).

## Source

| Module | Key headers | Suite |
| --- | --- | --- |
| `source/game/world` | `World.h` (`RegisterWorld`, `CreateInitialState`), `State.h` (kinds and components), `Identities.h` | `world` |
| `source/game/command` | `Request.h` (`Result`, `Actor`, `Request`, the limits), `Requests.h` (`Requests`, `Receipt`) | `command` |
| `source/game/query` | `Query.h` (`Observe`, `Snapshot` and its views) | `query` |

The host's inventory test (`source/game/host/tests/HostTests.cpp`) pins the component and service
lists, and the fixtures in `source/test/FixtureTests.cpp` drive whole scenarios through admission.
