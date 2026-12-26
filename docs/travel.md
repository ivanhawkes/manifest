# Travel and fuel

A Manifest ship trades by flying its cargo from one [venue](glossary.md#venue) to another. The
`travel` module turns one player command, `Manifest.Travel.Travel`, into a whole journey: the ship
leaves its pad, flies out of the station's reach, cruises across the star system and docks at the
destination. On the way its drive burns two goods that the ship must buy and carry: reaction mass
and fusion pellets. How hard a journey burns is the player's choice. A hard burn arrives sooner and
costs more fuel; a gentle one saves fuel and takes longer. This document covers the journey, the
burn, the fuel and refuelling.

The engine does the flying. Jettison's docks clamp and release ships
([docks](../../jettison/docs/docks.md)), its steering flies a ship out of a station's reach, and
Manifest's `space` module cruises it ([cruising](space.md#cruising)). `travel` sequences those
parts and owns the rules a game adds: who may send a ship, what the journey costs and what it burns.

## Concepts

| Term | Meaning |
| --- | --- |
| Journey | A ship's trip to one venue (`World::Journey`, saved on the ship's entity): the venue, the leg it has reached, why it failed if it did, and the [step](glossary.md#step) it started. One journey at a time; a new one replaces an ended one. |
| Leg | How far a journey has got: `Departing`, `Clearing`, `Cruising`, `Arriving`, then `Arrived` or `Failed` (`World::Leg`). |
| Burn | The two choices a journey flies at: its thrust share and its acceleration. |
| Thrust share | The share of the cruise's time the engines thrust, half at each end, the ship [coasting](glossary.md#coast) between (`thrustBps`, 1 to 10,000 basis points). 100% thrusts to the midpoint, turns, and thrusts to a stop. |
| Acceleration | How hard the engines thrust, in thousandths of standard gravity (`accelerationMilliG`), from 0.1 g to the most the ship's [cruise profile](glossary.md#cruise-profile) sustains. |
| [Torch](glossary.md#torch) | The clean fusion drive every hull flies today: an exhaust of 10% of light speed, burning reaction mass and pellets. It may thrust anywhere outside a station's reach. |
| [Reaction mass](glossary.md#reaction-mass) | `ItemReactionMass`, purified water ice, the mass the torch throws out behind it. Cheap and made at every station. Held in the ship's tanks. |
| [Fusion pellets](glossary.md#fusion-pellets) | `ItemFusionPellets`, deuterium and helium-3, the torch's energy. Dear and refined at one station a planet, the others keeping a [reserve](#pellets-at-every-station) to sell ships, so a cargo worth carrying. Held in the drive's magazine. |
| Tanks and magazine | Fuel storage apart from the cargo hold (`World::Fuel`, in kilograms). The tanks hold the hull's `FuelCapacity` in tonnes; the magazine holds its `pelletMagazine` in kilograms. Provisioning fills both once. |
| Refuelling | A purchase of fuel at the venue a journey leaves, made automatically unless the ship's owner turns it off (`World::Refuel`, set by `Manifest.Company.SetRefuel`). |

A ship's speed and fuel do not depend on its hull's thrust stats. A game mode chooses how its
cruises are timed ([D-090](decision-ledger.md#d-090)):

- **A cruise profile.** The Manifest mode gives two in `data/game-mode/manifest.yaml`. A *manned*
  hull (one whose `occupants` is above 0 or left open) may boost at 2 g for at most 4 hours of the
  trip, 2 at each end, and sustain 1 g between. An *unmanned* hull holds 12 g throughout. Content
  gives each hull's drive the profile that fits it. Phestos to Briseis, about 396 million km, then takes
  days.
- **The power law.** Astralis gives no profile, so its drives keep the time-compressed cruise of
  `data/docks/drives/` ([D-088](decision-ledger.md#d-088)), a few minutes a cruise. A ship with no
  profile burns no fuel.

## How it works

### Putting ships in space

`Travel::Register` composes the world's movement. Its physical part, `AttachSpace`, attaches
Jettison's physics, the spatial index, steering and the docks, and Manifest's lanes and cruising, in
the order the step's table gives ([the step, in order](architecture.md#the-step-in-order)), and
defines the content's pad classes, dock hulls, station layouts and star systems in them. Then it
registers the `Travel` command and the `manifest.travel` system, which runs after the docks' and
the cruise's systems. `OpenStations` builds each venue's station to its layout on its body's rails
(`OpenStation`), once, in the initial state. A client flying on a server makes its predicted world
with `AttachSpace`, `OpenStation` and `Fleet::Embody` alone ([client: flying on a
server](client.md#flying-on-a-server)).

`Register` returns a `Fleet`, the world's handle on its ships in space:

- `FreePad` finds the pad of a venue's station that the docks would give an arriving ship of the
  hull (Jettison's `Docks::FreeBerth`): the smallest free one it fits, the lowest numbered of those.
  The starter gets a skiff pad.
- `Park` makes a new ship a dynamic body of its hull's mass, gives it its hull's cruise drive
  (`Embody`) and clamps it to the pad, docked. [Company provisioning](companies.md) parks every new ship this way.
- `Refuel` buys a ship's fuel as a journey leaves. `company` supplies the rule
  (`Fleet::SetRefueller`), since buying goes through the market and the company's warehouse.

Every engine command `travel` sends goes as the ship's company: a player
[controller](../../jettison/docs/glossary.md#controller) whose slot is the n of `Company<n>`
(`ControllerOf`). A company ID is never handed out twice, so a slot is never reused.

### Starting a journey

`Manifest.Travel.Travel` is a principal's command (version 2) with four fields:

| Field | Meaning | Default |
| --- | --- | --- |
| `shipId` | The ship to send, which the sender's company must own | |
| `venueId` | The venue to fly to | |
| `thrustBps` | The thrust share, in basis points, 1 to 10,000 | 10,000 (100%) |
| `accelerationMilliG` | The acceleration, in thousandths of g, at least 100 | 1,000 (1 g) |
| `override` | Light the drive within its radius ([the emergency override](#the-emergency-override)) | off |

The command checks everything before it writes, then pays, burns and starts the journey in the
step it runs in. This diagram shows the order.

```mermaid
flowchart TD
    A["Travel(ship, venue, thrust, g)"] --> B{"Ship, owner, venue, journey and burn valid?"}
    B -- no --> R1["Refused: nothing written"]
    B -- yes --> C{"Docking fee and arrears covered?"}
    C -- no --> R2["Refused: InsufficientFunds"]
    C -- yes --> D{"Drive has a cruise profile?"}
    D -- no --> P["Pay the fee and the arrears"]
    D -- yes --> E["Refuel at the venue it leaves, keeping back what it pays"]
    E --> F{"Tanks and magazine hold the leg's fuel?"}
    F -- no --> R3["Refused: InsufficientFuel (the refuel stays bought)"]
    F -- yes --> P
    P --> G["Take the leg's fuel; start the journey at Departing"]
```

The refusals, each a `Command::Result`:

| Result | When |
| --- | --- |
| `UnknownTarget` | The world has no such ship, or the venue has no station |
| `NotAuthorised` | The ship belongs to another principal's company, or the venue is a private one whose owner denies its company and it holds no booking there ([stations: private-port bookings](stations.md#private-port-bookings)), or a stargate pair on its way bars its company and it holds no return through that gate ([stargate pairs](#stargate-pairs)) |
| `Travelling` | The ship's journey is still under way |
| `AlreadyThere` | The ship is docked at that venue |
| `InService` | An oxygen tank exchange keeps the ship docked ([stations: exchange](stations.md#exchange)) |
| `InvalidQuantity` | A thrust of 0 or above 10,000, an acceleration below 0.1 g or above the ship's profile's sustained acceleration, or a venue account that cannot hold what it is paid |
| `InsufficientFunds` | The company's [account](glossary.md#account) lacks the destination's docking fee and the ship's [arrears](glossary.md#arrears) together |
| `InsufficientFuel` | The tanks or the magazine, after refuelling, hold less than the leg burns |
| `InsideRadius` | Its drive would still thrust within a sphere it keeps from once the course is settled |
| `NoCourse` | The settled course comes within a body however it is planned again |
| `NoPadFits` | No pad of the venue's station, display ones aside, takes the ship's hull (`Content::PadFits`), checked before any refuel |
| `Closed` | A stargate pair on its way is out of service ([stargate pairs](#stargate-pairs)) |
| `InsufficientStock` | A pair's owner's store lacks the crossing's supplies, and its return's ([stargate pairs](#stargate-pairs)) |

As the journey starts, the company pays the destination's docking fee for the ship's
[fee class](glossary.md#fee-class) to the destination venue's account, unless the ship holds a
[booking](glossary.md#booking) there, which takes its own as the ship docks. It pays any arrears to the
venue the ship is leaving, and the arrears are cleared ([stations](stations.md) owns fees and
arrears). The ship was weighed and its fuel paid for as it stood, so from then until its berth is
released every dockside command on it (loading, deliveries, freight, upgrades, a tank exchange) is
refused `Travelling` (`World::SettingOut`). A command of an earlier version than 3 is refused as one of no registered version is.

### The burn

`Travel::Profile` turns the burn into the motion profile the cruise flies, on the hull's own
profile:

- At the profile's sustained acceleration, the ship flies the profile itself, its boost kept. A
  manned hull at 1 g still boosts at 2 g for its 4 hours.
- Below it, the ship flies that acceleration throughout, with no boost.
- A thrust below 100% becomes the profile's `thrustShare`, and the ship coasts in the middle
  ([motion profiles](../../jettison/docs/transit.md#motion-profiles)).

Neither choice is ever entered or shown in seconds. A share means the same at any distance, which
seconds would not ([D-107](decision-ledger.md#d-107)). The journey writes the flown profile to the
ship's `Space::CruiseDrive`, so the cruise uses it.

A thrust share trades time for fuel. A share f reaches s = √(f / (2 − f)) of full thrust's top
speed. The fuel falls in proportion to s, and the cruise takes (1 + s²) / 2s times as long. At 50%,
s is about 0.58: about 58% of the fuel, for a cruise about 15% longer.

### The fuel a leg burns

`Travel::Burned` prices a leg as it is flown. As the journey starts, its cruise is settled from where
the ship is (`Space::SettleCruise`), and gives what its drive thrusts on the way
(`Space::SettledCruise::pushes`), in short stretches of an acceleration for some seconds:

- its motion profile's own thrust, from the speed the ship leaves with, its station's along the course, to
  the speed it arrives with;
- the drift's ([the velocities at its ends](space.md#cruising)), which carries the rest of those two
  velocities, all through the cruise, as it coasts too;
- what turns it round the course's bends, spread evenly over the curve each bend's points stand for.

They are added as one push, whose size is what the drive thrusts. What they ask past the acceleration
the profile holds there, it thrusts for longer at that acceleration. Each stretch changes the ship's
speed by its acceleration times its seconds. For each tonne aboard and each km/s of that change, it
burns, at the rates of the hull's drive class (`Manifest.Drive`, `data/ships/drives.yaml`):

- **reaction mass**, by the rocket equation to first order: 1,000 / `exhaustKms` kilograms, about
  0.033 kg at the torch's 29,979 km/s;
- **pellets**, the drive's `pelletItemId`, `pelletMilligramsPerTonneKms` milligrams (the torch's
  16.5), times a factor of 1 up to 1 g and the acceleration in g to the power `curveExponent` (2)
  above it. A drive with no `exhaustKms` burns no reaction mass, its pellets their own (the pulse
  drive's). A pellet item traded by the unit, rather than the kilogram, is burnt in whole units:
  the burn is rounded up to them, at the unit's kilograms from the item's density, pack factor and
  units a cubic metre (`Content::KilogramsPerUnit`; 100 kg a pulse unit).

A drive with a clearance crosses it on its thrusters at each end, and burns nothing there
([cruising](space.md#cruising)).

**One pricing.** The trip the travel screen quotes, the journey's admission, the settlement as it
clears and a gate's onward cruise all price the cruise so settled, and a policy's estimate prices the
same stretches of a cruise it does not settle (`Travel::Estimated`): solved to the second, round the
bodies its two ends orbit alone and with no keepout checked. So does a journey's quote for its cruises past
its first gate, with `kLaterFuelShare` (5%) on top. The fuel priced is what the cruise burns, integrated along the
course from where the ship is each moment, within 1%, and a pulse drive's within 1% and a unit
([D-203](decision-ledger.md#d-203)). The quote is that close to it between planets, where the minutes
a ship takes to clear are little of the way. Between two stations of one planet, whose places change by
then, what is settled as it clears is that close.

**The radius about populated bodies.** As a journey starts, travel works out what its drive keeps
from at each end (`Travel::ExclusionOf`): the end's body is the planet its station orbits. A drive
with a `bodyExclusionRadius` (the pulse drive's 100,000 km) keeps a sphere that far above each
end's populated planet and one of its `exclusionRadius` about each station orbiting it, and crosses
the ball holding them all, the most of the planet's sphere and each such station's farthest orbit
plus its radius, plus its station's own orbit: 192,000 km at each highport of the trading system. It
also keeps a sphere that far above every other populated body of the system: where its drive would
thrust within one, its course goes round it, and it may coast through it
([D-203](decision-ledger.md#d-203)). Any other drive keeps its `exclusionRadius` about each of those stations and crosses that radius
less a station's reach (the hauler's 998 km). The journey saves the fuel it paid
(`World::Journey::paid`). As it clears, its cruise is prepared once from where it has cleared to
(`Space::CruiseTravel::Prepare`), and the fuel of every drive with a profile is settled against that
course before the cruise starts, on the mass admission weighed, the difference in whole units: more is
burnt from what is aboard, its job's share with it, and less is returned. A ship told it had the fuel is
never refused for the minutes it took to clear: where its tanks are short of more, it flies on what is
in them ([D-203](decision-ledger.md#d-203)). Each total is rounded up to the gram. The pellets' curve makes a hard burn a decision, not a
default: at 2 g the pellets cost four times as much for each km/s
([D-108](decision-ledger.md#d-108)).

`Travel::TonnesAboard` weighs everything the ship carries as the leg starts:

| Part | Mass |
| --- | --- |
| Hull | Its `mass` in `data/ships/hulls.yaml` |
| Occupants and passengers | `fuel.occupantKilograms` each, with their effects |
| Fuel | The reaction mass and pellets in the tanks and magazine |
| Tanks | `fuel.tankTonnesPerTonne` tonnes for each tonne of reaction mass the tanks hold, full or not |
| Cargo | Each tote at its item's density and pack factor; an opened tote by the units left in it |

The fuel's mass counts at the start, not as it burns down. That first-order approximation is within
about 10% at the torch's largest speed changes.

The `travel` suite pins the arithmetic on the starter: 27 t with two totes of copper, 396 million
km from rest to rest at 1 g with no boost, burns about 3,549 kg of reaction mass and 1.76 kg of pellets. The starter's
tanks hold 4 t, so with its hold full of copper (about 177 t) it cannot fly that leg at full
thrust, and its policy picks a share its tanks reach.

### Quoting trips

`Travel::Trips` answers, for every open venue, what `Travel` would at a burn now, writing nothing: its result,
the fees, arrears and tolls paid as it starts, the fuel its tanks must hold, the lanes, the gates it would enter by in turn (`Trip::gates`) and the time. It
runs the command's own checks (`Reckon`, `BurnOf`), so a trip quoted Succeeded is one the command starts. The
one estimate is the refuelling a journey starts with: `Fleet::Refuelled` prices it on the asks resting at
the venue (`Trade::MakeBuyEstimator`) without buying. A snapshot carries trips only for a viewer that asks
(`Query::TripQuotes`), for the ship of its company it names, quoted again each second of the world's or when the ship or its company's credits change.
A command refused for its fuel has already bought what it could, which the client's travel screen avoids by
offering no *Go* there.

### Raiders

In a scenario with `raids` ([D-195](decision-ledger.md#d-195)), each cruise that ends may have met raiders
(`Travel::Raid`): drawn from the step and the ship, so a replay is raided alike. The chance is the tuning's
`raids.chanceBps`, raised with what the hold is worth at base prices, to `raids.mostChanceBps`. They take between
`raids.leastShareBps` and `raids.mostShareBps` of the totes, one at least, from each lot and freight contract in
proportion; never the ship, its tanks or its crew. An NPC's ship is raided as a player's is, and an approach by hand
is no cruise. `World::Journey::raided` says what went. A shipper is paid for its goods by the contract's bond.

A company sets when a ship's own cargo is insured (`Travel::SetInsurance`): never, on its next journey, or always. The
cover is bought as the ship leaves a venue: each lot at the venue's best ask, or its base price, for the whole journey.
The premium is what the insurer would expect to pay, loaded by `insurance.loadingBps` while its account
(`World::kInsurerId`) holds `insurance.reserve`, rising to `insurance.mostLoadingBps` as it empties. A company that
cannot pay it sets out uninsured. A raid adds `insurance.coverBps` of the value lost to the ship's claim, paid when
the company claims it (`Travel::ClaimInsurance`), or as the ship docks for one always insured, as far as the account goes,
the rest still owed.

An autopilot's estimate counts neither the risk nor the premium, and an NPC insures nothing.

### Customs

A station searches ships that dock with contraband aboard ([D-214](decision-ledger.md#d-214); `manifest/travel/Customs.h`).

- **Whose law.** The polity that operates the station, and the governors of the regions it serves (`World::LawsAt`). At
  a station with neither, nothing is contraband.
- **Contraband** is a good any of them bans, or a [licensed](companies.md#licences) one when none of them licenses the
  ship's company. A ban counts from the step after it is made for a ship that sets out then; one already on its
  way was not told of it. A licence is judged as the ship docks. What a company still owes a tender at that station is
  lawful: the government called for it. Pulse units spare in the hold count, those in the magazine do not.
- **Banning.** `SetBan{organisationId, itemId, banned}`, sent by the player directing the polity. Refused
  `NotBannable` for a licensed good, one a need is met by, passengers, oxygen, scrubber cartridges, reaction mass and
  pellets, so no ban starves a region or strands a ship. A scenario's organisation may ban goods from the start
  (`bans`): in the trading worlds the Delta Council bans furs, at Andvari, and the Steppe Assembly wellness products, at
  Noatun. A governor's bans are on the regions screen.
- **The search** is drawn from the step and the ship as it docks, as a [raid](#raiders) is, so a replay is searched
  alike. The chance is `customs.hullBps` (300) for each doubling of the hull's box past 32 cubic metres, and
  `customs.contrabandBps` (250) for each of the totes of contraband, to `customs.mostBps` (9,000):

| Hull | 3 totes | A full hold |
| --- | --- | --- |
| Compact, 43 m³ | 8% | 18% (32 totes) |
| Starter, 113 m³ | 11% | 26% (160) |
| Medium freighter, 120,000 m³ | 41% | 66% (4,000) |
| Pulse carrier, 1.2 million m³ | 53% | 90% (160,000) |

- **Caught**, the company loses all the contraband, which is destroyed, and is fined `customs.fineBps` (twice) of what it
  is worth at base prices, shared evenly among the regions the station serves. What it cannot pay is
  [owed](companies.md#fines-owed), and a polity the AI runs that it then owes revokes its licence. It is marked against
  its [social score](companies.md#the-social-score). It keeps the ship and the lawful cargo.
- **Freight** that is contraband is taken with the carrier's own, and the carrier fined and marked for it. The contract
  counts it as raiders' takings, so the shipper is paid from the bond.
- **Never searched:** a ship with no contraband, which is neither drawn for nor delayed, and one a tug brings in.
- **Told.** Each quoted trip has the contraband aboard there, the chance and the fine, and the goods banned there
  (`Trip::customs`). `World::Journey::customs` says what happened as it docked.

A [standing policy](policies.md#choosing-a-trade), a player's or an NPC's, never carries contraband. What a ban does to
the price is in [economy](economy.md#banned-goods).

### Rescues

A ship off its pad whose own oxygen or scrubbing is all spent is rescued ([D-209](decision-ledger.md#d-209),
`manifest.rescue`): a tug tows it to the nearest station, and its company pays a large fee and keeps the ship and
its cargo. The travel screen warns under five days of air and beside each trip the ship's air would not last.

- **Where to.** The nearest station now, in the ship's star system, with a pad its hull fits and that admits its
  company, so a private port that denies it is passed over. With none in the system it is the one the fewest
  gates away. Where every pad is taken it waits in the queue as any ship does. A ship already waiting for a pad
  is seen on to it.
- **When.** In the step after the last of either is drawn; a ship on a lane as it comes out, and one the docks are
  still lifting once it is clear. The fast-forward wakes for that step.
- **The tow** is a journey (`World::Journey`, its `rescueFee` above 0) that the engine flies, saves and
  passes over as any other: at `rescue.accelerationMilliG`, a quarter of a g with no boost, about twice as long
  as flying there; on the tug's fuel, its tolls and its docking paid by the tug, and left alone by raiders. The journey it was on
  ends, what that paid stays paid, and a protected return it held out of a system it is towed from is given
  back. Its cargo and freight stay aboard, their deadlines running, and a booking stays open until its own
  windows close it. Its pilot's helm is given up, and neither helm nor journey is given until it docks; a standing
  job then goes on from there.
- **The fee**, charged as it docks: `rescue.dockingFees` (50) of the docking fee its fee class is authored, whatever
  the station posts: 5,000 credits for the starter. It goes evenly to the regions on the station's planet, or to the
  station where there are none. What the company cannot pay it owes them as it does
  [a fine](companies.md#fines-owed); no ship is held for it, and no licence is revoked.
- **What it leaves**, for that fee: `rescue.airDays` (10) of oxygen and scrubbing, as far as the hull holds them, so
  the ship can fly on to a station that sells more.

It is no cheap ferry: a ship that sets out with no air is towed back to the planet it left, its fare spent. A tow
that fails on the way, as at a port that has come to deny the company, is begun again to the next nearest, for the one fee.

### Fuel brought to a ship

A docked ship with less than `rescue.fuelShare` (a quarter) of its magazine may have fuel brought to it
([D-224](decision-ledger.md#d-224), `Travel::CallFuel`), whatever the station sells and whoever runs it. Its magazine
and its tanks are filled to that share at once, with no tow and no wait.

- **The cost** (`Travel::FuelCallOf`) is a [rescue's fee](#rescues) and the fuel at its base price: 9,000 credits for a
  starter with nothing left, the pellets coming to over twice a tote's price at the dearest station. So it is a way out and
  no way to fly; the `travel` suite holds every hull's to that.
- **Who is paid, and debt.** As a rescue's, but that the company keeps the 100 credits (its class's docking fee) without
  which it could not leave. The rest is owed as [a fine](companies.md#fines-owed), paid first from whatever its account
  holds each hour, at interest. A company that owes may call again, or its ship would be stuck: each call is owed whole.
- **In the game.** The travel screen offers it with its price, the console as `refuel <ship> call`, and a ship on a standing
  policy calls when it is [stranded](policies.md#blocked-jobs-and-retries). Raised as the activity `fuel-call`.
- **Refused** `NotDocked` off a pad and `CapacityExceeded` for a magazine a quarter full.

A ship flown by hand burns no fuel ([flying by hand](#flying-by-hand)), so one out of pellets away from any dock can still be
landed on any station its pilot can reach, and call there. One left out there is rescued when its air is spent, and calls where
the tug leaves it.

A trip that would land a ship under that quarter at a station whose latest report shows none of its pellets on sale is marked
so on the travel screen and the galaxy panel (`Trip::left`). It is never refused.

### Passengers

In a scenario with `passengers`, the trading worlds, stations list parties of people who want a ride and pay for it
([D-218](decision-ledger.md#d-218); `manifest/travel/Passengers.h`, `manifest.passengers`). They are not cargo: not sold,
stored, shipped as [freight](trading.md#freight-contracts) or searched for by [customs](#customs), and raiders leave them.
`ItemPassengers`, the good, is another thing.

- **Who waits.** At each hour's end a station with none waiting lists a party, and one with fewer than
  `passengers.mostWaiting` (4) has one chance in `hoursBetween` (12) of another. A party is one to six people, as `sizes`
  weighs them, from one of the regions the station serves, drawn from the step and the station, so a replay lists the same.
  They want an open station about the same planet, elsewhere in the star system or past a gate, 3 to 8 to 1 where there
  are all three. They give up after `waitHours` (48).
- **The fare** is for each person `farePerPerson` (250) and `farePerHour` (4) for each hour of the way at 1 g, lanes
  included, whoever flies it: some 250 about
  a planet and 700 between two. It is taken from their region's household account as they are listed, held with them, and paid
  or given back whole, so no credit is made or lost. A region of whose account it is more than `householdBps` (half a
  percent) sends nobody. No region's population changes: they are visitors.
- **Taking them.** `Board{partyId, shipId}`, by the owner of a ship docked there: the first has them, with no bids. Each
  takes four totes of the hold, weighs what an occupant does and breathes as one.
- **There,** they leave as the ship docks and pay its company, with nobody at the controls. After `due` (a day and twice
  the way past the hour they would have given up) the fare falls evenly to nothing over `lateHours` (48).
- **Not brought.** `PutOff{partyId, shipId}` puts them off where the ship is docked. Those whose fare has run out leave at
  the next station it is at. Neither pays, and it is marked against the company's
  [social score](companies.md#the-social-score), unless the station they wanted is gone or will not have the ship. One
  brought in time earns a mark, one brought late none.
- **What else may happen.** A [rescue](#rescues) leaves them aboard, late as the tow makes them, and leaves air for them
  too. A ship with passengers is not sold (`Encumbered`), nor set to a [standing policy](policies.md), and one on a policy
  takes none (`OnPolicy`). A retired player's ship carries on, and they leave where they were going or when their fare
  runs out. Nobody dies.

`Board` is refused, in this order, writing nothing:

| Result | When |
| --- | --- |
| `UnknownTarget`, `NotAuthorised` | No such ship or party, or another company's ship |
| `NotDocked`, `Travelling` | It is off its pad, or sets out in this step |
| `Closed`, `WrongVenue` | They have gone, with another or having given up; or they wait at another station |
| `OnPolicy` | Its standing policy is on |
| the [trip's own](#quoting-trips) | The ship cannot go there at all; one short of fuel or credits for it now may still take them |
| `CapacityExceeded` | The hold has no room for four totes each |
| `InsufficientAir` | At its fastest, its air would not last everyone there and `airSpareDays` (1) more; a hull that carries no one takes none. Judged by this party's way alone: the travel screen warns where the air would not last those already aboard |

### Gate fares

A journey pays the toll of every gate it enters as it starts ([D-130](decision-ledger.md#d-130)). Each toll is
the lane's, times the [fare scale](glossary.md#fare-scale) of the gate the ship enters by
(`World::GateFare::scaleBps`), rounded down to a credit. `Travel::Plan` applies it, so a journey and a policy's
estimate (`Policy::EstimateRoute`) use one figure. A gate a company owns (`World::GateFare::companyId`) pays its
tolls to that company, less `gateFares.tollTaxBps` (2,000, a fifth) to the treasuries of the planet's regions
([D-143](decision-ledger.md#d-143)). Any other gate's tolls all go to those treasuries.

- **A gate of either kind starts at 10,000 basis points,** a scale of 1. Each of a pair has its own.
- **Its operator is its planet's `gateOperatorId`,** the organisation running the planet's main station. Iphis
  and Zelia have no station, so no one operates their gates. A player who founds a homeworld in a region that
  station serves takes the planet's gates over, their polity the operator and their company the owner: in the `stargates`
  world, Phestos's, by founding in the Highlands (the user's, 2026-12-09).
- **`Manifest.Travel.SetFareScale`** (`Travel::SetFareScale{gateId, scaleBps}`), sent by the player directing the
  operator, sets it for the journeys that start after it. No one else can, so an AI-run gate stays at 1. A
  [stargate pair](#stargate-pairs)'s gates have no operator: the player directing the company that owns them sets
  theirs.

| Result | When |
| --- | --- |
| `UnknownTarget` | The world has no such gate |
| `NotAuthorised` | The sender does not direct the gate's operator, or it has none |
| `InvalidQuantity` | Below `gateFares.minBps` (1,000, a scale of 0.1) |
| `RateTooHigh` | Above `stargateMaxBps` (30,000) or `moongateMaxBps` (100,000), by the gate's kind |

Every player sees every gate's fare in their snapshot (`Query::Snapshot::gates`). `observe` prints them, and the
console's `fare Ada GatePhestosKeleos 15000` sets one. A load refuses a scale that is not above 0.

### Stargate pairs

A stargate pair an expedition opens ([space plan: settled rules](space-plan.md#settled-rules-l09),
[L10](kanban/03-done/space/p2-ft-l10-a-fixed-gate-pair.md), [D-165](decision-ledger.md#d-165)) is crossed as a
lane's gates are. In the `stargates` world it reaches Pylos, which no lane does: from Ariadne's gate site to
Penelope's, 4 light years, a toll of 440 credits and 1,440 seconds of transit.

- **Its route.** `Travel::Plan` takes a route over the lanes and the pairs open (`Content::RouteOver`), planned
  again from the world while any pair is open, at the crossings content's routes are planned by. Given the ship,
  it goes round a pair that refuses it (out of service, or barring its company where it holds no return through
  it), as a journey and an NPC trader do; a journey is refused as the first such pair refuses it only where no
  other way leads ([L11](kanban/03-done/space/p2-ft-l11-rival-connections.md), [D-166](decision-ledger.md#d-166)).
- **A journey keeps its route.** A journey saves the gates its route enters by as it is admitted
  (`World::Journey::route`) and is planned again at each system over their lanes and links alone, so a pair
  opened, barred or taken out of service since neither turns it aside nor carries it through one it has not
  paid; one under way through a pair out of service waits at its gate, as before.
- **Rival pairs.** Anyone may fund a pair into a system another pair reaches already, without its owner's leave:
  `Manifest.Company.FundExpedition` with no target jump point flies to a gate site of the expedition's own,
  `Gate<expedition ID>`, which its carrier makes as it arrives, round the planet of the system's first jump point
  at its height, a golden angle (about 137.5 degrees) further round for each site the system has with it
  ([space: gate sites](space.md#gate-sites-added-while-the-world-runs)). It is commissioned and opens as any pair
  does, with its own gates, owner, fares, store, bans and returns; another pair's ban, outage and returns are its
  own. In the `stargates` world, one from Zelia's gate site in Undina, built from Miklagardr, reaches Pylos 9.3
  light years away, at 2 totes a crossing.
- **Its fares.** Opening a pair gives both its gates a `World::GateFare` at a scale of 1, owned by the sponsor's
  company and operated by no organisation, so the player directing that company scales them. The toll in is
  paid to it, less the regions' tax, as any company's gate's is. A government's pair
  ([L88](kanban/03-done/space/p2-ft-l88-expedition-sponsors-and-deadlines.md), [D-168](decision-ledger.md#d-168))
  is public: its gates are operated by its region's governor, as a lane's are, so the player directing that
  government scales them and its tolls go to the regions below, never to its director's company.
- **Its supplies.** Each crossing takes `expeditions.crossing` from the owner's stock at the pair's origin venue:
  a tote of deuterium pellets for each 5 light years of the pair, rounded up, at least one. Both gates draw on that
  one store, which the owner stocks as cargo. A store short of what a journey needs refuses it
  `InsufficientStock`. A government, which has no ships, keeps its pair's store in the pair's own `World::Stock`
  and tenders for it ([governance: an expedition's tenders](governance.md#an-expeditions-tenders)).
- **The protected return.** A journey that ends beyond the pair holds the return's fare, at the far gate's fare
  now, and its supplies, both saved on the pair by ship (`World::PairReturn`). The ship's first journey out of
  that system uses it: back through the same gate at the fare held, whatever the fare or a ban then, with
  nothing more charged or taken. Leaving another way gives the fare and the supplies back. A return buys none.
- **Bans.** `Manifest.Company.SetPairBans` (`{expeditionId, banned}`), from the player directing the sponsor,
  bars companies from both gates: a journey across the pair is refused `NotAuthorised` unless the ship holds a
  return through that gate, or goes round it where another way leads, as an NPC trader's route does.
- **Outages.** `Manifest.Company.SetPairOutage` (`{expeditionId, hours}`), from the same player, takes a
  launched pair out of service for so many running hours, or back at once for 0, on the running clock, so
  stopping the server pauses it. While it lasts a journey across the pair is refused `Closed`, and one already
  under way waits at the gate, or in its ring if it was flying in, keeping every fare, return and supply, and
  crosses as it ends. A pair
  commissioned during one is `Blocked`, and opens with the observation that ends it.

The console's `expedition ban <principal> <expedition> [company]...` and `expedition outage <principal>
<expedition> <hours>` send them, and `expedition state` shows each pair's bans, outage and returns.

### Hauled moongates

A planet with no moongate gets one hauled out ([L35](kanban/03-done/space/p3-ft-l35-moongates.md),
[D-169](decision-ledger.md#d-169)): `Manifest.Company.HaulMoongate` (`{shipId, planetId, partnerPlanetId}`), from the
player owning a ship docked at a venue of the planets' system, joins the planet to a partner that has one. The ship's
hold gives up the kit (`moongates.inputs`) and its company pays `moongates.services`; the pair is made in the same
step, as an expedition's is opened: two gate sites (`Gates::AddSite`), `Moongate<planet><partner>` over each planet
60 km past its last gate, and one `Jettison::Transit::Join` between them whose seconds are the planets' usual passage
(the farther one's distance from the star, as content gives the galaxy's moongates). Each gate has a
`World::GateFare` of the moongates' kind at a scale of 1, owned by the ship's company and operated by none, so its
principal sets it as a [stargate pair](#stargate-pairs)'s owner does, and its tolls come to the company less the
regions' tax. A ship enters it, and a journey is charged for it, as for a lane within a system: by the metres between
its ends then (`Space::PassageOf`). Nothing new is saved: the sites, the link and the fares are already.

| Result | When |
| --- | --- |
| `UnknownTarget` | No such ship, planet or partner in the system, a scenario with no moongates, or a partner with none |
| `NotAuthorised` | The ship is not the sender's |
| `NotDocked` | The ship is in flight |
| `InvalidQuantity` | The planet and its partner are one |
| `SiteTaken` | The planet has a moongate already, or a gate stands in the name its own would take |
| `InsufficientFunds`, `InsufficientStock` | The company is short of the services, or the hold of the kit |

The console's `haul [principal] <ship> <planet> <partner planet>` sends it. A route weighs seconds alone, so a gate to
the farthest planet is taken only where the ways round it are longer.

### The emergency override

`Manifest.Travel.Travel` version 3 adds `override`. With it, a drive with an `override` record in
`data/ships/drives.yaml` (the pulse drive's) lights within its radius: no crossing at either end,
`Space::ClearOf` still flying the ship out of the station's 2 km reach first. A drive with none is
refused `InvalidQuantity`. As the journey starts, for each sphere the drive keeps from
(`Travel::ExclusionOf`) that either end lies in:

- **The fine**: the record's `fineCredits` (2,800), whatever the ship, shared by the spheres: a station's
  sphere's to its venue's account, a planet's evenly to the public accounts of the regions on it, the
  remainder to the first by ID, each region's part as its governor fines
  ([a governor's fines](#a-governors-fines)).
- **A fine is a price** ([D-140](decision-ledger.md#d-140)). A company that can pay it pays it with the docking
  fee, refuelling keeping it back, and keeps its licences. One that cannot flies all the same: it pays what it
  has left after the docking fee, the arrears and the tolls, and owes the rest
  ([fines owed](companies.md#fines-owed)).
- **Dearer where people are sick** ([D-136](decision-ledger.md#d-136)): each sphere's share, a station's by its
  planet, rises as the health of the planet's sickest region falls, before this override's harm: 1.25 times
  below 80, 1.5 below 60, 2 below 40 and 2.5 below 20 (`healthFines` in `data/tuning/balance.yaml`).
- **The harm**: each region on a planet struck loses the record's `health` (2.5) and `happiness`
  (5), held at 0, and recovers as the economy's condition does.
- **What it does not light within**: a populated body that neither end lies in the sphere of. It is
  fined nothing for one, so its course goes round it under thrust as any other's does
  ([D-203](decision-ledger.md#d-203)).
- **Revocation**: each polity the AI runs that the company now owes revokes its licence
  (`Fleet::SetRevoker`, which `company` sets to `Company::Revoke`).

A standing policy overrides where that earns more ([policies](policies.md#crossing-or-overriding)).

#### A governor's fines

A region a player governs sets what it fines an override ([D-154](decision-ledger.md#d-154)); an AI-run region
keeps the tuning's.

- **`Manifest.Travel.SetFines`** (`Travel::SetFines{regionId, overrideBps}`), sent by the player directing the
  region's governor, sets its fine in basis points of the tuning's own: 10,000 is the tuning's, the default every
  region starts at and what *Reset to defaults* and `fines <region> 10000` put back. It scales that region's part
  of a planet sphere's fine alone (a fifth of 200 on a five-region planet), after the planet's health has; a
  station's sphere, owed to its venue, is the venue operator's and not scaled. The rate is kept on the region in
  `World::Fines`, which a region has only once its governor has set or forgiven something.
- **Bounds.** From 0, a fine set down to nothing, to `fines.overrideMaxBps` in `balance.yaml` (30,000, three
  times the tuning's), a hard cap that no governor can pass. As often as the governor likes, as a wage tax is.
  A change applies to the overrides that start after it: a fine already made or owed is in credits and stays so.
- **`Manifest.Travel.Forgive`** (`Travel::Forgive{regionId, companyId}`), from the same player, forgives the
  whole of what the company owes the region ([fines owed](companies.md#fines-owed)), at any time, so a governor can
  let their own ships and their allies' off while fining everyone else. It is kept on the region (`World::Fines::pardons`,
  the last 32: who, how many credits, at what step), shown to every player in `Query::RegionView::pardons` and
  raised as the activity `fine-forgiven`. The licence a debt barred is not granted again by it: the polity
  grants it (`SetLicence`).

| Result | When |
| --- | --- |
| `UnknownTarget` | No such region; for `Forgive`, a company that owes the region nothing or is not there |
| `NotAuthorised` | The sender does not direct the region's governor, or it is ungoverned or the AI's |
| `InvalidQuantity` | A fine below 0 |
| `RateTooHigh` | A fine above `fines.overrideMaxBps` |

Every player sees every region's rate (`overrideFineBps`) and its forgiven fines; its governor and the host also
see what each company owes it (`owed`). The console's `fines Ada RegionPhestosVale 5000` and `forgive Ada
RegionPhestosVale Company1` send them. A load refuses a fine below 0, a pardon of nothing, a region's fines on
no region and a pardon of a company the world does not hold.

The journey records `override` and its `fine`, shown in the ship's view. The fixture's pulse carrier
overriding from Phestos's yards to Briseis's lies in seven spheres at each end, the yards', the planet's and
five highports', and is fined 200 credits for each, 2,800 in all.

### Refuelling

A ship whose drive has a profile refuels before the fuel check, at the venue it leaves, unless its
owner has turned refuelling off. `company` registers the rule (`Refuelled` in
`source/game/company/src/Company.cpp`). It spends only what the company's account holds beyond
the docking fee and arrears the journey still pays:

1. It buys, at the venue's asks through its [book](glossary.md#book), the whole totes of reaction
   mass the tanks have room for (112.5 kg a tote), straight into the tanks.
2. It buys the totes of pellets that fit the magazine whole, less the pellets already in the hold, as far as
   the hold has room for them, where the venue offers them. With less than `fuel.magazineFillShare` (a half) of
   the magazine's fill in it and the hold, it buys as many as fill it, opening the last for what is left
   (`Company::PelletTotes`). So the starter, whose 12.5 kg magazine is one tote, some 6,500 credits where they are refined, buys one
   only once it is half empty, some 200 trips; the medium freighter's 100 kg of deuterium takes up to eight.
3. It fills the magazine from the pellets in the hold, opening a tote at a time. A pellet item
   traded by the unit, as pulse units are, goes in by whole units of its kilograms.

Pellets stay a cargo: a ship can carry totes of them to sell, and the magazine draws on the hold
only as it needs. What a refuel buys stays bought even when the journey is then refused for its
fuel. With refuelling off, nothing refuels the ship.

#### Pellets at every station

One station a planet refines fusion pellets, 8 kg a day with eight totes on its shelf. Every other station with a market
keeps a reserve of two totes ([D-224](decision-ledger.md#d-224)): the first sells at some 14,100 credits and the last at
26,200, against 6,500 at a refinery, so a ship can always refuel and is better off having done so sooner. A station
that has sold one bids for another, at some 12,750 credits for one missing and 23,700 for a tote on a bare shelf. That
standing bid is its offer to whoever brings some, a trader on a policy or a player, whom the market screen's
[*Fuel wanted*](client.md#screens) tells of it. No tender is called.

A reserve is a market row of no region (`{itemId: ItemFusionPellets, production: 0, demand: 0.5, stock: 2}`), as a region's
households would buy one of theirs. In `stargates` its scale makes the reserves ten totes and the refineries' shelves forty.

### Flying the journey

Each step, `manifest.travel` moves every journey under way one transition on, in entity order. It
reads the engine's state as the step's movement left it and applies the next engine command. The
engine acts on that command from the next step. This diagram shows the legs and the failures.

```mermaid
stateDiagram-v2
    [*] --> Departing: Travel command, docks holding the ship
    [*] --> Clearing: Travel command, ship free
    Departing --> Clearing: pad let go
    Departing --> Failed: DepartureRefused or DepartureStalled
    Clearing --> Clearing: flying out of a station's reach
    Clearing --> Cruising: cruise accepted
    Clearing --> Arriving: already near the destination
    Clearing --> Failed: CruiseRefused, PadRefused or Denied
    Cruising --> Arriving: cruise over, pad granted
    Cruising --> Failed: PadRefused or Denied
    Arriving --> Arrived: docked
    Arriving --> Failed: PadLost or QueueTimeout
    Arrived --> [*]
    Failed --> [*]
```

| Leg | What `manifest.travel` does |
| --- | --- |
| `Departing` | The first leg of a ship the docks hold or wait for; a ship free of them starts `Clearing`. Sends `Dock::ReleaseBerth`. Once the pad lets go it clears `Ship::dockedAt`; once the docks have let the ship leave, the leg is `Clearing`. A pad that will not release fails `DepartureRefused`, the ship still docked. One the docks let go short of its way out, held back for half a minute, which the docks record as Jettison's `Dock::LetGo` on the ship, fails `DepartureStalled` where it is, for its [standing policy](policies.md) or its player to fly on. |
| `Clearing` | A ship within any station's reach gets a flight out from `Space::ClearOf`, through steering. Beyond reach it prepares the cruise to the venue (`Space::CruiseTravel::Prepare`), settles a crossing drive's fuel against that course, then starts it (`Launch`); `CruiseRefused` if either is refused, a refused cruise raising `Space::CruiseRefused`. A ship already near the destination asks for a pad at once. |
| `Cruising` | Waits for the cruise to end, then sends `Dock::RequestBerth`. A ship granted a pad or a place in the queue moves to `Arriving`; one with no pad its hull fits fails `PadRefused`, and one a private venue's owner denies, with no booking there, `Denied`. A booked ship asking in its arrival window begins its visit, so the docks admit it and its owner's queue ranks it; past the window its booking closes `Missed` first ([stations: private-port bookings](stations.md#private-port-bookings)). |
| `Transiting` | At a stargate on the way to another system: asks it for clearance (`Space::RequestTransit`), waits its turn, and once cleared flies into the ring, which sends the ship along the lane. Out at the far gate it burns the next cruise's fuel and is `Clearing` again, for the next gate or the venue. A gate that will not clear it, or no way on, fails `GateRefused`. |
| `Arriving` | Waits in the queue or as the station flies it in. On `Docked` it sets `Ship::dockedAt` to the venue and the journey is `Arrived`, a booking's docking fee taken. A pad or queue place lost first fails `PadLost`. A booked ship still queued past its booking's queue window gives its place up and fails `QueueTimeout`, never waiting on. |

A failed journey leaves its ship where it is, cargo aboard. Load and unload need the ship docked at
the venue, so a ship in transit or queued cannot trade. The player sends a new `Travel` to try
again.

The journey is the only saved record of the trip. The engine commands it sends are derived, not
recorded as requests, so a replay or a restored save sends them again from the same state and
nothing twice. The system tells the scheduler when it next has work: the step before a cruise
arrives, never while a ship waits on the docks, and the next step otherwise. So a
[fast-forward](glossary.md#fast-forward) passes over a days-long cruise as
[quiet steps](glossary.md#quiet-step).

A ship's job also records the fuel its journeys burn while its lot is aboard
(`World::Job::reactionMassKilograms`, `pelletKilograms`). Its [standing policy](policies.md)
charges that fuel to the lot when the ship docks, at the company's last prices, and chooses each
trade's burn ([D-107](decision-ledger.md#d-107)).

### Flying by hand

A company's player can take its ship's helm and fly it themselves
([D-155](decision-ledger.md#d-155), [L81](kanban/03-done/graphical-client/p0-ft-l81-piloting-a-ship-by-hand.md)).
`Register` attaches Jettison's helm (`Ai::Helm::Attach`), and four principal's commands (version 1)
hand the ship over:

| Command | What it does |
| --- | --- |
| `Manifest.Travel.Helm` | Takes the ship's helm for its company's controller, or leaves it. Taken docked, in space with no journey under way, or `Arriving`, the berth kept and the landing the pilot's; refused `Travelling` while a journey is `Departing`, `Clearing`, `Cruising` or `Transiting`. A company holds one helm at a time. |
| `Manifest.Travel.Fly` | The pilot's controls until the next: six demands in 127ths (-128 read as -127, so no value out of range or not a number crosses the wire), flight assist, and the venue whose station the ship's velocity is taken against, by ID, since an entity differs between worlds. Sent as `Physics::SetFlightControls`; refused from a company not at the helm. |
| `Manifest.Travel.Undock` | Pays the ship's arrears to the venue, as `Travel` does, then `Dock::ReleaseBerth` with `fly` false: the docks lift it clear of its pad and leave it to its pilot ([docks: leaving](../../jettison/docs/docks.md#leaving)). Refused `NotDocked` for a ship not docked. |
| `Manifest.Travel.Gear` | Puts the ship's [landing gear](#landing-gear) out or draws it up. Refused `NotAuthorised` from a company not at the helm and for a docked ship, `UnknownTarget` for a ship with no gear. |

`Travel` to a venue whose station is within the ship's reach (where a cruise would bring it) is an
approach with no cruise and no fuel, the docking fee paid, whether or not the helm is held. From the
helm it is an approach by hand: the pad asked for with `fly` false, so the docks clamp the ship once
its pilot sets it down within the clamp's limits with its landing gear out. With the helm left, the docks fly it in.
To anywhere further, `Clearing` leaves the helm and the journey is flown as any other.

A helm is held on a lease, `World::HelmLease` on the ship: `manifest.helm`, after
`manifest.travel`, leaves it `kHelmLeaseSeconds` of simulated time after the take or the
last `Fly`, which the client sends at least once a second. A dropped pilot's ship then holds station,
its controls let go, and is its [standing policy](policies.md)'s again; the policy passes over a ship
whose helm is held. Left while the ship holds or waits for a berth, the docks fly it in. The lease is
saved and runs on simulated steps, so a replay leaves the helm in the same step, and the system's
quiet is the lease's end, so a fast-forward wakes for it. The client's own fast-forward passes
nothing while its player holds a helm ([client](client.md#the-model)).

A helm taken or left on the way in hands the approach to the pilot and back with `Dock::FlyApproach`, the
ship keeping its berth.

#### Landing gear

The starter, the long-haul trader and the medium freighter land on legs that are drawn up in flight
([D-221](decision-ledger.md#d-221), [L130](kanban/03-done/space/p1-ft-l130-landing-gear-on-our-ships.md)), in 2.5, 4
and 6 seconds. A hull's gear is content, `data/docks/gear/<hull>.yaml`: one of Jettison's
[moving parts](../../jettison/docs/physics.md#a-vehicles-moving-parts), named `gear`, with its feet.
`scripts/make-ship-models.py` writes it with the model, whose clip `gear` shows it. A hull with no such file, the pulse
carrier's, has no gear and docks as it is.

- **What the ship stands on.** The feet are of its body only while the gear is locked out. With it up, or on its way, the
  ship lies on its belly, whose box is the hull's without the feet (`Content::HullWithoutGear`).
- **Who works it.** The pilot, of a ship flown by hand, from the undocking until it is docked. The docks, of every other
  ship, auto-docking included: `manifest.gear` puts it out as the ship starts down to its berth, and draws it up once
  the ship is clear. A new ship is parked with it out, and one docked has it out.
- **The clamps take no ship whose gear is not locked out** (`Travel::GearOut`, the docks' own
  [rule](../../jettison/docs/docks.md)). A ship brought down with it up lies on its pad, undocked, until its pilot lifts
  off a little and puts the gear out. That costs nothing but a [hard contact](#hard-contacts)'s bill.

The gear's place is saved, part way or not.

#### Hard contacts

A hull that meets anything too hard is billed for its repair ([D-156](decision-ledger.md#d-156)), whoever
is at the helm. `manifest.damage`, after `physics` and `manifest.travel` and before `manifest.berths`, which reads the
arrears it adds to, reads `PhysicsWorld::Contacts()`
for the step: each contact that began, was not a sensor's and closed at `damage.safeSpeed` (2 m/s) or more
bills each ship in it, its own hull, `damage.creditsPerTonneSpeedSquared` (50) credits for each tonne of
`mass` and each square metre a second its closing speed is past the safe one: 9,000 at 5 m/s and 64,000 at
10 for the starter's 20 tonnes, whose docking fee is 100. A landing under 2 m/s costs nothing.

- **Each owner pays their own hull.** Two ships that meet are each billed their own, at the one closing
  speed; no one is liable for ramming another, and a ship that meets a station, a gate or a body is billed
  alone. An NPC's ship is billed as a player's.
- **The bill is `World::Damage`,** added to as contacts begin and saved. A ship not docked holds it; a
  ship docked has it at once, and one that docks has it as `manifest.travel` clamps it. It then becomes
  `World::Arrears` at that venue, added to what the ship already owes, beginning them if it owed none: held
  until paid (`Travel` and `Undock` take it with the berth debt, refused `InsufficientFunds` for less), growing
  by the venue's daily interest, and seized for after `charges.seizureGraceDays`
  ([stations: arrears and seizure](stations.md#arrears-and-seizure)).
- **Its company is told.** `World::HardContact` holds a ship's last one, contacts within three seconds of each other
  (`kOneContactSeconds`) being one, with the fastest's speed and the repairs of them all. It is not state: no save or
  hash has it. The company's own snapshot carries it, with the bill and the arrears
  ([client: the model](client.md#the-model)).
- **Damage changes nothing else:** the ship flies as before and is never wrecked.
- **Whole credits, deterministically.** The closing speed, a float from physics, is taken to the nearest
  millimetre a second, the one conversion; the rest is integer arithmetic held in 128 bits, a bill past the
  credits' range the most they hold. A load refuses a bill that is not above 0.

## Using it

From the console ([the console](console.md)), a journey at 50% thrust and 0.5 g. The thrust is a
whole percent and the acceleration is in tenths of g. Both are optional, at 100 and 1 by default.
Connected to a server, the principal is left out.

```
travel Ada Ship1 VenueBreidablik 50 0.5
step 2m
observe Ada
```

The snapshot shows the ship's journey as it goes, for example
`Ship1 'Ada Co 1' HullLoneTraderStarter, undocked, Cruising to VenueBreidablik`
(`source/tools/console/tests/ManifestConsoleTests.cpp`). Refuelling is on until the console's
`refuel <principal> <ship> off` turns it off.

In C++, a test sends the command through the request ledger as a player would
(`source/game/travel/tests/TravelTests.cpp`):

```cpp
// Ada's Ship1 to Briseis's highport at 50% thrust and 1 g.
hosted.Run(
    kAda, Travel::kTravel, Travel::kVersion,
    Travel::Travel{"Ship1", "VenueBreidablik", 5000, 1000});

// Turning refuelling off for the ship.
hosted.Run(kAda, Company::kSetRefuel, Company::kVersion, Company::SetRefuel{"Ship1", false});
```

Each drive's rates are its record in `data/ships/drives.yaml`, which a hull names by `driveId`:

```yaml
  - drive:
      driveId: DriveTorch
      exhaustKms: 29979
      pelletItemId: ItemFusionPellets
      pelletMilligramsPerTonneKms: 16.5
      curveExponent: 2
      exclusionRadius: 2000
```

What every drive shares is tuning, in `data/tuning/balance.yaml`:

```yaml
fuel:
  tankTonnesPerTonne: 0.25
  occupantKilograms: 100
  reactionMassItemId: ItemReactionMass
  thrustSharesBps: [10000, 5000, 2500, 1000]
  legAllowanceSeconds: 1800
```

`thrustSharesBps` and `legAllowanceSeconds` are the standing policy's: the shares it prices each
trade at, and the time it allows each leg for leaving and docking. Content refuses a fuel item that
is not traded by the kilogram, rates that are not above 0, an exclusion radius inside a station's
reach, and a hull whose `driveId` names no drive.

The Manifest mode's cruise profiles, in `data/game-mode/manifest.yaml` (accelerations in m/s²):

```yaml
cruise:
  manned: {boostAcceleration: 19.6133, boostSeconds: 14400, sustainedAcceleration: 9.80665}
  unmanned: {boostAcceleration: 117.6798, boostSeconds: 0, sustainedAcceleration: 117.6798}
```

A hull's fuel storage, in `data/ships/hulls.yaml`: `FuelCapacity` among its `baseStats`, in tonnes
(the starter's 4), and `pelletMagazine`, in kilograms (the starter's 12.5, a tote). The
`FuelBunkers` effect adds tank capacity a tier, bought with `OfferFuelBunkers`
([companies](companies.md)).

## Limits and open work

- The console has no override or licence commands, and no venue sells a tow out of a radius
  ([ships plan](ships-plan.md#the-exclusion-radius)). A [rescue](#rescues) crosses the radii about bodies freely, unfined.
- A ship out of air in a system no station will take it from is not rescued until one will. Nothing puts one there
  today: a ship goes only to a system with a station that admits it.
- Fuel brought to a ship is there at once: no craft is drawn, and nothing limits how often a company calls but what it comes to
  owe. A company with no credits, no cargo and no work it can take is not helped by fuel.
- Anyone near a rescue's last leg sees an ordinary ship: no tug is drawn.
- A policy's estimate prices a leg round the bodies its ends orbit, not every body and sphere in the way
  (a `shortcut:` in `Policy.cpp`), and holds its tanks to 1% more. Between two low
  stations of one planet, where a second's difference can change the course found, it has been seen 3% off
  at a quarter of full thrust, a third at 4% and more below; travel then refuses a journey its tanks cannot
  fly, and the job tries again.
- The minutes a pilot at the helm waits before the ship clears are not held against its fuel: a cruise
  that settles past what is in the tanks is flown on what is there.
- Each venue a viewer's travel screen lists settles a cruise each second it is open.
- A course is kept from the sphere above another populated body, not from those about the stations
  orbiting it, which reach some 6,000 km further out at Phestos's highports.
- A journey to another planet takes the route content works out once (`Content::RouteTo`), by stargates and
  moongates, or cruises where none lead; an override always cruises. Once a stargate pair is open, routes are
  planned again at each call (`Content::RouteOver`, a `shortcut:` until a profile asks for a cache), round a
  pair that refuses the ship. A policy weighs the fares in choosing a trade, but no ship takes another route, or
  cruises, to avoid a dear gate.
- A rival pair's origin is a gate site its system has, free: a parallel pair between two systems already
  joined needs a site added at its origin too, which no expedition makes yet.
- A player directs a gate's operator only through a government's stargate pair (L88): founding makes an
  organisation of its own, which operates no lane's gate.
- Passengers have no names, comforts, classes or stories, a hard flight costs them nothing, and no NPC carries them. The fare is
  the same whatever a region's people are paid.
- Station traffic lanes are parked as [L36](kanban/01-to-do/space/p6-ft-l36-station-traffic-lanes.md).
- The console and the TUI have no refuelling switch, and the TUI has no travel panel: it sends the
  console's line. The graphical client's thrust slider and acceleration control are part of
  [L15](kanban/03-done/graphical-client/p3-ft-l15b-the-owners-screens.md) ([kanban](kanban/README.md#the-graphical-client)).

## Decisions

The settled choices are in [decisions](decision-ledger.md#travel-and-fuel). The key ones:
[D-086](decision-ledger.md#d-086) (one command starts a journey the host drives),
[D-088](decision-ledger.md#d-088) (star systems and each hull's drive),
[D-090](decision-ledger.md#d-090) (the cruise limited by acceleration),
[D-107](decision-ledger.md#d-107) (the burn as a choice),
[D-108](decision-ledger.md#d-108) (the torch and its two fuels),
[D-132](decision-ledger.md#d-132) (moongates and the fare scale),
[D-155](decision-ledger.md#d-155) (handing the helm over),
[D-221](decision-ledger.md#d-221) (landing gear),
[D-165](decision-ledger.md#d-165) (crossing a stargate pair),
[D-209](decision-ledger.md#d-209) (rescues),
[D-214](decision-ledger.md#d-214) (customs),
[D-218](decision-ledger.md#d-218) (passengers) and
[D-166](decision-ledger.md#d-166) (rival pairs, and a journey kept to its route). How it was built is in the
[Stage 4 record](history/stage-4-trading-plan.md#delivered-w05-2026-11-20), with W17 and W21 after
it.

## Source

- Module: `source/game/travel` (namespace `Manifest::Travel`), below `company`. It depends on
  `content`, `world` and `command`, Jettison's `dock`, `sim`, `transit`, `physics`, `ai` and
  `spatial`, and Manifest's `space`.
- Header: `source/game/travel/include/manifest/travel/Travel.h` (the command, `Profile`, `Burned`,
  `TonnesAboard`, `Fleet`, `Register`, `OpenStations`); `Passengers.h` beside it (`Board`, `PutOff`).
- State: `World::Parties` in `source/game/world/include/manifest/world/Passengers.h`; `World::GateFare`, `World::Journey`, `World::Leg`, `World::Failure`, `World::Fuel`, `World::Refuel`, `World::HelmLease` and `World::Damage` in
  `source/game/world/include/manifest/world/State.h`; `Content::FuelTuning`,
  `Content::DriveDefinition` and `Content::CruiseModel` in `source/game/content/include/manifest/content/Definitions.h`.
- Refuelling and `SetRefuel`: `source/game/company/src/Company.cpp`.
- Tests: the `travel` suite (`source/game/travel/tests/TravelTests.cpp`, `RescueTests.cpp` for rescues and `PassengerTests.cpp`); `fixture_cruise` and
  `fixture_burn` (`source/test/FixtureTests.cpp`) for a cruise fast-forwarded and a policy's burns
  on the manned profile; `policy` for the lot's fuel charge.
