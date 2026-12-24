# Space: open plans

This document holds the open work on Manifest's space setting: the stargates that open new star
systems, the moongates that join the planets of one system, and the refinements waiting on the
traffic lanes and gates. What is built is in
[space: star systems, lanes, gates and cruising](space.md); read that first. The journeys a
company's ship makes on top of it are [travel](travel.md)'s.

Each section names its task in the [kanban](kanban/README.md), which sets when it is done.
A rule marked *selected* is the user's decision; everything else is a proposal or an open question.

| Task | What it delivers |
| --- | --- |
| [L09](kanban/03-done/space/p2-ft-l09-stargate-expedition-rules.md) | The stargate rules, and the space and engine parts they need |
| [L10](kanban/03-done/space/p2-ft-l10-a-fixed-gate-pair.md) | The first gate pair delivered to an unconnected system |
| [L88](kanban/03-done/space/p2-ft-l88-expedition-sponsors-and-deadlines.md) | A government sponsor, cancellation, the deadline and the cap |
| [L11](kanban/03-done/space/p2-ft-l11-rival-connections.md) | Rival gate pairs into systems that already have one |
| [L12](kanban/03-done/space/p2-ft-l12-a-generated-frontier.md) | Generated frontier systems published during live play |
| [L35](kanban/03-done/space/p3-ft-l35-moongates.md) | Moongates |
| [L36](kanban/01-to-do/space/p6-ft-l36-station-traffic-lanes.md) | Station traffic lanes (parked) |
| [L38](kanban/01-to-do/space/p6-ft-l38-gate-refinements.md) | Gate refinements |

## Stargates (L09 to L12)

A stargate is how a new star system is opened for trade. Today a system is reachable only if
content joins it by a lane. The stargate plan makes opening one a project: a government or a
company pays to build a pair of gates, sends one across interstellar space on an unmanned carrier,
and opens the lane when both ends work. It is Manifest's long game of expansion and of monopoly:
whoever owns a gate controls who may use it.

<a id="l09"></a><a id="l10"></a><a id="l11"></a><a id="l12"></a>

