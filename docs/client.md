# The graphical client

The graphical client, `manifest_client`, is how most players will play
(L15a, [history](history/tasks.md)). It is Jettison's rendered [shell](../../jettison/docs/glossary.md#shell)
with Manifest composed into it: the same `Host::Game` the server and the tests start, and the same
commands and queries as the [terminal UI](console.md).

## How it works

### Composition

`Manifest::Host::MakeGame(scenario)` makes Manifest's `Host::Game`, the one `Host::Start` composes
for the server. The client hands it to `Jettison::App::RunRenderApplication`, and the shell starts
it through a session of its own ([Jettison's J30](../../jettison/docs/kanban/03-done/network-and-scripts/p2-ft-j30-the-shell-started-through-a-session.md)).
The client keeps a reference to the game, so `Host::HostedServices(game)` reaches the world's
identities and requests wherever the session is held.

The shell mounts the engine's assets first, as `engine`, then Manifest's content as `base`, then
the user's mods and the user's directory. The Manifest package is therefore the first source that is
not the engine's, and the content phase checks it as it checks the server's first source.

`--scenario <name>` is the client's own and is taken off the command line before the shell reads
the rest. With neither it nor `--connect`, the client opens on the [server picker](#choosing-a-server),
where the player plays `stargates`, the world it starts by default, or connects to a server they saved;
`--scenario trading` starts the smaller trading world instead. Every other argument is the shell's
([the app shell](../../jettison/docs/app-shell.md)): `--content` names other content, and
`--offscreen`, `--screenshot` and `--user-dir` work as they do for the engine's programs.

The client names its user directories `manifest` (`ClientGame::UserDirectoryName`), so the player's
settings, saves, mods, log and crash reports are Manifest's own ([where](host.md#the-default-places)),
and nothing set in the engine's test programs reaches it, nor the other way
([Jettison: the user's directories](../../jettison/docs/app-shell.md#the-users-directories)).

### Screens

The screens are RmlUi documents in the package, `ui/manifest/<screen>.rml` over the engine's
`ui/base.rcss` and `ui/manifest/manifest.rcss`, read by the engine's UI
([Jettison's game UI](../../jettison/docs/ui.md#the-game-ui)). Their words are in
`strings/en/manifest.yaml`, under `manifest.`; English is the base every language is read over.
`Manifest::Client::ClientGame` (`source/apps/client/ClientGame.h`), the client's `App::Game`, makes
the data model `manifest`, binds the model's `Screen` to it as `screen`, and binds each action as
an event, which calls the model.

| Screen | What it shows and does |
| --- | --- |
| `start` | The player's name, their company's and their ship's; *Start trading* provisions them. Shown until the player has a company |
| `company` | The company's credits, its [social score](companies.md#the-social-score) with its latest marks, the day and reason of each, its ships by their names, where each is and what it carries, its goods in each warehouse, and its resting orders, each with *Cancel*. *Rename* by a ship opens a field with its name; one an administrator has [named](companies.md#naming-a-ship) says so instead |
| `market` | In tabs, one shown at a time and kept while another screen is up: *Goods*, *Tenders*, *Forward contracts*, *Receipts and loans*, *Auctions* and *Price reports*, with how many of each there are. The player's report of the market where the ship is docked: each good's best bid and ask, with how far each is from its average over every market's latest report to reach the player, green where that is the better price for them (a bid above it, an ask below) and red the worse, and those averages; the totes ships bought and sold there in the last hour and day, the totes held there and aboard; *Buy* and *Sell* a tote at the ask or the bid, *Consign* all held at the ask ([consignment](trading.md#consignment)), *Receipt* for all held, as a [warehouse receipt](trading.md#warehouse-receipts), which lists below with the receipts others offer there, the company's own to *Offer* at the goods' value at the ask, *Withdraw* or *Collect*, another's to *Buy*, the [forward contracts](trading.md#forward-contracts) offered there and the company's own, offered to sell or to buy from a form of the good, totes, price and days, another's to *Accept*, its own to *Withdraw* or, holding a receipt for the goods, *Deliver*, the [loans](trading.md#loans-against-receipts) there, one asked for with *Borrow* on a receipt from a form of the credits, rate and days, another's to *Lend*, its own to *Withdraw* or *Repay*, the [auctions](trading.md#auctions) of seized goods there, each with its best bid, its last day and a *Bid* at the least it takes, *Load* all held aboard, *Unload* all aboard ashore; and, with the tenders, *Fuel wanted*: the stations whose [reserve of pellets](travel.md#pellets-at-every-station) is down by their latest published report and whose bid beats what a report shows pellets sold for, each with what it pays for the next tote, how long the ship's trip there lasts, where to buy one (on the station's own planet if it can be) and at what, and the report's age; and the open tenders for goods delivered there, sent only while this screen is shown; and for each tender the company's sealed bid ([D-101](decision-ledger.md#d-101)), its total and the [influence](governance.md#corruption-and-influence) paid with it moved by a percent of the budget a press, placed or replaced with *Place the bid*; and, shown docked or not, each other venue's report with its age in minutes and whether the company bought it, the price of a fresher one, `market.reportPrice`, *Read*, which lists its goods, and *Buy the report*, which does too ([bought reports](trading.md#market-observations)) |
| `travel` | Where the ship can go, as [quoted](travel.md#quoting-trips) at the burn set: the stations grouped by planet, the one the ship is at first, then the others of its star system, then other star systems' by the lanes to them, their groups edged yellow; each station with the time there, the fees and tolls paid as it sets out, the share of the tanks burnt and *Go*, or, where the ship cannot go, greyed with the reason, and, in a world with [raiders](travel.md#raiders), the risk of a raid and the price of insuring the cargo, faint where it will not be; when the cargo is insured, *Never*, *Next journey* or *Always*, what raiders took on the last journey, and *Claim* for what the insurer owes; what [customs](travel.md#customs) did as each of the company's ships last docked with contraband, by its name where there is more than one, and under each group the goods banned at a station and, where something aboard is contraband, what, the chance of a search and the fine; with less than a quarter of its pellets left, what having [fuel brought](travel.md#fuel-brought-to-a-ship) costs, and *Have fuel brought*; a warning beside each trip that would land the ship so with none on sale there; a warning under five days of air, and beside each trip the ship's air would not last, what a [rescue](travel.md#rescues) under way will cost and what the last one did; the [passengers](travel.md#passengers) aboard, how many of them want to go beside each station, and what those who left the ship at its last station paid; the thrust slider, in percent of the cruise, and the acceleration in g, in tenths ([D-107](decision-ledger.md#d-107)); each private destination's [booking](stations.md#private-port-bookings) for the first ship, quoted standard and priority as the console's `booking quote` prices it, and whether it denies the company, with *Book* and *Book priority*; and the ship's open booking with *Cancel* |
| `flight` | A panel beside the screen while a journey is under way: the ship's name, its destination and leg, the reaction mass left, the day, and fast-forward on or off |
| `hud` | [The HUD](#the-hud), over the view while the player holds a helm and has it on, no screen being shown |
| `helm` | The helm's panel, shown while the player holds a helm or auto-docks ([the helm](#the-model)), its readings only while neither the HUD nor [the cabin's screens](#the-cabins-screens) are in view: speed against the reference station, the throttle, flight assist, the held berth's distance and bearing and its five clamp limits met or not; *Undock*, *Land at* the station, *Auto-dock*, *Leave the helm*, and *Take the helm back* while auto-docking. *Take the helm* is on `travel` |
| `controls` | The helm's settings ([the helm](#the-model)), each changed at a press, how loud each kind of sound is ([volumes](#the-ships-sounds)), and a table of every control, the helm's, the free camera's and the shell's, with the key, gamepad and joystick input it is on, each remapped by pressing its cell and then the new input; all kept in the player's settings; reached from every screen's bar |
| `service` | The life support's oxygen and scrubbers and the fuel; refill the tanks or replace the scrubbers where it is docked, *Exchange the emptiest tank* for a full one ([L07](kanban/03-done/ships-and-drives/p2-ft-l07-modular-oxygen-banks-larger-hulls.md)), the company's loose oxygen from the tanks it exchanged, and refuel on docking or not |
| `autopilot` | The ship's [standing policy](policies.md): trading on its own or not, its least margin, least profit, loss allowance, thrust (its fuel burn; below 5%, chosen for each trade), tenders, [scouting](policies.md#scouting) and, where the content has any, the [policy script](policies.md#policy-scripts) that chooses its trades; why it waits, while it does; and its [standing route](policies.md#standing-routes), the stop it makes for lit, each stop's station and good chosen from lists, bought or sold, its totes and price moved by a press, a new one at the price its station's report gives, or for a sale of a good the route buys a step over the most it pays, where that is more; a warning under them, on the draft and on the route flown, for each good a stop may sell for no more than another pays; all changed on the screen and sent together by *Apply*; and refuel on docking or not |
| `regions` | Every region, the player's own first: what companies lend it, with each debt, limit, yearly rate and the day it is judged or that it is in default, and a form to offer or withdraw the player's own ([credit](economy.md#credit)); its governor, its people's health and happiness, its government's [corruption band](governance.md#what-players-see-of-corruption) (Clean, Low, Moderate, High or Rampant, in the language's words), its [basic income](economy.md#basic-income), on or off and the credits a person a day, its [wage tax](economy.md#a-regions-wage-tax) in percent, and the [wage](economy.md#wages-forced-up) its employer pays, with the day a strike ends, and its minimum wage, in percent of the normal one; the goods its government [bans](travel.md#customs), which a governor bans and allows there, at once. One with a power plant shows its [power](economy.md#power): the megawatts made, needed and the most its plants can make, and the percent its people and its industry have of theirs; one with a server farm or an AI lab its [AI capability](economy.md#compute), with the percent of the compute its lab wants that is made and of their power they have. For a region the player governs, its treasury too, and the basic income, the wage tax and its fine for an override changed there and sent by *Apply*, with *Reset to defaults* and, beside each company's fines it owes, *Forgive*; for one the AI runs, its price to the player and *Buy*, which offers a percent over it ([buying a region](governance.md#buying-a-region)) |
| `stations` | The venues the player's organisation operates (`Query::Snapshot::operated`): each one's fees by pad class (docking, a berth's hour), the berth fee an occupant an hour, the interest on arrears, what is taken of goods' worth to handle and to haul them with [the haul](economy.md#the-haul)'s last hour, and the [share of ships' upgrades](companies.md#upgrades) and, with a Dry Dock, of ships, each by a slider and by steps of 0.1%, with what one upgrade or the cheapest hull would then cost and pay, and at a private venue its [booking terms](stations.md#private-port-bookings): the priority premium and the companies denied, one chosen from the others by name to deny, or allowed again; *Apply* sends what changed, `SetFees` and `SetTerms`. And the gates whose [fares](travel.md#gate-fares) the player sets, each with *Apply*. Under each venue its open bookings, any company's, with the ship, company, class, state, cap and the day it must arrive by (`Snapshot::bookings`) |
| `ports` | The scenario's [port sites](stations.md#port-construction), open or held, each held one's phase, goods delivered and the day it must be built by; *Start a port* on an open one, and on the player's own *Deliver goods* from the ship chosen and *Abandon*. A [public port](stations.md#public-ports) shows who runs it, or the hours left to bid for its operation, with the company's sealed share of its takings moved a percent a press and sent with *Bid* (`BidOperation`) |
| `frontier` | The running clock and each region's [kind of world](economy.md#kinds-of-world), reserves and [concession](economy.md#frontier-concessions-and-extraction) (the company holding it and the hours left, or the term its first port is granted); the venues an extraction project may haul to, each with *Start a project*; every extraction project, with the equipment delivered of what it needs, and the player's own with *Deliver* from the ship chosen, equipment first and robots once it works; and the colonies, a frontier region no one governs offering *Found a colony* under the name typed, how far each one's world is [terraformed](economy.md#a-companys-colony), a claim's deposit and the day it lapses on, a colony's short days in a row and one that failed, and the player's own with *Supply* while it takes goods and *Abandon* while it gathers |
| `expeditions` | Every [stargate expedition](space-plan.md#an-expeditions-life), its sponsor, its two ends, its phase and the equipment delivered, the player's own with *Deliver* from the ship chosen and, once its origin gate is worked, *Launch*; and, where the ship is docked, the jump points there and the nearest systems far enough away, for the three choices (its jump point, the target system and one of that system's jump points, or a gate site of its own) that *Fund it* sends as `FundExpedition` |
| `freight` | *Freight and passengers*. The [parties](travel.md#passengers) waiting for a ride at the station where the ship chosen is docked, each with where to, how many, the room they take, the fare, how long they will wait and when they are due, and *Take aboard*; those aboard, with the fare as it is now, in the warning colour once they are due within twelve hours or late, and *Put off here*; and how many left the ship on its last journey and what they paid. Below, the [freight contracts](trading.md#freight-contracts) open for bids at the venue where the ship is docked, the company's own as shipper or carrier, and those it has bid on, each with its item, totes, ends, fee (the most, then the price), state and progress (totes collected and delivered, the carrier and ship, its bond, the day delivery closes); a sealed fee stepped and sent with *Bid* or *Replace the bid* and taken back with *Withdraw the bid*, the shipper's *Cancel* while it is open, the carrier's *Collect*, *Deliver* and *Abandon* from the contract's ship or the one chosen, and, under *Post a load*, a load posted from the venue the ship is docked at, its item and destination chosen from the goods and the venues known, its totes, most fee and days typed in |
| `admin` | Shown to an admin alone, over a server, from the others' *Admin*: every player's account, its email, role, whether it is locked or has no token, each with *Lock out* or *Let back in*, *Revoke token*, *Delete* and *Delete and ban*; and *Make an account* of a username and email, its token shown, until dismissed, for the admin to send, one command at a time ([accounts and roles](server.md#accounts-and-roles)). An admin's own account and the making of another admin are the server's alone |
| `trees` | [The skill trees](#the-skill-trees), in a window of its own that K, or the navigation's *Skill trees*, opens over the others |
| `galaxy` | [The galaxy panel](#the-galaxy-panel): the systems, stations and lanes, to pick a journey on, with the travel screen's warnings of contraband and of landing low on fuel, and count of passengers for each station, in a window of its own that M, or the navigation's *Galaxy*, opens over the others |
| `fleet` | [The fleet screen](#the-fleet-screen): every ship of the company, and the one the player is with chosen, in a window of its own that O, or the navigation's *Fleet*, opens over the others |
| `video` | [The video screen](#the-video-screen): how the picture is drawn, each setting with what it gives and costs, in a window of its own that the navigation's *Video* opens, as do a button on `start` and `servers` and one at the fleet screen's side |
| `servers` | The [server picker](#choosing-a-server): the servers the player saved, by name and endpoint, each with *Connect* and *Remove*; a server saved by its name, host:port, key and the player's token; *Play here alone*. Shown first when the command line names no server and no scenario |

Every screen but the start and the server picker shows the day and the last request's answer, in the player's words. The
navigation buttons change screen, and the *Back* control (Escape by default) goes back to the company's, or at the
helm shows and hides the screen. A frame gives the journey's
fast-forward 4 ms (`ClientModel::FastForward`), then takes the shell's snapshots again
(`Shell::Resync`).

For a capture or a scripted run, which has no mouse, `screen <name>` shows a screen,
`press <element>` clicks an element the player can see of the screen shown, the flight panel or the
helm's, and `read
<element>` logs what one holds (`market held-0: 1`), as console lines. `fly <ahead> [right] [up] [pitch] [yaw] [roll]`
holds the helm's controls at those shares, -1 to 1, until `fly off`. `found
<company name> <ship name>` names the player's company and its ship and starts them as the start
screen does (double quotes keep spaces), locally or on a server:

```bash
manifest_client --scenario trading --offscreen --run "@5 press provision" --run "@30 screen market" \
    --run "@40 press buy-0" --screenshot market.png --after-frames 60
```

### Languages

The words are in English, French, German and Japanese, every key in all four:
`strings/<tag>/manifest.yaml` for the screens and `names.yaml` for [the names](#names), read over English. Jettison ships its own text, the
saves screen, the number format and its reasons (`saves.yaml`, `numbers.yaml`, `reasons.yaml`), in the
same four languages, so Manifest carries none of it. The player's `ui.language` setting, or the console's
`language <tag>`, chooses one ([Jettison's language](../../jettison/docs/ui.md#the-language)).

Where a language orders a sentence its own way, the key holds the screen's data expression rather
than the document, so `manifest.company.docked` is `Docked at {{ship.dockedAt | name}}` in English and
`{{ship.dockedAt | name}}に停泊中` in Japanese. Units and symbols (kg, g, %, /) stay in the documents.

**Numbers and the time of day** are the language's, written by the documents' transforms
([Jettison: numbers, dates and times](../../jettison/docs/ui.md#string-tables)): prices with two
digits after the point (`{{good.ask | decimal(2)}}`, 103.97 in English, 103,97 in German), the
acceleration with one (`decimal(1)`), credits and kilograms grouped (`thousands`), and the time of
day from the model's minutes since midnight (`{{screen.minutes | time}}`, 3:05 PM in English, 15:05
in German). The model holds numbers, never their text. The game keeps no calendar, so the day is a
count from 1 and no date is written.

**Long words.** A name is never shortened to fit. In a table, a word wider than its column goes on to the
next line (`word-break`, in `manifest.rcss`); Japanese, which has no spaces to break at, does so everywhere,
by a class `ClientGame` gives its documents.

**The Japanese font.** The engine's faces have no Japanese, so the package ships Noto Sans JP,
Noto's own published subset (`Sans/SubsetOTF/JP/NotoSansJP-Regular.otf` of
[notofonts/noto-cjk](https://github.com/notofonts/noto-cjk), tag `Sans2.004`), as `fonts/NotoSansJP-Regular.otf`:
the shell loads every font under a game's `fonts/` as a fallback face after Droid Sans, so a
character no other face has is drawn from it ([Jettison's fonts](../../jettison/docs/ui.md#the-game-ui)).
It is fetched at configure time by `source/external/CMakeLists.txt`, by URL and SHA-256, with its
licence, and staged into the mod by `manifest_mod`: no font is committed. The licence is the SIL Open
Font License 1.1, from the repository's own `LICENSE`; it travels with the pack, as
`share/doc/manifest/notosansjp/LICENSE` in the [bundle](host.md#the-distribution). `client_screens`
fails on a character no face has, which the UI logs and counts as a problem.

German addresses the player as "du". The translations are first drafts. They stress the layout now, with German's long words, French's
diacritics and Japanese kanji, and native translators replace them before release
([scope](scope.md)). A new screen adds its keys to all four tables as it is built; `client_strings`
fails on any it lacks. The [terminal UI](console.md) prints English outside the tables, as the
engine's developer text does ([D-121](decision-ledger.md#d-121)).

### Names

A screen shows the name of a thing, never its ID ([D-210](decision-ledger.md#d-210)). The model and the
commands hold IDs, and a document writes one through the transform `name`, `{{good.itemId | name}}`,
which is `NameOf` (`source/apps/client/Names.h`): the first there is of

1. the language's `manifest.names.<ID>`, in `strings/<tag>/names.yaml`: every good, hull, pad class,
   star system, planet, gate, station, port, region and organisation of the shipped content;
2. `manifest.trees.name.<ID>`, for a skill or a facility;
3. the name a player gave a company, a ship or their organisation, which the snapshot carries for every
   company, every organisation a player directs, and the ships of the freight and bookings it lists
   (`Query::Snapshot::names`);
4. for a place [generated](space.md#systems-generated-while-the-world-runs) as the world runs, the language's form for its kind
   (`manifest.names.generated.<Kind>`) with the count and the planet's letter its ID holds, so every client
   and a replay read the same: `PlanetFrontier1B` is *Frontier 1B*, *Frontière 1B*, *Grenzland 1B* and
   辺境1B, and `VenueFrontier1B` *Frontier 1B Port*;
5. the ID in words, for what a mod adds with no name: `ItemBrassGears` is *Brass Gears*. A mod names its own
   by the same keys, in a file of its own under `strings/<tag>/`.

Beside the name of every other company, and of a government another player directs, stands its
[social score](companies.md#the-social-score), *Bea Co (social score 487)*: `ClientGame::Shown` writes it in the one
transform, so each screen that names a company shows it alike. They are a freight contract's shipper and
carrier, the other side of a forward contract, a receipt or a loan, an auction's leading bidder, a region's governor,
its creditors and those who owe it fines, a port's operator, the companies denied a berth or booked at a station,
and the holders of concessions, extraction projects, colonies and expeditions. The goods market, a venue's price
reports, tenders and sealed bids name no company, and an auction does not say whose the goods were.

Goods are in each language's trade word. A place's name is the same in each but for Japanese, which has it in
its own script, and a descriptive one, *Highlands*, is translated. A region is named with its planet,
*Bifrost, Ariadne*. The content's `displayName` fields are the console's and the server's, in English.

A list the player reads goes by name in their language (`ClientModel::SortBy`), case and accents aside;
Japanese goes by its characters' code points. A field that takes a thing is a list of names to choose from,
which sends the ID. The console, the logs and the saves keep IDs.

### The model

`Manifest::Client::ClientModel` (`source/apps/client`, the `client_model` module) is the player's
side of a local world or a server's, with nothing of the UI in it, so its suite plays the first loop
with no window. One class serves both; below is the local world, and [server play](#server-play)
the server's.
It holds the player's principal and makes a `Screen` from `Query::Observe` as that player's actor:
the company and its credits, its ships, holdings and resting orders, the market where the ship is
docked with its open tenders and freight contracts while the market or freight screen is shown (`WatchMarket`), the routes while the travel screen is (`WatchRoutes`), and the venues the player has a
report of, with each report's age and whether it was bought, with the price of buying one. Its actions are the console's
payloads, each admitted through `Command::Requests::Admit` with the player's next sequence:
provisioning (as the trusted harness, as the console's host provisions), a tote bought at the best
ask or sold at the best bid, a good's totes consigned, an order cancelled, a good's totes loaded or unloaded, a journey, the life
support's refill and replacement, and refuelling; and an owner's: a venue's fees and booking terms, a gate's
fare and a region's wage tax, each changed on the screen and sent by *Apply*, a port started, supplied and
abandoned, and a private station booked at its quote or the booking cancelled. Over a server, the content a
quote and the port sites need is the welcome's scenario's (`Contents`). It keeps the last request's answer, or that one is
still to come; an action with nothing to act on, such as a purchase with no ship docked, is refused
before anything is sent.

**The ship the player is with.** The screens, the helm, its prediction and the cameras are of one ship of the
company's (`ChooseShip`, `ChosenShip`; [D-216](decision-ledger.md#d-216)), chosen on the [fleet screen](#the-fleet-screen), at the
head of each screen that is of one ship, or by picking a ship in the [skill trees](#the-skill-trees). It is kept by its ID in the settings
(`fleet.ship`); with none chosen, or that one sold or of another world, it is the company's first. Choosing another
at the helm leaves the helm first, and the ship left goes on without its player: a journey runs on, the docks land one they have,
its policy trades, and one flown by hand holds its place. Fast-forward passes the chosen ship's journeys alone.

A journey's thrust is
set in percent of its cruise and its acceleration in tenths of g ([D-107](decision-ledger.md#d-107)),
kept within 0.1 g to 3 g; the world refuses more than the hull sustains.

**Fast-forward.** While a journey is under way, `ClientModel::FastForward(budget)` steps the world on
with `SimWorld::FastForward`, its quiet steps passed over, for at most the budget and no further than
the journey's end. The client calls it once a frame, so a journey's days pass in seconds and the loop
never waits on them. It passes nothing while the player holds a helm: a ship flown by hand is flown in
real time ([D-155](decision-ledger.md#d-155)).

**The helm.** `Helm`, `Fly` and `Undock` send the travel module's commands for the ship chosen
([travel: flying by hand](travel.md#flying-by-hand)); `Pilot(controls)` sends the pilot's controls as a
`Fly`, quantised in 127ths (`Quantise`), against the venue the ship last docked at or is arriving at,
when they change, no oftener than twenty a second, and once a second whatever they are, which keeps the
lease (`kFlyLeastSeconds`, `kFlyKeepAliveSeconds`, counted in simulated steps). A `Fly` is not the
request the screens wait on, so the status line keeps the answer before it. `Readout()` is what the
HUD and the panel show (`HelmReadout`): the speed against the reference station, the flight assist, and, while the
ship holds a berth, its distance and bearing and each of the clamp's limits
([Jettison: the clamp](../../jettison/docs/docks.md#the-clamp)) met or not. Over a connection the
model flies by its prediction ([flying on a server](#flying-on-a-server)).

*The hull's costs.* The readout also says what a hard contact costs ([travel: hard contacts](travel.md#hard-contacts)).
Coming down on the berth it holds at the safe speed or more, and within ten seconds of reaching it
(`kContactSoonSeconds`), it warns of the repairs a contact at that speed would cost: the closing speed along the
surface's normal, as a contact with it is judged, through `Travel::RepairBill`, which makes the bill too. The surface is
what is [below the ship](#the-hud), with or without a berth held, and the berth from further off. After a hard
contact with anything it tells its speed and its repairs for ten seconds; then the repairs the ship carries to its next
dock, and what it must pay where it is docked to leave, which the travel screen shows as well. What is paid there is one
sum, the repairs no longer apart from the berth's debt. The last three come from the snapshot (`Query::ShipView`), so a
server's client has them up to a second late, and reads nothing from a value no contact could have (`ReadHull`).

*Input.* `PilotInput` (`client_model`) defines the helm's actions in the input context `helm`, with
defaults for a keyboard, a gamepad (a PS5 controller through GLFW's gamepad mapping) and a HOTAS (its
header has the table), on Jettison's input module as it is: rebindable, saved in the player's
settings, joysticks named by their devices. The client pushes the context with `Shell::SetGameContext`
while the player holds a helm and reads it in `PollInput`, a frame's real time at most 0.1 s.
*Take the helm* is on the travel screen; the helm's panel (`helm.rml`) has *Undock*, *Land at* the reference
station (`Travel` from the helm, an approach by hand), *Auto-dock* and *Leave the helm*
([D-176](decision-ledger.md#d-176)):

- **The throttle** is held by default: a setpoint from full astern to full ahead that
  `throttle_ramp` moves at its depth (R2 and L2, W and S), the whole range in the ramp time, which
  stays when let go; a ramp crossing 0 stops there until it is let go. The d-pad's up and down step it
  to the next quarter and its left, or X, stops it. Absolute, the `throttle` axis, a HOTAS's, sets it.
  It is the client's, shown in the HUD in percent, and put back to 0 as a helm is taken or left.
- **Shaping:** each stick's reading is nothing inside the dead zone, the rest started again from 0 at
  its edge and raised to the curve's power, then scaled, turns by the rotation scale and strafe and lift
  by the thrust scale, before `Quantise`; pitch inverted if asked.
- **Auto-dock** (`ClientModel::AutoDock`, Square or G): `Travel` to the reference venue, unless the
  ship is coming in to it already, then, once that has started, the helm left, which the docks fly in
  ([travel: flying by hand](travel.md#flying-by-hand)); from beyond the station's reach that `Travel` is
  a journey as any other. The HUD stays, saying so, until the ship docks; Square again, *Take the helm
  back* or a stick pushed past 80% of its travel takes the helm again (`TakeBack`), the berth kept. A
  journey refused, for a docking fee the company cannot pay, say, leaves the pilot flying, throttle and
  all; the docks taking the ship put the throttle back to 0, and the way to take it back stays until the
  helm is the pilot's or the ship has docked.
- **Settings** (`HelmSettings`): the `controls` screen sets the throttle's mode and ramp time (2 s),
  its axis inverted, pitch inverted, the rotation and thrust scales (0.1 to 2, 1), the dead zone (0.1)
  and the curve (1 to 3, 1), a number a hundredth at a press (the ramp a tenth of a second) or typed into
  its box, taken by Enter or on leaving it, and each saved at once under `helm.*` in
  `$XDG_CONFIG_HOME/manifest/settings.yaml` and read as the client starts; a value out of bounds or not
  read is its default, with a warning.
- **Keys in texts.** A text that asks for a control names the action with Jettison's
  [`<key>`](../../jettison/docs/ui.md#naming-an-input), never the key, so it shows what the player has it on.
- **Remapping** (`Bindings.h`): the `controls` screen's table has a row for each thing the player does, each
  way of an axis its own, under three headings: the helm, the free camera, and the game and its tools. The
  last two are [the shell's actions](../../jettison/docs/ui.md#the-shells-actions), all but the four only the
  mouse works (the camera's drag, look and wheel, and picking), since the screen does not listen to the mouse.
  Manifest keeps the shell's defaults. A cell pressed
  [listens](../../jettison/docs/ui.md#listening-for-an-input) for its device's next input, which takes
  that cell; Escape or *Cancel* gives up, so Escape can be put on nothing and only *Defaults* returns it to
  *Back*. Two keys, buttons or triggers make an axis's two ways; a stick
  takes both, and is not taken for a button, which either way would press. *Defaults* puts a control back, both
  ways of an axis together, taking its inputs back from whatever has them. The three controls the console has
  too (*Back*, the console and the developer tools) change in both its context and the shell's. The mouse alone
  undoes any change: the screens' bar, the HUD's button at the helm and the console window's own close button
  need no key. While pitch is inverted the nose's
  two rows change names, so each says what the ship does. Each change is saved at once under `input.*` in
  the same file, as the console's `bind helm helm_view Key.B` is.
- **One input, one control** (`MayShare`): an input put on a control is taken off any other, and the row names
  the one that lost it. Only a helm control and a free camera's may share, as W, A, S, D, Q and E do by default:
  while the helm is held its context takes the input, and while it is not the helm reads nothing, so one of them
  acts at a time. Any other two would act together, or the helm would hide the other in flight.

*View.* `HelmView` builds, while a helm is held, scene proxies of the flown ship and the ships within 5 km, each the
model its look file names scaled to its hull, and of the station with its landing pads,
and puts the engine's pilot camera on the ship. The view button (Create, V, or *Change view* on the HUD)
goes round the common views: follow, cockpit, *landing*, which looks straight down from under the belly with the nose at the
top, a side view and a slow orbit. `camera view <name>` in the
console shows any of them and the rest (`pursuit`, `window` at the cockpit's side, `far` and `bow`),
`camera pan <degrees a second>` pans a fixed view at that speed, either way, 0 holding it, and `camera` lists
them. Where each stands is the ship's to author, in shares of its length: `mods/manifest/cameras/<hull>.yaml`,
or `default.yaml` for a hull with none ([D-180](decision-ledger.md#d-180)). The seat also has a `seatPitch` in degrees,
negative looking down and 0 by default, which the cockpit camera starts at and centres to; the starter's is -2.5, so the
three screens' frames end about 4% of the frame's height above its foot at 1080p and 1440p. The screen shown is put away as the
helm is taken, and *Back* or the HUD's button shows and hides it. The proxies are taken away when
the helm is left. The scene has a sun and a sky, since the stations are far from its lamp.

*By rays.* On a graphics card with ray queries the sun's shadows, the ambient occlusion and what the lit windows and the
cabin's screens mirror are traced, as [Jettison](../../jettison/docs/rendering.md#ray-tracing) has them by
default; `--no-ray-shadows`, `--no-ray-occlusion` and `--no-ray-reflections` turn each off for a run, and
[the video screen](#the-video-screen) turns all or each off and keeps it, for a weak card, as `setting render.rayTracing false` in the console does. On a CPU
device they are off unless one of `--ray-shadows`, `--ray-occlusion` and `--ray-reflections` asks. A canopy's glass keeps the sky's reflection and traces none (`reflectionRoughness` 0):
from the seat it mirrored the lit screens, upside down, and the sunlit dash across the view ahead.

*Stations.* `StationView` builds a station from its layout, on its proxy ([D-186](decision-ledger.md#d-186)). Everything on it
is of a size a pilot can learn, so distance, height and closing speed are read off it:

- Decks are laid in 16 m bays of differing tone, for far off, over 4 by 2 m plates and 1.2 m hatches, for near. Walls
  have storeys of 4 m with lit windows 1.2 m wide and doors 2.1 m high. A metre of hazard stripes with a light every
  8 m runs along each drop. They are textures laid by the metre (`mesh_triplanar`), which `scripts/make-station-textures.py`
  draws.
- A pad is a plate the size of its berth's class, gridded by the metre and more heavily each 4 m, its top a centimetre
  over the deck its ship rests on; with an outline, its number, a centre line and an arrow the nose's way. About its middle is a
  ring as wide as the clamps reach across, 2 m, and one of half a metre, still in the `landing` view at 1 m.
- The marks at its corners and the lamps on its poles say whose it is (`PadSigns`): a green ring, free; an amber bar, held
  for another ship; a red cross, taken; a blinking blue ring, the player's own. The server's Flight has every berth's
  state; one it does not give is left unmarked. The own pad's lamps grow with distance, to be picked out from 2 km.
- Its poles stand where `Content::PadPoles` puts them, and are solid: `Travel::AttachSpace` gives the docks each layout with
  their boxes among its decks, on a server and in the world its client predicts alike, so one is hit where it is seen,
  but for the head its lamp stands on. The docks brake for them. Their floodlights are lit within 150 m of the
  ship, the own pad's within 2 km: at most 36 of the larger station's 108. Only the sun casts shadows.
- Under the ship a landing light shines on its own pad over the last 60 m, its circle as wide across as twice the ship's
  height over it: it closes as the ship comes down, where the deck is turned from the sun and the ship casts no shadow.
- Four clamps stand open on each pad, close on the ship docked there over 2.5 s and let go in 1.2 s (`ShowClamps`). Where they
  bite is the hull's to say, its look file's `grip`, since a model is narrower than the box the docks have
  (`Docks::FindClampGrips`); they stay open on a ship whose look has none. A ship docked when it is first seen is held already.
- Buggies, four to a pier (`BuggyView`), drive a road round its pads, outside their poles, from a bay door in the hub, and call on
  each docked ship for 15 s. They stand beside a pad and never on one, so none is in a ship's way. For four minutes after
  a company's ship takes on cargo they bring crates to it, and after it puts cargo ashore they take crates away; other
  companies' cargo is not shown. They start where the world's clock puts them and are for show: nothing is saved, sent or
  collided with ([D-187](decision-ledger.md#d-187)).

*Thrusters.* A ship shows what its thrusters fired over the last step (`Travel::Fired`: Jettison's `Physics::Thrust`,
none while a berth holds it), not what its pilot asked, so one holding its speed shows none. Its look file,
`mods/manifest/looks/<hull>.yaml` or `default.yaml` ([D-185](decision-ledger.md#d-185)), places its ports in
shares of its length, as it does [its cabin's lamps](#the-cabins-lamps); the default's comments are the format. The hulls in play have a model and a look of their own,
written together by `scripts/make-ship-models.py`, each filling its hull's collision box; a hull with none is drawn as
the default's, the pulse carrier scaled to its length. An engine fires a plume as dense as the ship thrusts its way,
and a jet a puff for a push or a turn it helps (`PortFiring`); under 2% shows nothing. The exhaust rests in the station's
frame, so a turning ship leaves it behind. Each nozzle's inside is a part of its own (`models/ships/nozzle`), its
`emissiveScale` following its own warmth: up over about 1 s of firing, down over 2.5 s (`Warmed`). The engines' mean
warmth, 0 to 1, is `helm.engineWarmth` in the HUD's model. Warmth is the view's, so it starts cold when the helm is
taken or the ship changes station.

#### The HUD

The HUD (`hud.rml`, [L105](kanban/03-done/graphical-client/p0-ft-l105-a-flight-hud.md)) lays the readings over the view; H or the
controls screen's setting (`helm.hud`, on) turns it off, and the panel then has them, as it does
while a screen is over the view. Every number is `HelmReadout`'s, so [the cabin's screens](#the-cabins-screens) read the same ones, and in a
cabin that has them they alone do ([the windscreen](#the-windscreen)):

- **Speed** against the station, and how fast the ship nears its berth or, with none, the station's centre.
- **Thrust:** what is fired on each axis (`Travel::Fired`), and the throttle asked for as a mark across the first
  bar. The gravity the pilot feels is that thrust by the hull's acceleration, and the way it presses is opposite the way
  the ship is pushed. The ship's turning is not in it. None is shown clamped to a berth or resting on a deck, which hold the
  ship against its thrust.
- **Heat:** how warm the engines' nozzles show (`helm.engineWarmth`, [thrusters](#the-model)), a bar filled from its left. It
  affects nothing.
- **What is below:** the height of the ship's underside over the first thing along its own down axis, up to 250 m
  (`kHeightMetres`), large in the last 30 m, and how fast the ship comes down on it along the surface's normal, which is the
  hard landing's speed. One ray from the ship's middle reads it: over a pier it reads the pier until the middle of the ship
  passes the edge, then what is under that or nothing; over another ship it reads that ship's hull. A server's client, whose
  predicted world holds the one station, casts at the ships streamed near it too (`Prediction::Near`), each placed on
  the station as that world has it.
- **Stores:** reaction mass, pellets and the days of air for the hull's occupants, the less of its oxygen and its scrubbing, said to be low below a fifth of the tanks
  or five days; the shields' rating for a hull that has one, which nothing drains.
- **Marks in the view** (`HudMarks.h`): a ring where the ship is drifting, from 0.5 m/s, and at the berth held a diamond,
  or with none at the station the ship flies by a ring, with its distance. They are placed by the camera each frame, after it has moved. One out of sight is an arrow on an oval clear of
  the readings, turned the way to look; it leaves and comes back at different places, so it does not flicker, and within a
  few degrees of straight behind there is none, since no way is nearer.

The readings keep to the middle 16:9 of a wider frame, on a dark ground with colours of their own, whatever the theme, to
be read over a lit planet. No colour is the only sign of a thing: a limit not met is an empty lamp, a warning has an edge.
A frame in which nothing shown changes lays nothing out.

#### The windscreen

From the seat of a cabin with screens ([L124](kanban/03-done/graphical-client/p0-ft-l124-a-diegetic-cockpit.md)) the HUD is its
marks alone, as if drawn on the glass, with where the ship's nose points and, in small lines at the top, a landing too fast and
a hard contact. The stores, speed, thrust and docking panels are on [the screens](#the-cabins-screens). H takes the marks away
and brings no panel back. The journey's box and the helm's buttons, the game's controls and no instruments, are small and on
no ground of their own. No mark stands over the dash: the hull's cameras give the pitch from the seat of the windscreen's sill
(`sillPitch`), under which a thing is out of sight, its arrow over the sill, wherever the pilot looks (`DashUnder`). The view from
outside, and a ship whose cabin has no screens, keep the readings.

#### The cabin's screens

The starter's cabin has three screens ([L106](kanban/03-done/graphical-client/p9-ft-l106-instruments-in-the-cabin.md)), live in
the ship flown alone, and each shows any of six pages. A page is a
[document on a screen](../../jettison/docs/ui.md#a-document-on-a-screen), `cabin-<page>.rml`, 640 x 480, with `cabin-edge.rml`
over it on every screen. `CabinScreens` makes the three when a ship whose look file lists screens is flown, loads a page as a
screen first shows it, and destroys them when that ship goes or another is taken; every other ship's are off. Only the pages
shown are read, and each screen is drawn again only as something that can be read of it changes: a figure is in tenths below ten
and whole above, a mark moves by two of the document's pixels, about one of the player's.

| Page | Shows (`CabinPages.h`, `Charts.h`) |
| --- | --- |
| `flight` | The speed, and how fast the berth or the station nears; from 30 m over what is below, and until 33 m again, the height and its rate, larger |
| `docking` | What the ship makes for, the way to it, the speed and how fast it nears; from 50 m of the berth held until 60 m again, the clamp's five limits and the [landing gear](#the-landing-gear), each with its lamp, hollow until it is met |
| `thrust` | What is fired each way, the throttle asked for, the engines' heat, what the pilot feels of the thrust and which way, and the flight assist |
| `stores` | What the ship makes for and the way to it, and the reaction mass, pellets and days of air, a low one dark on amber |
| `scope` | [The scope](#the-scope-and-the-map) |
| `map` | [The map](#the-scope-and-the-map) of the journey |

*What the ship makes for* is its berth or with none the station by its name: how far off, in kilometres from one; the degrees to
turn to it, to a side and up or down, and no side for what is 80 degrees or more over or under the ship; and the throttle.

- **By itself.** A screen starts on automatic: the left on the flight; the centre on the scope near the station, else the map; the
  right on the stores and, while landing, the docking page (`AutomaticPage`). One the player has turned stays as it is put. The
  choices are `helm.screens.<left|centre|right>` in the player's settings, a page's name or `auto`, and outlast the ship.
- **The foot** names the six pages, each over its button: the page up is a filled name, or an outlined one on a screen that turned to
  it by itself.
- **A warning is on every page,** in a band over the names: a landing too fast, on all three with a red edge round each; the damage of a
  hard contact; the landing gear up; low oxygen, reaction mass and pellets; the docks flying the ship; the assist off; what is owed here; repairs
  carried. Where there are several, the screens share them out from the left, the most pressing first (`WarningAt`), so up to three
  are read at once. Of more than three, the right screen gives the third and the rest in turn, 2.5 s each.

*The buttons.* Under each glass is a row of six, one for each page. The page up is lit. The pointer over a button lights it and a
click presses it; pressed on the page the player has up, it puts the screen back on automatic. The next-page inputs press the same
buttons, one after another and, after the last, automatic: 1, 2 and 3 for the left, centre and right screens; A (Cross), the d-pad's
right and B (Circle); buttons 4, 5 and 6 of a HOTAS's stick, each a row of [the controls screen](#the-model). Nothing of it is bound to
the ship, so a control held is held through it. A pressed button goes in 7 mm, turns the page at the bottom of its travel, with a
flicker, and springs back; two quick presses are two pages.

How it is done, with the engine as it is (`CabinButtons.h`):

- A button is a model of its own (`models/ships/cabin-button`), put where the ship's look file has it (`buttons`), so it lights by its
  own `emissiveScale` and moves as an entity does.
- The one the pointer is on is the nearest box, in the button's own axes, that the ray through the cursor meets. No physics is asked.
- A press plays a [clip](../../jettison/docs/animation.md) (`animations/cabin-button.clip.yaml`) on the button, whose two events the
  shell plays the clicks for (`mods/manifest/sounds`, staged as `defs/sounds`). They are heard within 4 m, in the cabin's air and from no view outside.
  `scripts/make-cabin-sounds.py` writes them.
- A gamepad gives no tick: the engine has no way to ask one for it.

`cabin <left|centre|right> <page|next>` in the console presses a button, and `cabin point <left|centre|right> <page>` points at one.

The faces, their materials, `ship-screen-left`, `-centre` and `-right`, and the buttons and their places are written by
`scripts/make-ship-models.py`, the faces' glow at intensity 1. All three faces are 4:3 (0.25 x 0.1875 m), for old video formats to fit,
and each is about 320 x 240 pixels from the seat at 2560 x 1440 (the glass's middle row 317 to 329 wide, 236 high) and 240 x 177
at 1920 x 1080. What is read in flight is 39 of the document's pixels or more, and nothing is under 24, which the pages' names are.

**A page more** is a `CabinPage` with its name, its document and its readings in `CabinScreens::Update`, a word in each language, and a
button in the script's `PAGES`; the others are not touched. The foot has room for six names, so a seventh needs smaller or fewer.

#### The cabin's lamps

Every ship's cabin has lamps ([L126](kanban/03-done/graphical-client/p0-ft-l126-lights-in-every-cabin.md)), lit until the pilot
turns them off, and the choice is kept (`helm.lamps`). T or a HOTAS's button 7 turns them, a
row of [the controls screen](#the-model), and so does a click on their switch: a rocker on the starter's dash between its left
and centre screens, on a bridge's front console before the pilot. It goes over with a snap, heard in the cabin's air as the
screens' buttons are, and the lamps follow as it lands. From a view outside they turn in silence. `cabin lamps` in the console
turns them and `cabin point lamps` points at the switch.

- **What is lit.** The lamps are a warm white of one level. With them off the screens and instruments still light what is close
  to them, faintly, and the switch's lens shows where it is.
- **Where they are** is the look file's: `lamps`, `glows` (what is never off) and `lampSwitch`. A look with no lamp that lights,
  or no switch, is refused, a mod's too: `manifest-validate` fails, and the client draws the ship as a box with a warning.
  `scripts/make-ship-models.py` writes them with the models.
- **How the light stays in.** Without rays a light goes through walls, so each is a cone facing into the cabin whose reach ends
  short of the pad; with rays the lamps cast shadows too. Light that leaves by the glass falls on the hull beside it. A light
  must not face the glass from below, or the windscreen mirrors it to the pilot.
- **From outside,** what glows is seen through the windows: the fittings and, on a bridge, lit panels on the bulkhead behind the
  pilot. Every other ship has that alone, always lit, and no light, so a berth full of ships costs no lights.

`CabinLamps.h` makes the lights and the switch (`CabinThrow.h`) for the ship flown, and the fittings for every ship.

#### The landing gear

A pilot works [the ship's landing gear](travel.md#landing-gear) with N, the gamepad's PS button (Guide), a HOTAS's button 8, a
row of [the controls screen](#the-model), or a click on its lever: on the starter's dash between its centre and right
screens, on a bridge's front console before the pilot. `ClientModel::Gear` sends it; `cabin gear` in the console does the same.

- **The lever is where the gear is driven,** down for out, whoever drives it, so it goes over by itself as the docks work the
  gear on the way in, and stays where it is when the command is refused. The lens in its wheel is lit once the gear is
  locked out. A look file's `gearLever` places it; a hull with gear must have one (`client_model`).
- **The docking page** has the gear under the clamp's limits: *Down*, *Moving* or *Up*.
- **Within 50 m of its berth with the gear up,** or on its way up, the pilot is warned (`kGearWarnMetres`): *Gear up* on the
  screens, in the HUD from outside, and by the two notes. Not as the ship leaves the berth, nor while the docks fly it.
- **On the model** the gear is Jettison's `App::PoseParts`, for every ship in sight: from the world's snapshots, or from the
  server's Flights (`ShipMotion::gear`).

#### The ship's sounds

At the helm the player hears the ship they fly, as its pilot does ([L125](kanban/03-done/graphical-client/p2-ft-l125-the-ships-sounds-heard-from-within.md)),
and nothing outside it: vacuum carries no sound, combat's included. A sound has one of two ways to the pilot, the first word of its
file's name in `mods/manifest/audio`:

| Way | What is heard |
| --- | --- |
| `hull-` | The main drive, by how hard it burns (`Travel::Fired`), over about a second; what a hard burn adds, from half its thrust; the thrusters, by the hardest push aside, up, down, astern or turning, over about 0.1 s, with the valve that opens them; the clamps as their jaws are home and as they let go; [the landing gear](#the-landing-gear)'s jacks while it moves, and its legs home; and whatever the hull meets, louder the faster they met, full at 8 m/s. All dulled as by a hull (`kHullMuffle`) |
| `cabin-` | The fans' hum, while the ship has power; two notes as a warning comes up, but for the docks flying the ship and the assist off, which are the pilot's doing; the screens' buttons, [the lamps' switch](#the-cabins-lamps) and the landing gear's lever |

- **Nothing else can be asked for.** `ShipSounds` alone plays a ship's sounds, from a `ShipNoise` that has no place for anything
  outside. No event of the world is heard (`Game::Hears` is left as it is, never), and a test fails on a sound definition that
  names one, or whose file is of neither way. A radio's voices are to be the voice bus's.
- **Every view hears what the seat does.** Each sound is a presentation entity put where the camera is, before the shell's
  `audio.update`, so it has no side, no distance and no Doppler. Outside, the player still hears the cabin.
- **A long gentle burn settles** to half its volume over 40 s; a hard one keeps its weight.
- **What a thruster comes to is heard,** its pushes each way against the other over 0.1 s. The docks' steering turns a ship with
  full thrust one way and the other on alternate steps, which would else be a hiss the whole way in.
- **Power** is the pellet magazine's: a ship with none left has no hum. The game has no other power to lose.
- **Flown in by the docks,** the pilot has left the helm as the ship is down, so the hum goes with the helm and the clamps are
  heard after it.
- **Volumes.** The controls screen sets the engine's five buses, each from silent to as loud as it was made: everything
  (`audio.master`), the ship (`audio.effects`, on which nothing else plays), screens and menus, voices and radio, and music. The
  last three have nothing to play yet.

The loops are the engine's [driven sounds](../../jettison/docs/audio.md#driven-sounds), `mods/manifest/driven-sounds` staged as
`defs/driven-sounds`. `scripts/make-ship-sounds.py` makes their files and the blows' from noise and tones alone, the same bytes
each run. The drive's deepest layer is at 26 to 30 Hz, for a subwoofer, and its rumble reaches 300 Hz and more, for a speaker
without one; nothing is under 20 Hz. The hum starts at 100 Hz, so that cutting the drive leaves a stillness. A loop is made as its
spectrum, in whole turns of its length, so it has no seam, and the drive's two are 17 s and 13 s, so together they repeat after
221 s.

`MANIFEST_SOUNDS_TO_HEAR=<directory>` has `client_screens` keep its mixes there as WAVs at 48 kHz and 24 bits, as loud as they are
in the game.

#### The scope and the map

Their lines are one mesh in `<starlines>` (`StarLines.h`), as the galaxy panel's are:

- **The scope,** which an automatic screen has as the ship flies within 8 km of its station (from 7 km as it comes back,
  `NearStation`): the space round it seen from over it, its nose up the screen, in the ship's own axes, so what is up the screen is
  ahead and the bearings on the other pages agree with it. The station's decks and piers in outline; the berth, a mark from far off
  and near by its pad at its true size with the way the nose lies; the other ships in sight; and a line to where the ship drifts in
  five seconds. Its reach steps from 10 m to 10 km to hold the berth, or with none the station, and is given in the corner. A height
  is not on it: that is the flight page's, and the other pages' degrees up or down.
- **The map:** the [galaxy panel's](#the-galaxy-panel) map (`MakeGalaxyMap`, `CourseOf`), drawn larger and with less on it: the system the
  ship is in, its planets, its stations, the ship and its journey's way, or the whole way on a lane between two; with the place
  it is bound for or docked at over it, and the journey's leg or the system under it. It is made again only as the leg or the
  place changes.

A video call is to take the centre screen: a [film](../../jettison/docs/video.md) played on `CabinScreens::Screen` shows under its
documents, which are hidden meanwhile. No call is built.

The helm is refused while a ship cruises ([flying by hand](travel.md#flying-by-hand)), and the cabin is seen only at the helm or
while the docks fly the ship in, so the map under way is seen on an auto-dock from beyond the station's reach, or flying
by hand far from it, and not on a cruise begun from the travel screen.

### The skill trees

The skill trees have a window of their own (`trees.rml`; the user's, 2026-12-24;
[D-205](decision-ledger.md#d-205)). K or the gamepad's Start opens and closes it
(`shell.skill_trees`, changed on the controls screen as any other), as does a button in every screen's navigation but the
admin's, labelled with the key as the window's *Close* is; and *Back* closes it. While it is open the screen
under it, or the helm's panels and HUD, are hidden, and they come back as they were; showing any other screen closes it. It needs a
company, so nothing opens before the player has one. A key typed in a text field is the field's.

**The tree.** `SkillTree.h` makes what is drawn, with nothing of the UI in it:

- `PlaceTree` puts each item in a column past everything it needs, and what follows from it on the same row where that is
  free, no two in one cell. Items nothing joins share the first rows, and a tree of more than twelve rows goes on beside
  itself. Nothing is placed by hand, so an item added to the data finds its own place.
- A line goes from an item to each that needs it, less those another line already implies, and is lit once what it leads from
  is met. Lines from different items turn in lanes of their own, so two are never drawn as one.
- A node's state is its icon's frame: thin, its picture grey and dimmed under a padlock, for one *locked*, not yet for sale or
  lacking something it needs first; thin with its picture in colour for one *wanting* only credits, a berth or a place in the
  hull; bright for one that can be had now, *open*; the theme's accent for one had in *part*; gold and heaviest for one *complete*. Pips under it are its
  ranks, filled as they are earned. The picture is the item's [start](#the-tech-trees-icons) until its last rank and its full one
  at it, or, where the package has none, the first letters of its name.
- The icons are 48dp, and they and their words up to twice that where the frame has room for the whole tree, by quarters
  (72dp for the ships' at 1440p); then the rows spread, up to half as far apart again, and the columns, up to a quarter wider, so that a long German name fits its card at 1080p and up (`ClientGame::PresentTrees`). A tree
  larger than its window scrolls.

An item's name and what it does are in the string tables, under `manifest.trees.name` and `.about` by its ID, and the content's
own English shows for one they lack.

**A ship's tree** has every ship system of the [game mode](glossary.md#game-mode), for the ship the player is with; another
picked above it is then [the one they are with](#the-model). One an [offer](companies.md#upgrades) sells is bought a tier at a time with *Buy for this ship*, and its ranks are
the offer's tiers; one none sells says *Not yet for sale*. A node has its next tier's price under its name, in the warning colour where the company
cannot pay it. The side shows the one chosen: what it does, what it needs
first, what the next tier changes in totes, tonnes, days of oxygen or percent, its price beside the company's
credits, and, where it cannot be bought, why: the ship not docked or setting out, a station with no
[Outfitting Lines](stations.md#station-upgrades), the hull with no place for it, what it needs missing, or how many credits
short. The price is the docked station's (`Company::UpgradePrice`), with its operator's share of it, so that a cheaper
station can be told, and what it would be without the station's Refit Docks where it has them; undocked, or at a station
that sells none, it is the offer's. *Buy* sends the price shown, and a price that has moved since is refused and
shown anew. A hold too full to be changed (`CapacityExceeded`) is said only when the server refuses it.

**A region's tree** has everything a [project](governance.md#projects-and-the-queue) of the tuning gives: 21 skills by their ranks, 19
kinds of facility, bronze and the public port, and in a ruined region with its market open
([`RegionView::restorable`](governance.md#the-region-view)) the [remediation](economy.md#kinds-of-world), which no other can
build. It is shown for a region the player governs, the first of them unless another is
picked; for any other the window has its governor, power and AI capability, which every player sees, and says that only its governor
sees the rest ([the region view](governance.md#the-region-view)). The side shows, for the one chosen, the project that gives its next rank:
what it needs first, met, in the queue or missing, the AI capability it takes, its goods and the days of its work. *Add to the
queue* sends `Procurement::Queue`. It is offered only where all it needs is there or before it in the queue, so a rank can be queued on
the one below, though the command takes one that would hold the queue up. A rank below not kept up well enough, a port site
taken and a region with none are refused too. A power plant or a server farm can be built again, so it keeps the accent's frame
and shows how many stand.

Under it is the queue in order: each project waiting, gathering its goods or at work, with its totes or percent, *Cancel* for one
not yet at work. Over its projects is the region's [development policy](governance.md#unattended-development), which buys the
goods they need: whether it is on, and a warning while a project waits on it, the policy off, at its limit, or the treasury
short. *Buy the queue's goods* and *Stop buying* send `Procurement::SetDevelopment` with the spending limit shown, the
policy's own or 500,000 credits before one is set, which its buttons move by 50,000 and *Apply* sends while the policy is on.
A refusal is in the status line's words, as every other. A project at work has a bar along its icon's foot.

**A station's tree** has the shipyards' skills, a station's [upgrades](stations.md#station-upgrades): for the stations the
player operates, marked so, and then the others a ship of theirs is docked at. For any of them it shows what the station
has and what each upgrade does: the operator's share the Outfitting Lines give, the Refit Docks' discount, the totes
Warehousing stores now and with another tier. Modular Hull Production is not yet for sale. For the operator the side has the next
tier's goods too, those their company holds in the station's warehouse beside those needed, and *Fit to this station* (`Company::UpgradeStation`), or why not: what it needs first missing,
or goods short. For anyone else it says that only the operator can.

The Dry Dock, at a station that has it, has the ships [bought and sold there](companies.md#buying-a-ship) for anyone, operator or not:
each hull on sale with its hold, its price at that station's share and *Buy*, or how many credits short the company is, or why it
cannot be sold them (`ShowYard`), above them a field for the [name](companies.md#naming-a-ship) of the one bought, filled with
the company's next; and the company's ships docked there, with what the dock pays and *Sell*, or everything that keeps
it from being sold. *Sell* only asks: *Yes, sell it for good* sells it, and *Keep it* stands where *Sell* was, so a button pressed
twice in haste sells nothing. That no pad is free is said only when the server refuses it, as no snapshot has a station's pads.

Under it is the operator's [share](stations.md#setting-fees-the-operators-command) of ships' upgrades sold there, and at a station with a
Dry Dock their share of ships: for the operator a slider for each over its range and buttons of 0.1%, what one upgrade and the
cheapest hull would then cost and pay them, and *Apply*, the same as on the `stations` screen, whose changes not yet applied it
shows and sends; for anyone else each share where it applies and that example's price.

### The galaxy panel

The galaxy panel (`galaxy.rml`; [L64](kanban/03-done/graphical-client/p9-ft-l64-the-galaxy-panel.md),
[D-212](decision-ledger.md#d-212)) is a map of every star system, its planets and stations and the lanes between them, on
which a journey is chosen and set out on. M or the gamepad's left stick pressed opens and closes it (`shell.galaxy_map`), as does the
navigation's button; *Back* closes it, and what was under it comes back, as with the skill trees.

**The map.** `GalaxyMap.h` makes it, with nothing of the UI in it:

- It looks straight down on the galaxy's plane, so systems keep their distances in light years. Within a system nothing is to scale:
  planets are in the order of their orbits, each the way it lay at the game's start.
- The lanes are the content's, the open pairs of the player's [expeditions](space-plan.md#stargates-l09-to-l12) and moongates
  hauled out, which are known by their two gates' fares. Lanes between the same two systems run side by side, a set gap apart
  at any zoom, so that each can be followed. A pair not yet open is not drawn.
- Stations are those the player has a route to, and the ship's; one that no gate leads to is hollow and grey.
- A name goes beside, over or under its mark, off every other name and mark, and off the lines where any way is. One with
  no room is left out until the map is zoomed nearer; the side lists its station all the same.

**A journey.** The side has the system chosen, its stations with the time to each, and for the one chosen the
[quote](travel.md#quoting-trips) the travel screen has for it: the time, fees, burn, air, raid and insurance, *Set out*, and why not where it
cannot be. The panel works out nothing of its own; its thrust and insurance are the travel screen's too. The way
goes dashed over the lanes the quote takes, amber where the journey is refused. The ship's air running out on the way is warned of, not refused.

**Under way,** the way behind the ship is dimmed and the ship ringed on it, by its journey's leg: at the start of its way over a system,
half way over it or a lane, or at its end. That is not its position. Where it set out from is what this client last saw it docked
at, so in a world loaded under way the course starts at the next gate. A ship sold or lost leaves the map with the next
snapshot. The company's other ships are small rings beside the marks they are at, or on their ways.

**Moving about.** While it is shown the panel has its own input context, `galaxy`, in the helm's place, so a ship is not flown from under
it; its keys are not on the controls screen.

| | Mouse | Keyboard | Gamepad |
| --- | --- | --- | --- |
| Go from mark to mark | | Arrows | D-pad or left stick |
| Choose | Click | Enter | A |
| To the side and back | | Tab, Shift+Tab | RB, LB |
| Zoom | Wheel, about the pointer | Page Up, Page Down | RT, LT |
| Pan | Drag | | Right stick |
| The whole map | Its button | Home | Y |
| Close | Its button | M, Escape | B |

### The fleet screen

The fleet screen (`fleet.rml`; [L66](kanban/03-done/graphical-client/p9-ft-l66-shipyard-and-fleet-screens.md),
[D-216](decision-ledger.md#d-216)) has a card for every ship of the company, and pressing one puts the player [with that ship](#the-model). O or
the gamepad's right stick pressed opens and closes it (`shell.fleet`), as does the navigation's button; it covers the frame and gives
way as the galaxy panel does. `Fleet.h` makes its rows from the snapshot, with nothing of the UI in it.

A card says the ship's name and class; the station it is at, or the one it is going to with its leg and the day and time
its cruise or lane ends (`Query::ShipView::legEnds`), and how many lanes are still to cross; its hold, reaction mass, pellets, air in days,
what it owes and whether it trades on its own, on a standing route or scouting included; and its booking, freight and passengers. What needs the player is over it in the warning colour:

| | When |
| --- | --- |
| Short of air | Under five days of it, with anyone aboard (`kLowOxygenDays`) |
| Low on fuel | Either tank under a fifth, and it is on no journey (`kLowShare`) |
| Bills to pay | It carries repairs or owes a station |
| Passengers due soon | A party aboard due within twelve hours (`kSoonHours`) or late, and it is on no journey |
| Full, with nothing to do | Its hold at nine tenths (`kFullHold`), docked, with no policy, no freight and no passengers |

At the side is the ship chosen: *Rename*, the way to each of its screens, *Take the helm*, its cargo, and, at the helm, that choosing
another lets go of it. Every screen of one ship has the company's ships in a row at its head too, once there are two, one
that needs something marked *!*.

While it is shown it has its own input context, `fleet`. The arrows, the D-pad or the left stick go from ship to ship, Enter or A
chooses, Tab or RB and LB go to the side and back, and O, Escape or B closes it.

### The video screen

The video screen (`video.rml`; [L123](kanban/03-done/graphical-client/p0-ft-l123-the-video-settings-screen.md)) lists the display
settings of [Jettison's shell](../../jettison/docs/app-shell.md#display-settings), which has their rules, their names, values and
reasons in each language, and their keeping in `settings.yaml` under `render.`. `VideoPanel` (`source/apps/client/VideoPanel.h`) draws
what it is given and adds five things:

- **What each gives and costs,** in a line under it (`manifest.video.about.<the key's last part>`). A setting the engine adds is
  listed with no more work, in the engine's place and words; it wants a line here, and a heading in `kHeadings`.
  Cinematic hair is taken out of the list (`Listed`): no model of the game's has hair yet. [Soft
  shadows](../../jettison/docs/rendering.md#soft-shadows) are moved under ray-traced shadows, which they soften.
- **What takes a restart** says so under its name, whether or not it has been changed; one changed says what this run has, and
  the foot says that something waits. A choice this run cannot have is greyed, with the reason, said once for rows in turn with the same.
- **A change on trial.** Fullscreen and vertical sync decide whether a picture reaches the monitor at all, so a change to either is
  put back after 15 s (`kTrialTime`) unless the player presses *Keep it*, which has the keys; closing the screen puts it back at once.
  Until it is kept the file has what it had, so a game ended blind starts as before. Another setting put on trial keeps the one before.
- **Presets,** *Low*, *Medium* and *High*, over ray tracing and texture memory; *High* is the engine's defaults, so none
  has soft shadows on. Those
  a machine would draw alike are shown as one, so without ray tracing there is no *Medium*. Anything else reads as custom.
- **Ray tracing on a processor.** The engine draws shadows, soft or hard, occlusion and reflections by rays on a CPU device only for
  `--ray-shadows` and the like, whatever the file has, and refuses them with a reason of its own (`kWhyCpu`). It leaves ray tracing itself
  on there, with nothing drawn by it. The screen has it and its parts off, for that one reason, and leaves the file as a graphics card wrote it.

**A start that fails or shows nothing** can be put right from the command line, which holds a setting for the run and leaves
the file for the screen to change: `manifest_client --window 1280x720 --no-ray-tracing --no-meshlets --geometry-budget 1024`.

A run with `--offscreen`, `--screenshot` or `--frame-step` reads none of the settings (Jettison's rule), and offers no fullscreen or
vertical sync offscreen; a change made in one is still kept.

While it is shown it has its own input context, `video`: the arrows, the D-pad or the left stick go from choice to choice, Enter or A
chooses, Tab or the bumpers go on and back, and Escape or B closes it. A gamepad opens it from the fleet screen's side.

### The tech trees' icons

Each item of the skill trees' windows has two pictures in `mods/manifest/ui/manifest/icons/`: `<ID>-start.png`, shown
until its last rank, and `<ID>-full.png`, its developed form, shown at it. The ID is its `skillId`
(`SkillShipCargoHolds`); for a facility, `Facility` and its kind (`FacilitySteelMill`); or, for what else a region's project
gives, its `projectId` (`ProjectPublicPort`). A picture is 96 x 96 pixels on
a transparent ground, drawn at 48dp or 64dp. It holds no frame, padlock, rank, progress, letter or number: those say how
far the item is, and the window draws them over it.

The items are every ship system and shipyard skill, every skill a region's project teaches or raises, every kind of
facility, bronze metallurgy and the public port. The ages, and the law, piracy, lane, survey, trade, service and habitat trees, have none, as no window shows them.

All are drawn by `scripts/make-tech-icons.py`, never by hand, in one style:

- a flat, bold object that says what the item does, known at 48 pixels and in grey, its parts edged by a dark line 3 wide,
  lit from the upper left, and clear of the picture's edge by 2 pixels at least (the script refuses one that is not);
- steel, and one accent a family in three tones: defence red, stores and crew green, drive blue, sensors and stealth
  mauve, farming and water teal, industry peach, power sapphire, computers and chips pink, yards and ports lavender;
- a facility stands on a slab of ground, and a skill does not;
- full is the same object grown, more of it or finished, with gold on what it is for, not the start recoloured.

To add one, write its function under its ID and family, run the script with a folder for its contact sheets, look at them
at both sizes and in grey beside what it may be taken for, and commit the pictures with the script. It needs Inkscape,
which the development shell does not have; a build does not, as the pictures are committed. The `data` suite takes
the items from the trees the windows draw (`MakeShipTree`, `MakeStationTree`, `MakeRegionTree`) and the kinds of facility,
and fails for one without both, or with one of another size.

### Saves

The shell's saves (the quick save and load, and its saves screen) hold the world, and the client adds its section,
`Manifest.Client`: the player and the next journey's settings (`ClientState`), a binary archive at
version 1, with the player as the save's `manifest.player` detail. A save with no such section is
not the client's and is refused before anything of the world is replaced. The model is made again
from the loaded world and the section once the load is done, so no edit not yet sent, nor an auto-dock,
outlives the world it was for.

### Server play

`--connect <host:port>` and `--token-file <file>` play on a [dedicated server](server.md) as the
token's actor. They are the client's own, taken off the command line as `--scenario` is, which is
then the server's and refused beside them. The token is read from the file, never an argument, so
it is in no process list. The key is pinned from the [server list](server.md#connections-are-sealed)
(`Host::DefaultServers`) as the console's `connect` pins it, and an endpoint the list does not name
is refused before anything is sent. Connected, the client hands the shell no `Host::Game`: the
shell runs its own world, physics alone, the content still mounted, and the server steps the game's.

The model is made over the `Remote::Client`. `Refresh` polls it, takes the newest snapshot and the
reply answering the request it waits on; each action is the same payload, sent with `Retry` under the
model's own next sequence rather than given to `Requests::Admit`, as the welcome's actor;
`FastForward` takes nothing. The payload types are
registered by the model, since no world of the game's registers them. An action before the welcome
or after the closing is refused `NotAuthorised` before it is sent.

As its UI opens, before the connection is first polled, the client gives it the world content of its
shell's file system (`Host::DescribeWorldContent(shell.Assets())`): the package and the player's
mods that hold world content. A server whose world content differs is refused
([the content check](server.md#the-content-check)), and a player's cosmetic mod, holding none, does
not count.

The player starts as they do locally, from the start screen or the console's `found`: a principal's
token sends `provision` for itself alone ([D-122](decision-ledger.md#d-122)), the player's name
being the token's, and the ship's name the player typed, which every snapshot carries
([D-123](decision-ledger.md#d-123)). While connected:

- the saves refuse, saying the world is the server's: `WriteSave` and `ReadSave` throw, so nothing
  is saved or loaded;
- the flight panel hides its fast-forward toggle (`Screen::connected`);
- a closed connection shows why in the status line, in the player's words
  (`manifest.closed.<reason>`, one key for each of Jettison's `Net::Reason`s); a server refused for
  its content shows `manifest.closed.content`, `{0}` in every language, the package
  `Host::ContentDifference` names in Jettison's English words.

A snapshot comes at most once a second (`kSnapshotInterval`), so the status line may say a request
is done before the screen shows it; the screen catches up at the next snapshot. On lavapipe the
first after the founding was seen to take about four seconds.

**Reconnecting.** The model keeps each request it sends until it hears it complete or refused, and
numbers them itself from the first welcome's sequence, in the `Remote::Outbox` the [terminal
UI](console.md#connected-to-a-server) keeps too. A connection lost after a welcome, closed, timed out
or the server shutting down (`Remote::Redials`), is dialled again with the
same token, its key pinned from the server list again, no more often than once a second
(`kRedialInterval`), until it is back. Meanwhile the status line says so
(`manifest.reconnecting`), and an action is kept, not sent. Once welcomed again, the model sends
what it kept, oldest first, under the sequences it first sent them with. The server's [request
ledger](glossary.md#request-ledger) answers a sequence it admitted as that request, so nothing runs
twice ([D-125](decision-ledger.md#d-125), [D-126](decision-ledger.md#d-126)). A refused request is
not sent again. A refused connection (its credential, key, protocol or content), a full server or a
message the server closes on is not dialled again: the status line says why, and an action is
refused `NotAuthorised`, as after any closing. So is a dial that cannot be made, such as one to an
endpoint the server list no longer names, which the log reports.

```bash
manifest-token --tokens tokens.yaml issue principal Ada --email ada@example.org > ada.token    # the server's operator
manifest_client --connect 127.0.0.1:47720 --token-file ada.token --run '@2s found "Ada Freight" "Long Shot"'
```

### Flying on a server

A ship flown on a server is predicted (L81; Jettison's [prediction](../../jettison/docs/simulation.md#prediction)).
The model over a connection is given the content to make its world from (`ClientModel::Contents`, the
scenario's set for the welcome's `scenario`); with none it predicts nothing.

- **The helm.** `AtHelm` holds while the server's [Flights](server.md#a-sessions-life) come, none
  missing for a second (`kFlightLapseSeconds`), and say the session steers: a Flight that says another
  of the actor's sessions steers ends it at once, so a watching frontend shows no helm. `Pilot` and `Fly` send as they do locally, the time
  the predicted world's, and push the same controls into it from its next step.
- **The predicted world** (`Prediction`, made at the first Flight of the ship chosen in a
  station's frame, and again for another ship): `Travel::AttachSpace`, that station alone (`OpenStation`) and the ship
  (`Fleet::Embody`), at its helm, so a save a step costs little. Each Flight's berth is put on the ship
  (`Remote::FlightDocking`: its stage, its berth by number and the berth's state; L84), so the docks lift it
  off and clamp it as the server's do; one queued is kept out of the platform's queue, which in a world of
  one ship would give it a berth at once, until a Flight gives it one. It joins at the Flight's step
  (`SimWorld::StartAt`) and steps through `Sim::Predictor`, made again at each join, and only as a
  stepper steps it (`Sim::Stepper`): `Prediction::Step` is its step, and `Prediction::Seconds` paces it,
  the simulation seconds to the target step, a fraction of one past what is shown (`Alpha`) left over.
- **The lead.** It runs ahead of the newest step heard by the lead: the steps from the server's step,
  as estimated when a `Fly` was sent, to the step it completed at, the mean of the last twenty, capped
  at 320 ms (`kMostLeadSeconds`, 19 steps), and the cap until the first is heard. The server's step
  now is the newest heard plus the time since at the server's rate, measured over the last second of
  Flights, so the server's `--speed` and its catching up are followed, not the wall clock.
- **Corrections.** Each Flight is compared with what was predicted for its step; beyond 5 cm, 2 cm/s or
  0.5 degrees (`kCorrectMetres`, `kCorrectMetresPerSecond`, `kCorrectDegrees`), a tenth of the landing gear's way
  (`kCorrectGear`), or at another stage with its berth, the world goes back to it, takes the server's motion and controls and runs again
  (`Predictor::Correct`). A step run again since is not compared; one the predictor does not keep, ahead of it or older than its window, is
  joined at. The server's ship is the truth: a `Fly` late at the server, or one the server's docks
  overrule, is pulled back.
- **The other ships** in the Flights are not predicted: `Prediction::Near` interpolates them a
  Flight's interval behind the server's step, in the axes of the station as it was at each Flight's step. The station
  orbits hundreds of metres a step, so a ship is drawn on the station as shown, never at its place in the frame.

Measured over an in-process server 150 ms each way, give or take 10, one Flight in twenty lost
(`client_model`, 2026-12-11): the lead the round trip needs is a step or two past the cap, so the cap
holds it at 19 steps and a `Fly` lands a step or two late; 30 to 33 corrections and one join over a
flight of about 20 s (L84), none in the docks' lift once the Flights show it, flown hands off, nor once
both ships are clamped; the worst gap at a compared step 0.3 to 1 m, where a late `Fly` changes the flight
or a landing by hand clamps the two ships a few steps apart; and the ship settled on its pad where the
server's is. At 100 ms each way the lead measures 15 steps: the round trip's 12 and the loop's own
steps.

The window shows the predicted world while there is one (`ClientGame`, Jettison's `Shell::Show` with
`App::ShownSteps`): the shell's stepper steps it at `Seconds` and through `Step`, at most eight steps a
frame, so a join's catching up spreads over a few; a correction or a join resyncs its snapshots
(`Shell::Resync`); and the session's world is shown again when the helm is left or the Flights stop. The
shell holds the prediction (shared) while it shows it, so the model may drop it first. The HUD and
`HelmView` read the predicted world (`ClientModel::Fleet`, `ShipEntity`, `StationEntity`); the
ships near it are not in it, so `HelmView` draws `Prediction::Near` as it draws a local world's, each
one by its dock hull's look, firing what its `ShipMotion` says, placed (`Scene::PlacementComponent`) on the station's
proxy, and drops one when the server's Flights stop naming it, as it leaves 10 km. The client's content loader is the server's scenario
over the shell's own assets, which the server's welcome has checked are its. A console line at
`@<seconds>s` runs at the shown world's time, which jumps to the server's as the flight is shown.

### Choosing a server

Started with no `--connect` and no `--scenario`, the client opens on the server picker (`servers`).
Its model is `Manifest::Client::ServerPicker` (`client_model`), with nothing of the UI in it. It lists
the servers of the player's [server list](server.md#connections-are-sealed),
`$XDG_CONFIG_HOME/manifest/servers.yaml` (`Host::PlayerServers`), that hold a name and a token beside
their pinned key ([D-128](decision-ledger.md#d-128)): the console's format with two fields added, so a
list without them reads as it did.

- *Save* adds a server, or replaces what the list holds of its endpoint: its name, its `host:port`,
  its public key as its operator gave it, and the player's token. With no key, the list must pin one
  for the endpoint already, as the build's may (`share/manifest/servers.yaml`,
  `Host::ShippedServers`); the first save copies the build's list into the player's, so its pins
  stay. The list is written whole and durably (`Remote::WriteServers`), its owner's alone (0600) from
  the moment it is made, in a directory made private (0700) if it is new.
- *Remove* takes the server's name and token out of the list and keeps its pinned key.
- *Connect* dials the server as `--connect` does (`Client::Dial`), its key pinned from the list as
  the console pins it, with the token the list holds. The picker stays until the server's welcome; the
  start screen follows, or the company's once the player has one, and server play goes on as above, a
  lost connection dialled again with the token the list holds then. A connection closed before its
  welcome, for its credential, key, content or anything else, is dropped, and the picker says why in
  the closing's words (`manifest.closed.<reason>`).
- *Play here alone* plays the world the shell started: `stargates`, the default, as the picker opens only
  with no `--scenario`. A connection still waiting for its welcome is given up.

What the picker refuses before anything is sent its status line says in the player's words
(`manifest.servers.refused.<reason>`): no name, an endpoint that is not `host:port`, no token, no key
pinned and none given, a pinned key that is not one, and a list that cannot be read or written. A host name is looked up without
holding the frame, and one that does not resolve closes the connection, said in the same line. The log has the details, the list's path among them, and never a token. The
token is typed into a password field, never shown after, and kept in no save, crash report or log:
only the list holds it.

A shell's world is fixed as it starts, so a server picked leaves the local world the shell started
going on unplayed, and the saves refuse while connected, as with `--connect`. Once a server is
connected, the picker is not shown again in that run.

### The scene

The package's `scene/main.yaml` holds a camera, a lamp and the cooked hauler, `hauler-a` (from the
[art source tree](art-standards.md#the-trees)), which the shell draws behind the screens, by meshlets
where the device has mesh shaders, until the stations and ships are drawn
([kanban](kanban/README.md#the-graphical-client)). The engine's
render test needs the lamp: it checks that a frame's light clusters list a light. The client changes
no scene, so nothing waits on `Shell::SceneReady` yet; a jump's effect will hold on it while the new
system's models load ([kanban](kanban/README.md#the-graphical-client)).

### Checks

| Suite | What it checks |
| --- | --- |
| `client_model` | The first loop through the model: provisioned at Phestos, a nameless ship refused and then the ship named, two totes of furs bought and loaded, flown to Briseis with fast-forward, unloaded and sold for more; the journey's bounds, a refusal made before sending, and the save's section restored. A test pilot with no window (flight-assist demands in 127ths, test code only) takes the helm at Phestos, undocks, flies out past the station's reach with fast-forward passing nothing, and back, asks for a pad with `Travel`, lands on it by hand and is clamped; and over an in-process server 150 ms away each way, give or take 10, losing one message in twenty, off its berth (lifted by the docks hands off, nothing corrected once the Flights show the lift), 100 m out and back and onto its berth by the client's `Pilot`, its world holding the one station, its Flights holding Bea's ship, its lead within the cap, corrected on the way and settled within 5 cm of the server's ship, clamped on the server's berth with nothing corrected once both ships are, its world stepped as the shell steps a world it shows, the HUD's readout holding the berth's distance and, clamped, every limit met; a prediction only refreshed never running ahead of the server, each Flight joined at, and stepped through itself leading by the lead, its Flights compared rather than joined at; the pilot's controls sent when they change, once a second and no oftener; an auto-dock refused away from the helm and docked, the helm left to the docks, taken back on the way in with the berth kept and the landing the pilot's, then given again and flown in to the pad by the docks; of two models of one player, only the one that steers at the helm, until the other takes it. `PilotInputTests`: a keyboard, a gamepad and a HOTAS that ask alike send the same controls (the hardware itself is a manual check: GLFW's null platform has no joysticks), the dead zone, the assist, view and auto-dock buttons and a rebinding; invert, the scales, the dead zone and the curve; the held throttle frame by frame on a fake clock, ramped at a trigger's depth, held on release, stepped, stopped, held at 0 when a ramp crosses it and clamped; the absolute throttle and its invert; the helm's settings written and read back with the file's other keys kept, each bad value its default with a warning, and a file that does not read kept aside; and the controls screen's steps held within their bounds. `SkillTreeTests`: a tree placed with no two items in a cell, each past what it needs, and its lines in lanes of their own; the ships' tree's states, needs and each refusal known before it is asked for, each system bought from it and what it changes, alone and over an in-process server; its price by the station's share and refit docks, a quote that has moved refused; the stations' tree for one docked there and for the operator, its goods short and then held, an upgrade bought and the share posted; and a region's: nothing of one the player does not govern, then ranks and facilities queued on each other, taken out again, each reason one cannot be, plants counted and work shown, alone and over a server on which another player sees none of it. `CabinPagesTests` and `ChartsTests`: what each page of the cabin's screens reads at each stage of a flight, what a button and the next-page input choose, what a screen on automatic shows, and which warning is on which screen; the scope's berth, ships and drift by the ship's nose; and the map docked and on the way, made again as the leg changes. `GalaxyMapTests`: the systems in their places with the stations the routes have and no others; lanes side by side to their own planets; a pair hauled out by its gates' two fares, an expedition's pair once open; the way over the quote's gates; a ship further along at each leg of a journey, and gone from the map with the ship; the view zoomed about a point; and names off each other, the marks and the lines. `FleetTests`: every action, quote and view of the ship chosen, the first until one is and once it is sold; the helm left as another is chosen, asked for or held, and a landing the docks have kept; each row's state, journey, needs and what binds it; and over a server three ships, another chosen at the helm and predicted, the one chosen sold from under its pilot, and one trading by its policy meanwhile. `ShipLookTests`: every ship's cabin with lamps and their switch before the pilot's eye, and a look with none refused; the ports the package's look fires for each push and turn, a nozzle's warming and cooling at any frame rate, and a look file read, a hull's own before the default's, and each bad value refused; and over a server, what another's ship fires seen as the server's world has it, climbing, turning and coasting, and nothing from a ship clamped to a berth, whatever its pilot asks. `BindingsTests`: what each row lists, what a cell takes, an axis's other way, a vector's other axis and the other devices kept, an input taken off another control, or shared by the helm and the free camera, the console's controls changed in both contexts, and the defaults put back. Then over an in-process server: nothing sent before the welcome, the company founded as the token's principal with a Japanese ship's name seen in the snapshot, a tote bought and seen held, and the server's stop shown as `Shutdown`; a server whose world content is not the client's (the compressed copy's) refused, naming the package, with nothing sent; and over a server restarted on its port, a refused request dropped and not sent again, a buy whose completion was lost sent again and run once (held once, paid once, the ledger at the next request), one made while reconnecting sent once back, and a server that no longer takes the token not dialled again (`BadCredential`). The server picker: a server saved with its token, the player's list made theirs alone (0600, in 0700 directories) with the build's pins kept, renamed, removed with its pin kept, and each refusal made before anything is written; connected to an in-process server as the token's player, a token the server does not take closed `BadCredential`, and an endpoint not saved, a host that does not resolve and a key that is not one refused; no token in the log. The owners': in the governance world a port started, refused `SiteTaken` to a second company, another started and abandoned, its goods delivered and the port built, its docking fee, premium and a denial applied together, a denied booking refused `NotAuthorised` and, allowed, booked at priority at the quote's cap and cancelled, and a wage tax applied; in the stargates world a gate's fare and a public venue's fees applied, and its terms refused `NotBookable`. The owners' screens' rows over the governance world: a port started, refused a second company, abandoned, supplied and built, a venue's fees and terms applied together, a quote denied and then booked, the booking seen by the venue's owner and not its company, and a wage tax; over the stargates world a gate's fare and a public venue's arrears. The frontier over the governance world, an extraction refused `Closed` before any port, `NotAuthorised` once another company holds the exclusive concession and `WrongVenue` for a haul to another region's port, then started and equipped, a colony refused a blank name and a second company, supplied and founded; an expedition over the stargates world funded, refused as the command refuses it, equipped, refused `Closed` before its gate is worked and launched; a tender's bid and its replacement with influence paid; a tank exchange, refused while every tank is full; and a public port's operation bid, sealed to its company, replaced, clamped and refused past its close; and freight (L92): a post, another company's sealed bid, replaced, withdrawn and placed again, its award, the carrier's collection and its delivery by the second company, each company's rows at each stage (the shipper seeing no bid), and a post cancelled, its actions refused to the wrong company; and another market's report bought at the price the screen shows, an own venue refused. A dry dock's window: each hull's price at the station's share, every reason a ship is not sold held to the command's own refusal, and over a server a ship sold from under its pilot, the helm and the prediction gone with it and the next ship flown. Over a server, the landing gear drawn up and put out with nothing corrected, put where the server has it when that differs, and seen on a ship near by |
| `client_screens` | Each good, hull, place and organisation of every shipped scenario named in every language, and no ID in any text of any screen in any of them, with the stargates world's screens shown in turn and its lists in the names' order. Every screen loaded over a started world with nothing RmlUi or the string table counts as a problem, the start giving way to the company's, which shows the ship by its name, the navigation, the controls screen stepping a setting at a press, and its table of inputs remapped in all four languages (a cell listening, another device's input passed over, the input taken from the control that had it, Escape and *Cancel*, the defaults put back), the texts that name a control's input following a remap, and every control a text names there being one, the flight panel shown under way, the helm's panel shown while the helm is held, with its limits met when clamped, and the HUD with every group apart from the others and the panels in each language at 1280x720, 1920x1080 and 2560x1080, the panel's readings back while it is off or under a screen, with the ship's name, the acceleration, a price and the time of day in English's and German's forms; then every screen again in French, German and Japanese, every translation taken. The server picker shown first, listing a saved server by its name and endpoint, a save with nothing typed refused in English, every language's words taken, and *Play here alone* giving way to the start screen. The owners' screens over the stargates world: no station at first, a fare, a docking fee and a wage tax pressed and applied, a port refused for its cost in the player's words and then started, and the stations, ports, regions and travel screens in French, German and Japanese. The frontier, expeditions, market, ports and service screens over the governance world: an extraction refused `Closed`, a colony with no name refused and a fund with nothing filled in refused, each in the player's words; a tender's total pressed down and its influence up and sent, the bid the world's; a public port's share pressed up and bid, and replaced; a tank exchange answered; and each of those screens in French, German and Japanese; and the freight screen: another company's post listed, its fee stepped and bid on and replaced, one's own post cancelled, the contract awarded and collected from the carrier's buttons, and the screen in every language; and the market screen's price reports, one bought with a press, in every language. The skill trees opened and closed by their key, a key the player gives them, every screen's button and *Back*, over a screen that comes back on its tab and at the helm, a system refused for its price and then bought, a picture shown and initials for one missing, a region's project queued and cancelled from its buttons, its development policy turned on and off with its limit changed and a refusal said, a station's share set by its buttons and by both screens' sliders and applied, and every item of the three trees in every language. The galaxy panel opened and closed by its key, zoomed, panned and gone about by the mouse, the keyboard and a gamepad, a station without a gate refused, short air warned of, a journey set out on and followed, and every mark named in every language. `ThrustersTests`: a ship's ports in a scene, each plume and puff as dense as it fires, none for a still ship's trim, and each nozzle warming alone. `BuggyViewTests`: the buggies on each station keeping to its decks and off every pad and pole, calling on a docked ship alone, leaving as it is let go, and bringing and taking crates. `StationViewTests`: the pads, their signs and clamps. `CabinScreensTests`: the cabin's three screens made and taken away with their ship, each drawn again only as what it shows changes, each turned through every page and kept, the right one to docking by itself, a warning on every page, every page's words and widest figures fitting in every language, and a pilot who sees nothing but them undocking, flying off, asking for the berth, coming back over it, warned of a landing too fast, slowing and docked. `CockpitTests`: a button for each page under the pilot's eye, on its own screen; a screen turned by key and by a click on its button at the bottom of its travel, the throttle held through it and the page kept; and a pilot with the marks alone over the view turning to the waypoint and flying to it, the engines' page brought up by the pad, a hard contact said on the glass and on every screen; the cabin's lamps turned by key and a click on their switch, kept, and silent from outside; and the landing gear worked by key, pad and a click on its lever, on the ship's model, and left alone docked. `ShipSoundsTests`: the ship's sounds mixed with no device, sample by sample: every sound's way to the pilot; silence with no ship and no power; the drive on and off, gentle, settled and hard, and on small speakers; thrusters, clamps, knocks, the landing gear and warnings, each heard as it comes and none clipping all at once; a flight from berth to berth the same from outside as in the seat; and another ship passing 30 m off at full burn, which changes no sample. `HelmViewTests`: the helm's scene over a stub shell, the cabin of every ship seen lit and lights in the flown one's alone, the flown ship and another in sight each drawn by its look at its place, the other's engines lit and the flown's cold, and nothing of either left when the helm is. A ship bought at a dry dock and sold back from the stations' window, kept once and then confirmed, and every reason it gives in all four languages. `VideoPanelTests`: the video screen over a shell with the engine's settings: opened with no company and over any window, worked by mouse, keyboard and pad, a change on trial kept, put back, timed out and never in the file before it is kept, soft shadows under ray-traced shadows and chosen for the next start, a processor and a card without rays told why, and the presets |
| `client_strings` | Every key English has, the engine's (read from its assets alone, too) and the client's, in French, German and Japanese and no key beyond them; each text naming English's placeholders and data expressions, and a key with plural forms holding those its language's rule needs (Japanese only `other`). The engine's `numbers.*` forms are its own, each language's (a 24-hour clock names no am or pm), and the engine's ui suite checks them. A failure names the language and the key |
| `client_smoke` | The engine's render test sequence played by the client offscreen on lavapipe (`client-smoke.sh`): its save and load carry the client's section, its piloting stages provision the player, take the helm, undock, fly the ship 30 m up and, in the second, bring it back to its pad by `Travel` and leaving the helm (`DriveSmoke`); and its game UI stage buys a tote at the market's first ask through the screens, provisioning first if the piloting stages have not; where lavapipe has mesh shaders, a model that falls back to the indexed path fails it |
| `client_serve` | Server play end to end (`client-serve.sh`): `manifest --serve` on a new trading world and an ephemeral port, the client offscreen on lavapipe founding "Ada Freight" and its ship "Long Shot" with `found`, reading the ship's name on the company screen, buying a tote with `press buy-0` and reading it held; the server stopped with SIGINT and started again, a second run, given no server, lists the server saved in the player's list with their token, connects to it from the server picker, and reads the ship's name and the tote still held, then takes the helm, reads the HUD over the predicted flight and undocks; no log holds the token |

## Using it

```bash
build/clang-debug/source/apps/client/manifest_client               # the server picker
build/clang-debug/source/apps/client/manifest_client --scenario governance
build/clang-debug/source/apps/client/manifest_client --connect 127.0.0.1:47720 --token-file ada.token
```

It is built in every preset with the engine's presentation (`MANIFEST_BUILD_CLIENT`, off in
`clang-notui`).

## Limits and open work

- The content mounts as `base`, not `manifest`, so an overlay that `requires: manifest` does not
  mount in the client.
- It is not in the [bundle](glossary.md#bundle) yet.
- Connected from the server picker, the local world the shell started goes on unplayed, and the picker
  is not shown again in that run.
- The names are first drafts, for native readers to correct. Japanese lists go by code point: kana before
  kanji, and the kanji in no order a reader would look for.
- A freight post offers every good the market lists, not those held alone; the bid steps by a hundredth of the most fee, and no NPC carrier bids on freight yet ([D-179](decision-ledger.md#d-179)).
- The galaxy panel's, the fleet screen's and the video screen's own keys and buttons cannot be changed.
- The ship chosen is one setting, not one a server: after a session in another world it is the first ship again.
- The fleet screen tells when a cruise or a lane ends, not when a journey over several does: no snapshot has that.
- An expedition is funded from three lists, not picked on the [galaxy panel](#the-galaxy-panel). A tender's bid cannot be withdrawn, nor an expedition cancelled, extended or its cap
  raised, nor a pair's bans and outages set, in the client; the console does those.
- A homeworld cannot be founded in the client: a region is governed there by buying it. Nor is one founded on a
  generated world offered to be settled there: the console's `concession colony` starts it.
- In French the station's name over the cabin's map can be missing until the page is turned away and back
  ([L124](kanban/03-done/graphical-client/p0-ft-l124-a-diegetic-cockpit.md#built)).
- A hull's slide along a deck has no scrape, only the knock as they meet.
- The Japanese font is one weight, Regular.
- What is still to come is listed in [the graphical client](kanban/README.md#the-graphical-client).

## Source

- `source/apps/client/main.cpp`: the program, `--connect` and `--token-file` among its options;
  `ClientGame.h`, its screens on the shell.
- `mods/manifest/ui/manifest/` and `mods/manifest/scene/main.yaml`: the documents and the scene.
- `source/apps/client/HelmView.h` (the helm's scene and cameras), `Thrusters.h` (plumes, puffs and warm nozzles),
  `BuggyView.h` (the buggies' roads and rounds),
  `include/manifest/client/ShipLook.h` (the look files) and `include/manifest/client/PilotInput.h`,
  `CabinPages.h` and `Charts.h` (what the cabin's screens read), `CabinScreens.h` (their documents), `CabinButtons.h` (their buttons), `CabinLamps.h` (the lamps and their switch), `ShipSounds.h` (what the pilot hears),
  `StarLines.h` (the lines the scope, the map and the galaxy panel draw),
  `Bindings.h`, `HelmReadout.h`, `HelmSettings.h`, `HudMarks.h`, `ShipCameras.h` (the helm's input, readout, settings, the HUD's marks and the views), `Prediction.h` (a ship flown on a server, predicted).
- `source/apps/client/tests/ScreensTests.cpp`, `StringsTests.cpp`, `client-smoke.sh` and
  `client-serve.sh`: the screens check, the languages' check, the smoke run and server play.
- `mods/manifest/strings/<tag>/`: the four languages' tables; `source/apps/client/Names.h`: the names read
  from them, tested by `tests/NamesTests.cpp`, in `client_screens`.
- `source/apps/client/include/manifest/client/ClientModel.h`: the model; its suite is
  `tests/ClientModelTests.cpp`.
- `source/apps/client/include/manifest/client/SkillTree.h` and `mods/manifest/ui/manifest/trees.rml`: the skill trees; its
  tests are `tests/SkillTreeTests.cpp`, in `client_model`.
- `source/apps/client/include/manifest/client/GalaxyMap.h`, `source/apps/client/GalaxyPanel.h` and
  `mods/manifest/ui/manifest/galaxy.rml`: the galaxy panel; its map's tests are `tests/GalaxyMapTests.cpp`, in `client_model`.
- `source/apps/client/include/manifest/client/Fleet.h`, `source/apps/client/FleetPanel.h` and
  `mods/manifest/ui/manifest/fleet.rml`: the fleet screen; its rows and the choice of ship are tested by `tests/FleetTests.cpp`, in
  `client_model`. `PadKeys.h` is a gamepad's way about it, the galaxy panel and the video screen.
- `source/apps/client/VideoPanel.h`, `source/apps/client/include/manifest/client/VideoScreen.h` and `mods/manifest/ui/manifest/video.rml`:
  the video screen; its tests are `tests/VideoPanelTests.cpp`, in `client_screens`.
- `source/apps/client/include/manifest/client/ServerPicker.h` and `mods/manifest/ui/manifest/servers.rml`:
  the server picker; its tests are `tests/ServerPickerTests.cpp`, in `client_model`.
- `source/game/host/src/Start.cpp`: `MakeGame` and `HostedServices`.
