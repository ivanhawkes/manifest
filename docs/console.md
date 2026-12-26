# The console and the terminal UI

The development console is how a developer or an administrator drives Manifest without a graphical
client. The terminal UI is mainly for administration, but it can also play the first loop: a
player's commands all run from it, while most
players play in the [graphical client](kanban/README.md#the-graphical-client). The console types
commands at a [hosted world](glossary.md#hosted-world), the same world a server runs, and reads
back what a player would see. It also drives the older [sandbox](glossary.md#sandbox) simulation,
and it can connect to a dedicated server as a player. The terminal UI, `manifest_tui`, puts the
console on screen in a terminal; it ships in the [bundle](glossary.md#bundle) as a plain remote
client. The commands live in a library apart from the terminal, so the
tests drive them as text with no screen at all.

## Concepts

| Term | What it is |
| --- | --- |
| The console | `Manifest::Tools::ManifestConsole`, a library of commands (`manifest_console`). It registers them with the engine's [console](../../jettison/docs/glossary.md#console) and draws nothing. |
| The terminal UI | `manifest_tui`, an [FTXUI](https://github.com/ArthurSonzogni/FTXUI) program that shows the console, its scrollback and a status pane, and keeps a transcript. |
| Sandbox commands | `generate`, `list`, `show`, `prices`, `plan`, `tick`, `skills`, `upgrade`. They play a local development simulation that no player shares ([the sandbox](sandbox.md)). |
| Hosted commands | `host`, `observe`, `tenders`, `provision`, `cargo`, `trade`, `cancel`, `report`, `travel`, `leave`, `service`, `fit`, `policy`, `route`, `refuel`, `insure`, `fees`, `terms`, `booking`, `port`, `found`, `buy`, `lobby`, `account`, `tender`, `freight`, `passengers`, `project`, `development`, `book`, `step`, `stop`. They drive one hosted world through its [admission](glossary.md#admission) and queries, as a player's client would. |
| Connected | After `connect`, the players' commands and `observe` go to a server instead, as the [token](glossary.md#token)'s [actor](glossary.md#actor). |
| A run | A `step` too long to finish at once. It goes on a slice at a time, beside the console, until it ends or `stop`. |
| The transcript | The TUI's record of every command and every line it printed, appended to a file. |

The sandbox and the hosted world never meet. Each has its own clock: `tick` moves the sandbox
and `step` the hosted world. There is at most one hosted world, the one `host` last started.

## How it works

The diagram shows who owns what. The TUI holds one console. The console holds the sandbox, at
most one hosted session and at most one connection to a server.

```mermaid
flowchart LR
    TUI["manifest_tui (FTXUI)"] --> MC["ManifestConsole"]
    Tests["console suite"] --> MC
    MC --> EC["Jettison DevTools::Console"]
    MC --> SB["Sandbox: Simulation, ProgressionManager"]
    MC --> HS["Hosted world: Host::Start session"]
    HS --> RQ["Command::Requests (admission)"]
    HS --> QO["Query::Observe"]
    MC --> RC["Remote::Client"]
    RC --> SV["manifest --serve"]
```

### What the engine's console gives

The engine's `DevTools::Console` tokenises a line (double quotes keep spaces), dispatches it,
keeps the history, completes the first word on Tab and holds a bounded scrollback with the
captured log. It registers `help`, `clear` and `vars` itself
([Jettison: the console](../../jettison/docs/ui.md#the-console)). Manifest binds no console
variables.

`ManifestConsole` adds its commands through one wrapper. It checks the argument count against
each command's limits and throws the command's own usage line otherwise. A command that throws
prints an error line, and the session stays usable. Numbers are checked against bounds: a
malformed or out-of-range count is an error, never a silent default.

### Content

The console is made on a content source, a package directory or a pack. `load [source]` reads
it through `Content::LoadContent` ([content](content.md)) and builds the sandbox's skill tree. A
failed load keeps the session as it was. A successful one replaces all configuration together and
discards the sandbox's universe. The source last loaded is also the one `host` starts the hosted
world from. The sandbox commands need `load` first; `host` does not, since `Host::Start` reads
the content itself.

### The hosted world

`host <scenario>` starts a world from the content and the [scenario](glossary.md#scenario)
through `Host::Start` ([the host](host.md)). A failed start keeps the world there was. A
successful one replaces it, and the old world's queued requests go with it.

Each player's command builds the same payload a remote client sends and gives it to
`Command::Requests::Admit` ([the hosted world](world.md)). It names the
[principal](glossary.md#principal) it acts for, since the console is a trusted harness; `provision`
acts as the administrator. Admission answers at once: refused, with its result, or queued. A queued
[request](glossary.md#request) runs at the world's next [step](glossary.md#step), and the next
`step`'s report prints its outcome.

```mermaid
sequenceDiagram
    participant D as Developer
    participant C as ManifestConsole
    participant R as Command::Requests
    participant W as Hosted world
    D->>C: trade buy Ada VenueKaupangr ItemFurs 2 ...
    C->>R: Admit(Ada, Manifest.Trade.Place, payload)
    R-->>C: Receipt: queued, order n
    C-->>D: Queued Ada's request 1 in order n
    D->>C: step
    C->>W: FastForward (runs the step)
    C->>R: Outcome(Ada, 1)
    C-->>D: Hosted world at step 2. Ada's request 1, Manifest.Trade.Place: Succeeded at step 1
```

| Console command | Request it admits |
| --- | --- |
| `provision` | `Manifest.Company.Provision`, as the administrator |
| `cargo load`, `cargo unload` | `Manifest.Company.Load`, `Manifest.Company.Unload` |
| `trade buy`, `trade sell` | `Manifest.Trade.Place`, a limit [order](glossary.md#order) |
| `trade consign` | `Manifest.Trade.Consign`, a [consignment](trading.md#consignment) |
| `receipt issue`, `receipt offer`, `receipt buy`, `receipt collect` | `Manifest.Trade.IssueWarrant`, `OfferWarrant`, `BuyWarrant`, `CollectWarrant`, a [warehouse receipt](trading.md#warehouse-receipts) |
| `forward sell`, `forward buy`, `forward accept`, `forward withdraw`, `forward deliver` | `Manifest.Trade.OfferForward`, `AcceptForward`, `WithdrawForward`, `DeliverForward`, a [forward contract](trading.md#forward-contracts) |
| `auction bid` | `Manifest.Trade.BidAuction`, a bid at an [auction](trading.md#auctions) |
| `loan ask`, `loan grant`, `loan end` | `Manifest.Trade.AskLoan`, `GrantLoan`, `EndLoan`, a [loan](trading.md#loans-against-receipts) |
| `credit` | `Manifest.Trade.OfferCredit`, a region's [credit](economy.md#credit) |
| `cancel` | `Manifest.Trade.Cancel` |
| `report` | `Manifest.Trade.BuyReport`, a venue's [market report](trading.md#market-observations) bought for the principal's company (`report [principal] <venue>`) |
| `travel` | `Manifest.Travel.Travel` |
| `service refill`, `service replace`, `service exchange` | `Manifest.Company.Refill`, `Manifest.Company.Replace`, `Manifest.Company.Exchange` |
| `fit` | `Manifest.Company.Upgrade` |
| `ship buy` | `Manifest.Company.BuyShip` (`ship buy <principal> <venue> <hull> [name]`), a [ship](companies.md#buying-a-ship) at a dry dock, at its price as the snapshot shows it |
| `ship sell` | `Manifest.Company.SellShip` (`ship sell <principal> <ship>`), one [sold back](companies.md#selling-a-ship) there |
| `ship rename` | `Manifest.Company.RenameShip` (`ship rename <principal> <ship> <name>`), a ship of the company's [named anew](companies.md#naming-a-ship) |
| `ship moderate` | `Manifest.Company.ModerateShipName` (`ship moderate <ship> <name>`), any ship named as an administrator, and its name locked to them: as the host, or connected with an administrator's token |
| `policy` | `Manifest.Policy.Set` |
| `route` | `Manifest.Policy.SetRoute` |
| `leave` | `Manifest.Travel.LeaveGate` (`leave <principal> <ship>`), a ship's clearance or place at a [gate](space.md#gates) given up |
| `refuel` | `Manifest.Company.SetRefuel`, `Manifest.Travel.CallFuel` |
| `insure` | `Manifest.Travel.SetInsurance`, `Manifest.Travel.ClaimInsurance` |
| `fees` | `Manifest.Company.SetFees` |
| `terms` | `Manifest.Travel.SetTerms`, a private venue's [booking terms](glossary.md#booking-terms): `terms <principal> <venue> <priority bps> [company]...` |
| `booking book`, `booking cancel` | `Manifest.Travel.Book` (`booking book <principal> <ship> <venue> standard\|priority <revision> <most>`), `CancelBooking`; `booking quote <principal> <ship> <venue>` prices both classes from the snapshot's fees and terms and sends nothing |
| `port start`, `port deliver`, `port abandon` | `Manifest.Company.StartPort` (`port start <principal> <site> <company>`), `DeliverPort` (`port deliver <principal> <site> <ship>`), `AbandonPort` (`port abandon <principal> <site>`), a company's [port](stations.md#port-construction); `port sites <principal>` lists the scenario's port sites, the port's cost and goods and each site's construction from the snapshot, and sends nothing |
| `port upgrade` | `Manifest.Company.UpgradeStation` (`port upgrade <principal> <venue> <offer> <tier>`), a tier of a [station's offer](stations.md#station-upgrades), bought by whoever directs its operator with goods their company holds there |
| `port bid` | `Manifest.Company.BidOperation` (`port bid <principal> <site> <company> <share>`), a company's sealed bid for a [public port's](stations.md#public-ports) operation, the share of its takings in basis points, 0 to 10,000, it would pay the region; `port sites` shows each station's upgrades and each public port's operation, run by its region, tendered until a step, or run by a company at its share, and the bids of the principal's companies. Connected, the views read the server's scenario's content |
| `concession start`, `deliver`, `colony`, `supply`, `abandon` | `Manifest.Company.StartExtraction` (`concession start <principal> <region> <company> <venue>`), `DeliverExtraction` (`concession deliver <principal> <extraction> <ship>`, its equipment, or once it works its robots), a company's [extraction project](economy.md#frontier-concessions-and-extraction); `StartColony` (`concession colony <principal> <region> <company> <name>`), `DeliverColony` (`concession supply <principal> <colony> <ship>`), `AbandonColony` (`concession abandon <principal> <colony>`), a company's [colony](economy.md#a-companys-colony); `concession state <principal>` shows the running clock, each region's deposits and concession, each extraction project and each colony, with how far its world is terraformed, a claim's deposit and deadline and a colony's short days, from the snapshot, and sends nothing |
| `expedition fund`, `fund-public`, `deliver`, `launch`, `cancel`, `extend`, `raise` | `Manifest.Company.FundExpedition` (`expedition fund <principal> <company> <venue> <jump point> <system> [jump point]`, with no target jump point to a gate site of its own, a rival pair's; `expedition fund-public <principal> <region> ...` a region's government's, L88), `DeliverExpedition` (`expedition deliver <principal> <expedition> <ship>`, its equipment from a ship docked at its venue), `LaunchExpedition` (`expedition launch <principal> <expedition>`), `CancelExpedition` (`expedition cancel <principal> <expedition>`), `ExtendExpedition` (`expedition extend <principal> <expedition>`), `RaiseExpeditionCap` (`expedition raise <principal> <expedition> <credits>`), a company's or a government's [stargate expedition](space-plan.md#settled-rules-l09); `expedition state <principal>` shows what one costs and needs and each expedition, its sponsor, phase, deadline, terms and running times, from the snapshot, and sends nothing |
| `found` | `Manifest.Company.Found` |
| `buy` | `Manifest.Company.Buy` |
| `lobby` | `Manifest.Company.Lobby` |
| `tender publish`, `cancel`, `bid`, `withdraw`, `deliver`, `abandon` | `Manifest.Procurement.Publish`, `Cancel`, `Bid`, `Withdraw`, `Deliver`, `Abandon` |
| `freight post`, `cancel`, `bid`, `withdraw`, `collect`, `deliver`, `abandon` | `Manifest.Freight.Post`, `Cancel`, `Bid`, `Withdraw`, `Collect`, `Deliver`, `Abandon` ([freight contracts](trading.md#freight-contracts)); `freight list <venue>` sends nothing |
| `passengers board`, `putoff` | `Manifest.Travel.Board`, `PutOff` ([passengers](travel.md#passengers)); `passengers list <venue>` sends nothing |
| `project queue`, `project cancel` | `Manifest.Procurement.Queue`, `CancelProject` |
| `development` | `Manifest.Procurement.SetDevelopment` |
| `tax` | `Manifest.Trade.SetWageTax` |
| `quota` | `Manifest.Trade.SetQuota` |
| `wage` | `Manifest.Trade.SetMinimumWage` |
| `income` | `Manifest.Trade.SetBasicIncome` |
| `fare` | `Manifest.Travel.SetFareScale` |
| `haul` | `Manifest.Company.HaulMoongate` |
| `fines`, `forgive` | `Manifest.Travel.SetFines`, `Forgive` |
| `ban` | `Manifest.Travel.SetBan` |

The commands' rules belong to their modules: [companies](companies.md), [trading](trading.md),
[travel](travel.md), [stations](stations.md), [policies](policies.md) and
[governance](governance.md).

`observe [principal]` prints `Query::Observe`'s [snapshot](glossary.md#snapshot-query) for that
principal, or for the administrator with none. It shows the company's credits and holdings, its
[social score](companies.md#the-social-score) with its marks and every other company's score, each
ship (its name, dock, journey, hold, systems, fuel, policy, job, route, booking, cargo, passengers, opened totes, life support),
resting orders and sealed bids, then the player's [market reports](glossary.md#report-market), live or stale
with their age and each with its venue's posted fees and any booking terms, the player's own tenders (every one, to the host) and [freight contracts](trading.md#freight-contracts) (those it ships, carries or has bid on, and, with `freight list`, the open ones at a venue; its own sealed bid is among its bids, no other's), and every region with its governor, condition, [corruption band](governance.md#what-players-see-of-corruption), wage-tax rate and, to its governor and
the host, its treasury, development policy and project queue, then every gate with its operator and fare scale, every public port's operation with the bids of the principal's companies, and the open bookings at the venues the principal operates, any company's. `book <venue>
[item]` is the host's development view instead: every resting order at the venue, by item, asks
then bids, best price first, with its owner ([D-095](decision-ledger.md#d-095)).

### A run of steps

`step [count|time]` takes a number of steps or a span of simulation time such as `90s`, `30m`,
`6h` or `4d`, at most 60 days. A step is 1/60 s of simulation time, so `4d` is 20,736,000 steps.
Stepping that many one at a time would hold the console for minutes, so a step goes on beside the
console:

- The world is advanced with `SimWorld::FastForward`, which passes over
  [quiet steps](glossary.md#quiet-step) to the same state stepping would leave
  ([fast-forward](glossary.md#fast-forward)).
- It works for at most a 50 ms slice at a time (`kSlice`). A step that ends within one slice
  reports at once. A longer one answers with where it goes, and the frontend's `Poll` carries it
  on, a slice a call.
- Between slices the console reads commands. `observe` works mid-run, and a request queued then
  runs in the next slice.
- The run ends when it has taken its steps, when a ship's journey that was under way during the run
  ends, or on `stop`. Each prints the same report: the step reached, the journey that ended, and
  the outcome of every request admitted here that has run.

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Idle: step done within one slice (report)
    Idle --> Running: step longer than a slice
    Running --> Running: Poll (one slice)
    Running --> Idle: steps taken, a journey ended, or stop (report)
    Running --> Idle: an error (Stepping ended at step n)
```

While a run is under way, `step`, `host` and `connect` are refused.

### Connected to a server

`connect <host:port> <token>` plays on a dedicated server ([the server](server.md)) as the
token's actor, pinning the server's key from the
[server list](server.md#connections-are-sealed); an endpoint the list does not name is refused,
and a server that does not hold the pinned key ends in `Disconnected from ...: key mismatch.`. It
checks the server's world content against its content source's, mounted as the server mounts its
package ([the content check](server.md#the-content-check)): a server of other content ends in
`Disconnected from ...: <difference>.`, naming the package, such as `This client's 'manifest' 0.0.1
is not the server's: its world content differs`. A failed connect keeps the connection there was; a
new one replaces it. While connected:

- The players' commands drop the principal argument, since the actor is the token's.
  `provision` keeps its principal: a player's token provisions only its own, once
  ([D-122](decision-ledger.md#d-122)), an administrator's anyone.
- Each is sent to the server (`Sent request 1 to the server.`). `Poll` prints the server's
  replies: the welcome, each request's receipt and outcome, and why the connection closed.
- `observe` takes no argument and prints the latest snapshot the server sent.
- `tenders <venue>`, `freight list <venue>` and `passengers list <venue>` ask the server to send that venue's tenders,
  its open freight contracts or the parties waiting there, printed once a snapshot holds them; `observe` then shows them too.
- `step` and `book` are refused: the server steps its own world, and the book is the host's view.

The console keeps each request it sent until it hears it complete or refused, and numbers them
itself from the welcome's sequence. A connection lost after its welcome, closed, timed out or the
server shutting down, is dialled again at once with the same token, and again each time a dial
times out, until it is back or `disconnect` ends it (`Lost the connection to ...: shutdown;
reconnecting.`). A request made meanwhile is kept, not sent (`Kept request 4: it is sent once
reconnected.`). Once welcomed again, every kept request goes to the server under its own sequence,
oldest first (`Sent request 2 to the server again.`). The server's [request
ledger](glossary.md#request-ledger) answers a sequence it admitted as the request it named, with
its first result when it has run, so a resent request never runs twice; one the server never kept
is admitted then, in order ([D-125](decision-ledger.md#d-125), [retries across
reconnects](server.md#retries-across-reconnects)). A refused request is not sent again. A credential,
key, content or protocol the server refuses, a full server or a message it closes on is not dialled
again: the connection ends, and its line names the requests not heard complete
(`Requests not heard complete: 3, 4.`), as `disconnect` and a `connect` that replaces it do.

`disconnect` leaves the server; the world goes on without the player. The local hosted world, if
any, is untouched by all of this.

### The terminal UI

`manifest_tui` makes a full-screen FTXUI loop around one console. On start it prints a greeting
and runs `load`. The left pane is the console's scrollback, coloured by kind and log severity,
over the input line; its prompt shows ✔ or ✘ for the last command. The right pane shows the
session's age, the content source, the sandbox's tick and worlds, the hosted step and a run's
progress, the server connection, and every command name.

A refresh thread posts an event every 250 ms. On that event the TUI calls the console's `Poll`
and prints what it returns. While a run is under way it posts the next event at once, so the run
goes on a slice an event, with keystrokes read in between.

| Key | Does |
| --- | --- |
| Return | Runs the line |
| Tab | Completes the command name, or lists the candidates |
| Up, Down | Walk the history |
| PageUp, PageDown | Scroll the scrollback five entries |
| End | Follows the output again |
| Ctrl-D | `quit` |

The transcript is appended to `$XDG_STATE_HOME/manifest/tui-session.log`
(`Host::DefaultTranscript`; `~/.local/state/manifest/` by default), its directory made private to
the user when the TUI makes it. Each command is written as `> command`, followed by the lines it
printed. It outlives `clear` and the scrollback's bound.

## Using it

### Running the TUI

```bash
cmake --build --preset clang-debug
build/clang-debug/bin/manifest_tui                       # the pack beside it: share/manifest/manifest.pack
build/clang-debug/bin/manifest_tui --content mods/manifest   # a package directory instead
```

With no `--content`, it reads the pack at `<bin>/../share/manifest/manifest.pack`
(`Host::DefaultContent`), so a build tree and the [bundle](glossary.md#bundle) find their own. A
content or transcript that cannot be found exits 1, a bad command line 2. It needs only a terminal:
no display, GPU or Vulkan loader ([the host and the distribution](host.md)).

### The commands

| Command | Does |
| --- | --- |
| `help [command]`, `clear`, `vars` | The engine's: usage, an empty scrollback, the variables |
| `version` | The frontend's version |
| `status` | The content and its counts, the sandbox, the hosted step and the connection |
| `load [source]` | Loads a package directory or pack (default: the current source) |
| `generate [count] [seed]` | Sandbox: generates worlds (8 and seed 1 by default, at most 500) |
| `list`, `show <id or name>` | Sandbox: the civilisations, or one described |
| `prices [count]`, `plan [count]` | Sandbox: the most overpriced goods, the best trade routes |
| `tick [count]` | Sandbox: advances its simulation (at most 1000 a command) |
| `skills`, `upgrade <skillId>` | Sandbox: the skill tree, one tier bought |
| `host <scenario>` | Starts the hosted world, replacing the last |
| `observe [principal]` | A player's snapshot (the host's with none) |
| `tenders <venue>` | The tenders for goods delivered to a venue, open and kept closed |
| `provision <principal> <company name> [ship name]` | Queues a player's start, as the host; the ship named the company's name and 1 when no name is given |
| `cargo load\|unload [principal] <ship> <venue> <item> <totes>` | Queues a move between a holding and a hold |
| `trade buy\|sell\|consign [principal] <venue> <item> <totes> <price>` | Queues a limit order, or lists goods held there as a [consignment](trading.md#consignment), the price per the item's unit |
| `report [principal] <venue>` | Queues the purchase of the venue's market report for the principal's company, for `market.reportPrice` credits ([bought reports](trading.md#market-observations)); `observe` then shows the venue as `stale bought report` with its age while it is fresher than the published one |
| `cancel [principal] <order>` | Queues an order's cancel |
| `receipt issue\|offer\|buy\|collect\|list [principal] <operands>` | Queues a [warehouse receipt](trading.md#warehouse-receipts) for goods held at a venue (`issue <venue> <item> <totes>`), an offer of one held for a price in credits, 0 to withdraw it (`offer <receipt> <price>`), a purchase of one offered (`buy <receipt> <totes> <price>`) or its goods collected (`collect <receipt> <totes>`); `list <venue>`, with no principal, lists those offered at a venue, and `observe` shows a player's under `receipts:` |
| `forward sell\|buy\|accept\|withdraw\|deliver\|list [principal] <operands>` | Queues an offer of a [forward contract](trading.md#forward-contracts) to deliver goods at a venue, or to take them, within some days for a price in credits (`sell\|buy <venue> <item> <totes> <price> <days>`), the acceptance of one as offered (`accept <contract> <totes> <price> <due step>`), one's own withdrawn before it is accepted (`withdraw <contract>`) or a warehouse receipt delivered on one (`deliver <contract> <receipt>`); `list <venue>`, with no principal, lists those offered at a venue, and `observe` shows a player's under `forward contracts:` |
| `auction bid\|list [principal] <operands>` | Queues a bid for the goods of an [auction](trading.md#auctions) (`bid <auction> <credits>`); `list <venue>`, with no principal, lists those at a venue, and `observe` shows those a player leads or whose goods were theirs under `auctions:` |
| `loan ask\|grant\|end\|list [principal] <operands>` | Queues a request for a [loan](trading.md#loans-against-receipts) against a warehouse receipt, at a yearly rate in basis points (`ask <receipt> <credits> <rate> <days>`), a loan of one as asked (`grant <loan> <credits> <interest> <days>`), or one's own repaid, or withdrawn before it is lent (`end <loan>`); `list <venue>`, with no principal, lists those asked for at a venue, and `observe` shows a player's under `loans:` |
| `credit [principal] <region> <limit> <rate bps>` | Queues a company's offer of [credit](economy.md#credit) to a region, at most the limit owed in credits, at a yearly rate in basis points; a limit of 0 withdraws it. `observe` shows what each region owes, and to whom |
| `travel [principal] <ship> <venue> [thrust%] [g]` | Queues a journey: the share of the cruise the engines thrust (100 by default) and the acceleration in tenths of g (1 by default) |
| `service refill\|replace\|exchange [principal] <ship>` | Queues an oxygen refill or a cartridge replacement from the hold, or an oxygen tank's exchange at the station |
| `fit [principal] <ship> <offer> <tier>` | Queues the purchase of an offer's tier for a docked ship |
| `policy [principal] <ship> on\|off <target> <allowance> [thrust%] [on\|off] [margin%] [influence] [on\|off] [script]` | Queues a ship's standing policy: the credits a trade must make above its cost, the credits a sale may lose, the thrust of every leg (0, the default, for the job to choose), whether it bids on tenders (off by default), the least a trade must make of what its lot costs (0 by default) and the credits of [influence](governance.md#corruption-and-influence) it may pay on each bid (0, the default, for none), whether it [scouts](policies.md#scouting) when it finds no trade (off by default), and the [policy script](policies.md#policy-scripts) that chooses its trades (none by default; `host` lists the content's) |
| `route [principal] <ship> off\|<stops>` | Queues a ship's [standing route](policies.md#standing-routes), flown while its policy is on, or takes it away; each stop is `<venue> buy <item> <totes> <price>`, up to so many aboard at that price or less, or `<venue> sell <item> <price>`, all aboard at that price or more |
| `refuel [principal] <ship> on\|off\|call` | Queues whether a journey first refuels the ship, or has [fuel brought](travel.md#fuel-brought-to-a-ship) to it |
| `insure [principal] <ship> never\|once\|always\|claim` | Queues when the ship's cargo is [insured](travel.md#raiders), or claims what the insurer owes |
| `fees [principal] <venue> <occupant fee> <arrears bps> <upgrade share bps> <ship share bps> <handling bps> <haul bps> <class> <docking> <berth> ...` | Queues a venue operator's whole fees: the occupant's hourly fee, the arrears rate, their shares of ships' upgrades and of whole ships, what it takes of goods' base worth to handle and to haul them, then a class, its docking fee and its hourly berth fee for each of the venue's pad classes in name order, all whole credits |
| `found [principal] <region> <company> <name>` | Queues the company's founding of a region no one governs |
| `account [--tokens <file>] <command>` | Runs an account command on the server's token file, the default one unless named, as `manifest-token` does: `issue`, `revoke`, `lock`, `unlock`, `role`, `delete` or `list` ([accounts and roles](server.md#accounts-and-roles)) |
| `buy [principal] <region> <company> <most>` | Queues the company's buying of a region the AI runs, for its price if that is no more than most credits; `observe` shows each one's price |
| `lobby [principal] <region> <company> <quota bps>` | Queues the company's [lobby](governance.md#lobbying-a-government) of a government the AI runs, its region driven at the quota for a term, paid into its treasury; `observe` shows each region's quota |
| `tender publish [principal] <region> <project> <item> <venue> <totes> <budget> <bid days> <delivery days>` | Queues a governor's tender for a project's input |
| `tender cancel\|abandon [principal] <tender>` | Queues a governor's cancel of an open tender, or a company's abandoning of its contract |
| `tender bid [principal] <tender> <company> <total> [revision] [influence]` | Queues a sealed bid: revision 0, the default, for a new one, the bid's current revision to replace it; and the credits of [influence](governance.md#corruption-and-influence) paid with it, 0 by default |
| `tender withdraw [principal] <tender> <company>` | Queues the withdrawal of a bid |
| `tender deliver [principal] <tender> <ship>` | Queues a delivery to the company's contract from a docked ship |
| `freight post [principal] <company> <item> <origin> <destination> <totes> <most fee> <bid days> <delivery days>` | Queues a company's post of totes from its warehouse at the origin for carriage, its most fee, in whole credits, held until the bid close |
| `freight cancel\|abandon [principal] <freight>` | Queues the shipper's cancel of an open contract, or the carrier's abandoning of its contract |
| `freight bid [principal] <freight> <company> <fee> [revision]` | Queues a sealed bid, a fee from 1 to the most: revision 0, the default, for a new one, the bid's current revision to replace it |
| `freight withdraw [principal] <freight> <company>` | Queues the withdrawal of a bid |
| `freight collect\|deliver [principal] <freight> <ship>` | Queues the carrier's taking the goods aboard from its ship docked at the origin, or delivering them docked at the destination |
| `freight list <venue>` | The freight contracts open for bids at a venue, which `observe` shows with the principal's own |
| `passengers board\|putoff [principal] <party> <ship>` | Queues a docked ship's taking of a party waiting there, or the putting off of one aboard, which pays nothing |
| `passengers list <venue>` | The parties waiting for a ride at a venue |
| `project queue\|cancel [principal] <region> <project>` | Queues a project onto a governed region's queue, or out of it |
| `development [principal] <region> on\|off <limit>` | Queues the region's standing development policy: whether the AI issuer tenders its head project's inputs, within a limit in credits of live budgets |
| `tax [principal] <region> <rate bps>` | Queues a governor's wage-tax rate for the region, in basis points of the wages paid, withheld from the next payroll |
| `fare [principal] <gate> <scale bps>` | Queues an operator's fare scale for the gate, in basis points of the lane's toll, for the journeys that start after it |
| `haul [principal] <ship> <planet> <partner planet>` | Queues a company's hauling of a moongate pair out to a planet with none, from its ship docked in the system with the kit aboard |
| `book <venue> [item]` | The host's view of a venue's resting orders |
| `step [count\|time]`, `stop` | Advances the hosted world; ends a run |
| `connect <host:port> <token>`, `disconnect` | Plays on a server; leaves it |
| `quit`, `exit` | Ends the session |

The principal argument is given only when not connected. A tender's ID, such as `RegionGlaukosEast:ProjectBronzeMetallurgy:ItemCopper:1`, is read off `tenders <venue>`, and a freight contract's, such as `Freight1`, off `freight list <venue>`; each
command's refusals are the world's, reported at the next step.

### A session on the trading scenario

This is the vertical slice the `console` suite plays
(`source/tools/console/tests/ManifestConsoleTests.cpp`), as the transcript records it. The lines
shown are the ones the suite checks; `...` marks lines left out.

```text
> host trading
Hosting trading from ..., at step 0.
> provision Ada "Ada Co"
Queued Host's request 1 in order ...: it runs at the next step.
> step
Hosted world at step 1.
  Host's request 1, Manifest.Company.Provision: Succeeded at step 0
> observe Ada
step 1, as Ada
Company1 'Ada Co': 25000 credits
  Ship1 'Ada Co 1' HullLoneTraderStarter, docked at VenueKaupangr
...
markets (any other is unknown):
  VenueKaupangr: live, ...
  VenueBreidablik: stale published report, observed 0.0 simulation minutes ago, ...
> book VenueKaupangr ItemFurs
...
```

From there the suite buys two totes of furs at the ask Ada's live report shows, loads them and
flies to Briseis:

```text
> trade buy Ada VenueKaupangr ItemFurs 2 <the ask observe showed>
> step
> cargo load Ada Ship1 VenueKaupangr ItemFurs 2
> step
> travel Ada Ship1 VenueBreidablik
> step 1d
...
  Ship1's journey to VenueBreidablik: Arrived at step ..., after ... days
> cargo unload Ada Ship1 VenueBreidablik ItemFurs 2
> step
```

A request the world refuses at admission queues nothing: in the suite, `cargo load Bea ...` for
a principal the world does not have prints `Refused: NotAuthorised.`. A request admitted but
failing its rules reports its result at the step, such as
`Manifest.Company.Load: InsufficientStock`.

### Playing on a server

```text
> connect 127.0.0.1:7777 <token>
Connecting to 127.0.0.1:7777.
Connected to 127.0.0.1:7777 as Ada; your next request is 1.
> cargo load Ship1 VenueKaupangr ItemCopper 1
Sent request 1 to the server.
Request 1 queued in order ...: it runs at the server's next step.
Request 1: InsufficientStock at step 1.
> disconnect
Disconnected from 127.0.0.1:7777.
```

A server and its tokens are made as [the server](server.md) describes; the port here is an
example. A token the server does not know ends in `Disconnected from ...: bad credential.`.

### Driving the console from a test

A test makes a console on the staged content and executes lines; a run of steps is carried to
its end by polling, as a frontend would (`ManifestConsoleTests.cpp`):

```cpp
ConsoleLine Execute(ManifestConsole &session, std::string_view command)
{
	session.GetConsole().Execute(command);
	while (session.Stepping())
		for (std::string &line : session.Poll())
			session.GetConsole().Print(std::move(line));
	return session.GetConsole().Lines().back();
}
```

## Limits and open work

- A request the server heard complete is dropped, so one a crash of the server then loses
  ([D-113](decision-ledger.md#d-113)) is not sent again, and those after it are refused as
  `SequenceGap`: the player reads `observe` and sends what is missing.
- Requests made before a connection's first welcome are refused, since the console has no sequence
  for them yet; kept requests are not bounded, and the server's `QueueFull` refuses past 32 queued.
- The snapshot does not hold a ship's refuelling switch, so `observe` does not show it: `refuel` is
  read back only from a journey's cost.
- A server's time cannot be paused or scaled from a client: no message carries it.
- The graphical client plays the first loop on a local world ([the graphical client](client.md)); its
  server play is open work ([kanban](kanban/README.md#the-graphical-client)).

## Decisions

The console's decisions are in the
[decision ledger](decision-ledger.md#the-console-and-the-terminal-ui). The key ones:
[D-012](decision-ledger.md#d-012) (the TUI as a remote client, with `connect` and
`disconnect`), [D-013](decision-ledger.md#d-013) (manual trading through the TUI a stretch goal),
[D-095](decision-ledger.md#d-095) (`book` stays the host's view),
[D-107](decision-ledger.md#d-107) (the TUI's burn controls may be plainer than the graphical
client's), [D-114](decision-ledger.md#d-114) (the TUI in the bundle) and
[D-125](decision-ledger.md#d-125) (requests resent on the ledger's sequences). How the console came to
be is in the records: [A06](kanban/03-done/foundation/p2-ft-a06-the-console-apart-from-ftxui.md),
[N02](kanban/03-done/foundation/p2-ft-n02-the-dedicated-server-and-remote-tui.md),
[W15](kanban/03-done/foundation/p2-ft-w15-the-vertical-slice.md) and
[L26](kanban/03-done/foundation/p2-ft-l26-the-consoles-long-step.md).

## Source

| Part | Where |
| --- | --- |
| The console | `source/tools/console/ManifestConsole.h`, `ManifestConsole.cpp`; target `manifest_console` |
| The TUI | `source/tools/tui/main.cpp`, `ManifestTui.h`, `ManifestTui.cpp`; target `manifest_tui` |
| Default paths | `source/game/host/include/manifest/host/Locations.h` (`DefaultContent`, `DefaultTranscript`) |
| Tests | `source/tools/console/tests/ManifestConsoleTests.cpp`: ctest `console` (21 cases) and `step-budget` |

The console is built in every configuration: it is on the engine's text console
(`Jettison::Console`), a CPU module, whether or not the TUI or the engine's presentation is. The
TUI is built with `MANIFEST_BUILD_TUI`, on by default when Manifest is the top-level project. The
`clang-notui` preset turns off both the TUI and the engine's presentation, so it builds and tests
the console without either ([build and gates](build-and-gates.md)).

`step-budget` runs the suite's skipped timing case alone (`RUN_SERIAL`). It times Phestos to Briseis
on the manned profile through `step 5d`, the best of three, and fails above half as much again
as the time measured on Lythir (3.50 s, 2026-11-23). It times only an optimised build without
sanitisers, and not on CI, whose machines are not Lythir.