The tasks build it in this order: the rules and the parts they need ([L09](kanban/03-done/space/p2-ft-l09-stargate-expedition-rules.md)),
one pair to a system that exists but has no lane ([L10](kanban/03-done/space/p2-ft-l10-a-fixed-gate-pair.md)), rival pairs
([L11](kanban/03-done/space/p2-ft-l11-rival-connections.md)), then systems generated during play
([L12](kanban/03-done/space/p2-ft-l12-a-generated-frontier.md)). The direction is [D-017](decision-ledger.md#d-017).

### Selected rules

| Rule | Selected |
| --- | --- |
| Who opens a system | A government or a [company](glossary.md#company) funds a stargate and ships it there physically. |
| The flight | Unmanned and automated, at a multiple of light speed. It progresses with no client connected, over server-running time. |
| Its duration | By distance, at a configurable speed. The first value to test is six server-running hours a light year. The rate and duration are fixed at launch. |
| The pair | Each connection is a fixed pair of gates. One gate does not serve several destinations; another destination needs another pair. |
| Construction | Both gates are built at an accessible origin. One is installed there; the other travels with the power, controls and equipment to deploy itself. |
| Commissioning | Two server-running hours of remote work after arrival, to test. The lane opens only when both gates are ready. |
| Initial ownership | The sponsor owns both gates: public assets for a government, company assets for a company. |
| Funding | A capped, reserved budget, paying for delivered equipment and completed services during preparation. |
| Access | The owner sets fees and may refuse anyone, rivals included. |
| The protected return | A ship that enters through a gate may always return once through the same pair, even if the owner bans it later. |
| Operating costs | Energy and supplies per crossing; no idle upkeep yet. |
| Rivals | Anyone may build an independent pair into a system that already has one, without the incumbent's permission. |

A stargate opens access, and nothing else. Building a spaceport, taking a region's government and
granting resource rights are separate operations. The gate grants no planet, settles no colony and
does not start the 72-hour exploitation term of a [concession](glossary.md#concession), which still
starts at an operational spaceport ([planetary development](planetary-development-plan.md),
[L06](kanban/03-done/corporate-power/p1-ft-l06-resource-concessions-and-colonies.md)).

### Settled rules (L09)

The lead's rules of 2026-12-12 ([D-163](decision-ledger.md#d-163)), proposed by the engine lane from
the selected rules above, settle what they left open. The numbers are best guesses for balance
testing, in `balance.yaml`'s `expeditions`; what [L09](kanban/03-done/space/p2-ft-l09-stargate-expedition-rules.md)
built and what it leaves to [L10](kanban/03-done/space/p2-ft-l10-a-fixed-gate-pair.md) is in its card. L10
settled what crossing a pair needs as [D-165](decision-ledger.md#d-165), and moved a government sponsor,
cancellation, the deadline and the cap to [L88](kanban/03-done/space/p2-ft-l88-expedition-sponsors-and-deadlines.md),
which built them as [D-168](decision-ledger.md#d-168): a government's equipment tendered and paid from the
reserve, the deadline on the step clock, a paused project's work resumed where it stopped, and the cap
raised by `Manifest.Company.RaiseExpeditionCap`. A government's funding holds
`expeditions.publicEquipment` (12 million credits) of its equipment's tenders as well, so it seldom raises
the cap.

| Item | Rule |
| --- | --- |
| Sponsor | A government (its region's treasury, public assets) or a company (its own credits, company assets). One expedition delivers one pair to one target. |
| Quote | Fixed at funding: the pair's services, 4,000,000 credits. Its equipment is the sponsor's own, delivered by its ships and bought at the market, as a port's goods are, so the quote holds no goods (an adjustment of the proposal's 6 million, which counted some 2 million of goods the sponsor buys anyway). |
| Reserve | The services less the mobilisation, and a 10% contingency of them, held whole at funding from the sponsor's account, refused all or nothing if it cannot hold them, and spendable on nothing else. |
| Mobilisation | 5% of the services, charged at funding and never refunded, as a port's `mobilisationBps` is. |
| Payment | The services are paid from the reserve as the origin gate is finished, at launch, and the contingency released; paid is spent. A payment the reserve cannot cover pauses the project until the sponsor raises the cap by an explicit command; nothing is borrowed. |
| Equipment | Both gates' kits and the carrier, one list delivered at the origin venue: 1,200 totes of steel, 350 of machinery, 110 of electronics, 80 of robots, 120 of titanium, 40 of copper wire and 200 of fusion pellets (each kit 600 steel, 150 machinery, 40 electronics, 40 robots and 60 titanium; the remote's with 20 electronics and 40 copper wire more, its controls and power; the carrier 200 fusion pellets, its drive's charge, 50 machinery and 10 electronics). All in, it is consumed: committed, neither the sponsor's stock nor counted at the target. One way: the carrier is part of the remote gate, with no salvage. |
| Construction | The origin gate is worked 7 simulation days once the equipment is in (as a port's `workDays`), the remote kit packed alongside. Both within 45 days of funding, or the project pauses for the sponsor's extension, with no penalty beyond the time. |
| Public procurement | A government tenders the equipment through the existing tender rules; the gates stay public assets, never the governor's company's. |
| Cancellation before launch | Releases the unspent reserve; the mobilisation, paid services and delivered goods stay spent or the sponsor's; awarded tenders keep their obligations. None after launch. |
| Launch | All or nothing: the origin gate worked, the equipment in, the services paid; the target another system with no gate of this pair. |
| Flight | Light years × 6 running hours, from the galaxy positions: an FTL multiple of 8,766 (a light year an hour of the fiction) at a pacing of 1/6. Frozen at launch: origin, target, distance, multiple, pacing, the convention's version and the quote. A target is at least 0.01 light years away, a minute of flight, so none arrives in the step it launches; zero distance, a non-finite value, a multiple of 1 or less, a pacing of 0 or less and an unknown system are refused. |
| Running time | The world's running clock (L06, [D-160](decision-ledger.md#d-160)): shutdown consumes none, a disconnected client pauses none, fast stepping adds none. Arrival falls due with an observation and is applied once, in its step. |
| Arrival | Saved apart from opening. The carrier comes out at the target's gate site, a jump point its record has, through no gate and no lane (Jettison's `Transit::ComeOut`). |
| Commissioning | From arrival, while its equipment can operate (no fault in L09, so at once): 2 running hours, quoted before launch; a shutdown pauses it, done work is kept across a restart, with no second kit. |
| Opening | Ready once worked; open in the first step both gates are ready, the origin gate commissioned and in no outage; ready with the origin unavailable is Blocked, shown, and opens when it is ready. The pair is joined as a Jettison `Transit::Link` between the two jump points in the step and the command that open it, so a save, a journal batch and a replay hold both or neither, at the galaxy's 6 minutes and 110 credits a light year ([D-130](decision-ledger.md#d-130)). Journeys under way keep their exits. |
| Ownership and fees | The sponsor owns both gates. Each gate's fare scale is 0.1 to 3 times the lane's toll, set by its owner ([D-132](decision-ledger.md#d-132)), 20% of a company owner's tolls to the regions below ([D-143](decision-ledger.md#d-143)). The owner may refuse any company by a saved ban list a gate, a reason NPC traders and route queries see. |
| The protected return | At admission the outward and return fees are quoted at the two gates' fares and reserved from the ship's company, the outward charged as the crossing commits. The right is the ship's and the pair's, saved with its visit, with no expiry while it stays; its first departure closes it: back through the pair at the held fee whatever the fare or ban, or out another way releasing it. A return mints no right; an arrival the other way mints one for its own way back. The carrier holds none. |
| Operating supplies | Each crossing consumes 1 tote of deuterium pellets for each 5 light years of the lane, rounded up, at least 1, from the departure gate's store at the venue its planet's gate serves, which its owner stocks as cargo (L10: one store for both gates, the origin venue's, [D-165](decision-ledger.md#d-165)); no idle upkeep. At admission the return gate reserves the return's pellets, never promised twice. A shortage stops new admissions only. An outage (an operator's or a test's; no random faults) blocks crossing visibly and keeps every right, fee and reservation; closure refuses new admissions and honours accepted passages and returns; dismantling is not in L09. |

### An expedition's life

An expedition goes through these states. Each is saved, and each is shown to the players apart:
arrival is not the lane opening.

```mermaid
stateDiagram-v2
    [*] --> Preparing: "budget reserved"
    Preparing --> Cancelled: "cancelled before launch"
    Preparing --> InFlight: "launched: origin gate commissioned, equipment ready"
    InFlight --> Arrived: "flight time elapsed"
    Arrived --> Commissioning: "deployment equipment can operate"
    Commissioning --> Commissioning: "paused by shutdown or outage"
    Commissioning --> Ready: "two running hours of work done"
    Ready --> Blocked: "origin gate unavailable"
    Blocked --> Open: "origin gate ready"
    Ready --> Open: "both gates ready"
    Open --> [*]
```

A prepared or flying gate is not a route. The lane is published only when both ends are installed,
commissioned and ready. A retry or a recovery cannot make a second gate or a second connection.

### Funding and launch

The sponsor's budget is authorised and reserved up front, capped. A government spends its region's
public funds; a company spends its own. Public financing does not move the gate to the
[governor](glossary.md#governor)'s company, and public procurement rules apply when a government
[tenders](glossary.md#tender) the supplies.

- **Preparation.** Delivered equipment and completed services are paid from the reserve. Paid
  credits are spent: they cannot be refunded or used for another project. A project that would
  exceed its budget pauses until its sponsor authorises more.
- **Launch.** It needs the origin gate commissioned, and the remote gate, carrier, FTL drive,
  power, controls, deployment equipment and consumables physically ready and assigned. Promised
  future stock is not enough. Remaining contracted services are funded before departure, so a
  launched mission needs no further payments.
- **Cancellation before launch.** It releases only uncommitted funds. Equipment stays the
  sponsor's, paid work stays paid, and awarded supply contracts keep their obligations.

Gate equipment in flight is committed property: not origin inventory that can be spent, nor a
duplicate at the destination.

### Commissioning and the one-way carrier

Remote commissioning starts when the expedition has arrived and its equipment can operate. It needs
no crew, no staffed port and no existing gate at the destination. Two server-running hours is the
first value to test, quoted before launch.

- A server shutdown or an equipment fault pauses the work; a disconnected client does not.
- Completed work is saved and resumes after a restart, without starting over or using another kit.
- Faster simulation stepping cannot complete it: it counts running time, not steps.

The carrier goes one way. Its power, controls and installation hardware become part of the remote
gate, in the sponsor's asset accounts, and its cost is part of the budget. It leaves no reusable
ship and pays out no salvage.

### Flight time

Flight time is quoted from the systems' galaxy positions, not from a route, since the expedition
goes where no lane leads yet. The proposed formula is:

```text
running duration = distance / (FTL speed × expedition pacing)
```

FTL speed is a multiple of light speed. Pacing turns fictional travel time into server-running
time; it is a quoting value, not the measured step rate or a client's playback speed. At the
selected six hours a light year, uninterrupted:

| Separation | Flight | Flight and commissioning |
| --- | --- | --- |
| 2 light years | 12 running hours | 14 running hours |
| 4 light years | 24 running hours | 26 running hours |
| 8 light years | 48 running hours | 50 running hours |

These are starting values for balance tests, not measurements. Preparation adds time, and a paused
commissioning or an unavailable origin gate delays the opening.

The launch terms are saved and frozen: origin and destination, distance, FTL multiple, pacing, the
unit convention's version and the quoted duration. A later change of settings applies to later
launches only. Invalid terms are refused: values that are not finite, an FTL multiple of one or
less, a pacing or duration of zero or less, an unknown system. Twice the distance takes twice the
time; no clamp or fixed wait replaces that. A target nearer than the least distance is refused
([settled rules](#settled-rules-l09)), so none opens a second system at once.

### Running time

An expedition, like the exploitation term, counts server-running time: time the server is up,
observed by the host and recorded with the world: the running clock L06 built
([D-160](decision-ledger.md#d-160)).

- Shutdown consumes no flight time; disconnection does not pause it.
- Wall-clock reads stay out of deterministic systems and replay. The host records elapsed
  observations, and the world applies them as ordered events.
- Elapsed progress is saved in the same [journal](glossary.md#journal) batches as the expedition,
  under the journal's bounded crash-loss contract ([saves](persistence.md)), not counting downtime.
- When an arrival falls due, arrival and successful deployment are told apart. A blocked deployment
  is shown, and time elapsing alone cannot invent a connection.

### Connection and topology

Choosing a target, generating it, arriving, activating the lane and opening the system to trade are
separate saved states. A target may be catalogued or generated before arrival: the world generates one as
players crowd the map, and an expedition flies to it once it is ([a generated frontier](#a-generated-frontier-l12)).

Activating a connection adds to the galaxy at one controlled point in the step:

- existing systems, identifiers, route destinations and journeys survive it;
- the generated system and the lane's identity are saved before the activation is acknowledged,
  and restored before entities and transit on a restart;
- content's definitions, archives, the VFS and registries are reused: no second galaxy loader.

### Gate permits and the protected return

An operational gate's owner sets its fees and may refuse anyone. Ownership and policy changes are
saved; payment and access are checked when a crossing is applied, and refusals are visible to
[NPC traders](glossary.md#npc-trader) and route queries. A policy change cannot strand or
confiscate ships or cargo.

Entry buys the protected return. The diagram shows one visit to a destination through a pair.

```mermaid
sequenceDiagram
    participant Ship
    participant Out as Origin gate
    participant Back as Destination gate
    Ship->>Out: request entry
    Out-->>Ship: quote outward and return fees, reserve both
    Ship->>Out: cross, outward fee charged
    Note over Ship,Back: the visit, with no time limit, even if the owner bans the company
    Ship->>Back: first departure through the same pair
    Back-->>Ship: return fee charged, the right consumed
```

- The outward and return fees are quoted and reserved together before entry. Each is charged once,
  when its crossing commits.
- Accepted terms hold through later price rises and bans. A displayed quote or a pending request is
  not permission; new permits take the current policy.
- The right belongs to that ship and that pair, with no expiry while the ship stays in the
  destination system. Its first departure closes the visit: back through the pair consumes it,
  out by another route releases the unused return fee.
- A return crossing creates no new right, so no ship can hold an unlimited pass.
- The right, the reservations, the charged fees and the outcome are saved with the ship's visit,
  through disconnection and recovery.
- The expedition carrier is not traffic and gets no return.

The fee amounts and the quote are the [settled rules](#settled-rules-l09)'. Fees are whole
[credits](glossary.md#credit), on the existing ledger.

### Operating supplies, outages and closure

Each crossing consumes energy and supplies; idle upkeep is deferred. The goods and quantities are
the [settled rules](#settled-rules-l09)'.

- **Reservation.** At admission the owner reserves the physical supplies the protected return will
  need, until the visit closes. They must exist, and cannot be promised to two ships. The
  passenger's reserved fee is a separate, financial commitment.
- **Shortage.** It stops new admissions; supplies reserved for returns stay reserved.
- **Outage.** A genuine fault blocks service visibly and keeps every right and fund until repair.
  Refusing by policy, or withdrawing reserved supplies, is not an outage and cannot revoke a
  return.
- **Closure.** The owner may close to new business at once, but honours accepted passages and
  returns. Dismantling waits until those end, which may be never: a visiting ship's return right
  does not expire. Closure forces no departure and confiscates nothing.

Fault criteria, repair work, compensation and recurring maintenance are open; no random breakdowns
are selected. Removing a gate from a live galaxy safely, and any salvage payout, need their own
design.

### Rival connections

A government or a company may fund its own pair into a system that already has one, without the
incumbent's permission, including a parallel pair between the same two systems
([L11](kanban/03-done/space/p2-ft-l11-rival-connections.md)).

- Each pair has its own gates, owner and access policy; no owner's gate is shared automatically.
- The rival's remote gate flies on its own expedition, under the same rules, and the incumbent's
  ban cannot stop that flight.
- The rival still needs an accessible origin and its own equipment.
- A gate does not bypass protected planets or active resource concessions, and grants no
  sovereignty or veto over building in the system. A concession's expiry lets rivals exploit the
  planet, but does not oblige a private gate's owner to carry them.

Independent pairs let a rival break a gate monopoly with capital and time. Whether that is
affordable or profitable has not been measured.

[L11](kanban/03-done/space/p2-ft-l11-rival-connections.md) built a company's rival pair into a system
already connected and settled what this left open as [D-166](decision-ledger.md#d-166): a rival funded with no
target jump point makes a gate site of its own as its carrier arrives, placed round the planet of the system's
first jump point; journeys go round a pair that refuses them and keep the route they were admitted on. A rival's
origin is a free gate site its system has, so a parallel pair between two systems already joined, which needs a
site added at its origin too, is open, as are a per-system gate limit and where a site is placed otherwise.

### A generated frontier (L12)

The map grows as players crowd it, by the ratio of ships to the people, planets and stations at which goods
still get made and hauled (the user's, 2026-12-08). [L12](kanban/03-done/space/p2-ft-l12-a-generated-frontier.md)
built it and settled what that left open as [D-167](decision-ledger.md#d-167):

- **When.** People a ship is the measure, the card's runs showed: at the end of every `frontier.intervalDays`
  (7), while the world has fewer people than `frontier.peoplePerShip` (63,000) for each ship, one system is
  generated, so at most one a week. At 63,000 a ship earned 811 credits a day and lost money on the second
  day; at 32,000, nothing.
- **What.** From the world's seed and the count of systems generated, the same in every run: a star, one to
  `frontier.mostPlanets` (3) planets, each with a gate site and an empty frontier region whose deposits are
  `frontier.deposits`, half to all of each, and whose [kind of world](economy.md#kinds-of-world) is drawn by
  `colony.worlds`' weights (L33); `frontier.edgeLightYears` (4) beyond the system farthest from
  the galaxy's middle, so none established moves.
- **Published whole.** Its record, frame, gates and regions in one step, by Jettison's frames defined while
  the world runs (J115), saved with the world and generated again by a replay.
- **Reached by an expedition alone**, to its gate site; an open pair's origin venue then serves its regions, as
  it holds the pair's store, so a colony is founded on a truly empty region
  ([economy: a company's colony](economy.md#a-companys-colony)).

Each of its planets has a port site, where a company with a colony builds a port ([D-184](decision-ledger.md#d-184),
[stations: port construction](stations.md#port-construction)): ships then travel into it through the pair, and the
port's concession is granted.

### Open questions

- Post-launch cancellation, recall, failure and salvage; competing expeditions to one target.
- A per-system gate limit, gate-site placement, retargeting, and delivering gate equipment through
  an existing network.
- Joint ownership, selling one gate of a pair, transferring ships or gates, repair and compensation.
- Revealing a generated system before it is generated.
- No random losses, combat or guaranteed exclusivity are selected.

### What the space module gives it, and the gaps

The parts are Manifest's `space` module since the space extraction; Jettison keeps only the
neutral transit parts ([Jettison's transit](../../jettison/docs/transit.md)). A gap below is
Manifest's to close unless it is a reusable engine seam, which goes to Jettison with a consumer
of its own there. L09 closed the flight, arrival, pair and added-lane gaps, and L10 crossing a pair with its
owner's fares and refusals, which travel applies as a journey starts, not the gates' `TollRule`, and L11 another gate
in a system (their cards).

| Mechanic | What exists | The gap |
| --- | --- | --- |
| Another gate in a system | A gate site added to a system while the world runs, saved with its frame and published with its gate (`Space::GateSites`, `Gates::AddSite`, over Jettison's frames defined while the world runs, J115; L11) | None. |
| A generated system | Its definition and place in the galaxy saved on its frame's entity, its frame, gates and regions published in one step (`Space::GeneratedSystem`, `Gates::MakeGates`, `World::CreateRegion`; L12) | A venue there; routes and the galaxy's toll over a pair into it. |

### Acceptance

The tests each task must add. L09's are in its card.

- [ ] Two systems that exist, plus one with no lane; then a generated target added, and a rival
      pair into a system already connected.
- [x] A government and a company fund expeditions without mixing accounts (L88).
- [x] Launch refused, all or nothing, for missing equipment or funds, or an uncommissioned origin
      gate.
- [x] The budget reserved and paid without double spending; an overrun waits for an explicit
      increase; a launched mission needs no top-up (L88).
- [x] Cancellation before launch keeps equipment ownership and supplier obligations (L88).
- [ ] A flight progresses with no client; different distances give the quoted durations; a
      shutdown pauses it; fast stepping does not replace elapsed time. All on an injected host
      clock.
- [ ] Commissioning: eligible work counted, pauses for shutdown and faults, a restart after
      partial work, an unavailable origin gate delaying the opening.
- [ ] Flight and commissioning do not count time or installation inputs twice; the carrier's
      equipment is incorporated once, with no duplicate gate or reusable ship.
- [ ] Replay and recovery keep equipment, funding and progress, and apply the activation once.
      A crash round arrival, deployment or publication neither duplicates a gate nor shows a
      half-connected route. Journeys under way still arrive.
- [ ] Each pair connects only its own gates and cannot be switched to an unfunded destination.
- [x] Permits: both fees reserved and each charged once; price and ban changes before and after
      acceptance; a return after a long stay; another exit releasing the return fee; a reverse
      arrival minting no right; NPCs and players treated alike; restart at acceptance and at each
      crossing.
- [ ] Operating: physical return supplies reserved by the owner and never promised twice;
      shortage and closure refusing new entries but keeping old rights; outage and repair;
      dismantling blocked by outstanding obligations.
- [x] Rivals: the incumbent's ban neither blocks the rival's expedition nor changes the rival's
      policy, fees or ownership; existing journeys, gate obligations and concessions survive the
      added gates and a recovery (L11; concessions, which no gate touches, not exercised).
- [ ] Any engine seam provisioned for this has a consumer in Jettison that exercises it without
      Manifest's economy.

## Moongates (L35)

<a id="l35"></a>

A moongate works as a stargate does but joins the planets of one star system
([D-132](decision-ledger.md#d-132)), and one is hauled out to a planet with none ([D-169](decision-ledger.md#d-169)).
Built (2026-12-12); what was decided and built is in [L35](kanban/03-done/space/p3-ft-l35-moongates.md), and how
it works in [travel](travel.md#hauled-moongates).

The fixture systems' "moon gates" (`halcyon.yaml`, `vesper.yaml`) are not moongates: they are lane
ends that orbit a planet rather than the star.

## Station traffic lanes (L36, parked)

<a id="l36"></a>

The user parked this on 2026-11-22. It would have every departure, arrival and cruise between the
stations of one orbit share lanes, as roads and Freelancer's paired trade lanes do.

**Why it is parked.** The hosted fixture `fixture_traffic` (`source/test/FixtureTests.cpp`,
"Ships flown both ways between neighbouring stations of one orbit keep clear of each other")
measured the traffic of Phestos's orbit without lanes. Six starter ships flown both ways between Phestos
Highport and Vale, some sent in one step and some crossing at a station, came no nearer than 198 m
hull to hull, against steering's 20 m clearance. Leaving took 52 to 70 s and coming in 87 to 98 s.

Opposite flows do not share a line on an orbit. Each cruise aims where its target will be, and the
stations move about 15° an hour, so the two ways' courses an hour apart are 5,400 km apart. Ships
going the same way fly one line 6 to 70 m apart, separated by leaving seconds after one another; a
departure passes about 800 m from an arrival; a station's pads bound how many leave at once.

**When it is taken up.** When `fixture_traffic` fails, or traffic it does not cover needs it: a
station with more pads, larger hulls, a busier orbit.

**The design, settled with the user.** Every cruise from a station flies one of several lanes each
way, kept to the right of its way. Lanes are held as pads are, and run from gate to gate.
Departures leave above the orbit's plane and arrivals come in below it. The lanes come first, the
way in's corridor after. They are Manifest's `space`, on Jettison's
[slots](../../jettison/docs/transit.md#slots-and-gated-portals) and
[portals](../../jettison/docs/transit.md#portals).

## Gate refinements (L38)

<a id="l38"></a>

What a gate does not do yet ([gates](space.md#gates) is what it does):

- **A waiting ship is not placed.** A trader waits where its cruise left it, spread from the others
  only as arrivals are.
- **No command gives up a clearance.** A clearance ends only by lapsing or by its ship leaving the
  gate's frame.
- **No licence or standing check.** The clearance's check would take one when the game has
  factions (decided; perhaps as an input a script answers).
- **No shortcut jump.** All travel is through gates (decided 2026-11-14). The retired space sample's
  tools jumped a ship along a lane from anywhere, past the gate and its toll; Manifest has no such
  command, and any tool added later goes through a gate.

The presentation of space (a jump's cutscene, the destination's models held while they stream in,
a body's look as data, the station dressing, thruster glow and ports) is the graphical client's:
[L15](kanban/03-done/graphical-client/p3-ft-l15b-the-owners-screens.md), in the [kanban](kanban/README.md#the-graphical-client).

## Decisions

The settled choices are in
[decisions](decision-ledger.md#space-star-systems-lanes-gates-and-cruising): stargates
([D-017](decision-ledger.md#d-017)) and moongates ([D-132](decision-ledger.md#d-132)), with the
cruise limited by acceleration ([D-090](decision-ledger.md#d-090)) as the reason both are wanted.
How this plan came to be is in
[the 2026-11-15 planning record](history/planning-2026-11-15.md#stargate-lifecycle-and-competing-access-follow-up--2026-11-15).
