# Saves, the journal and backups

A [hosted world](glossary.md#hosted-world) lives for weeks on a dedicated server, so it must survive
a crash, a power cut and a restart without losing more than a little play or answering a request
twice. This document describes how the server keeps a world on disk: the world's directory and its
lock, the identity that ties a world to the build that made it, the [journal](glossary.md#journal)
of what ran, the [snapshots](glossary.md#snapshot-journal) that bound a replay, and the
[backups](glossary.md#backup) an operator restores from. All of it is
`Manifest::Host::Journal` and its helpers in `source/game/host`.

How a single file is written so that it survives a power cut, how a directory is locked, and what
the engine's world save holds are Jettison's: see its
[persistence](../../jettison/docs/persistence.md) document, in particular
[durable writes](../../jettison/docs/persistence.md#durable-writes) and
[the world's save](../../jettison/docs/persistence.md#the-worlds-save). This document covers only
what Manifest builds on them.

## Concepts

### The world's directory and its lock

A [world directory](glossary.md#world-directory) holds everything one hosted world keeps: its
identity, its journal, its snapshots and its catalogue. Exactly one process writes it. The
[world lock](glossary.md#world-lock) enforces that: `OpenWorldDirectory(root)` makes the directory
(and those above it) durably, private to its owner (0700) when it makes it, and takes the file
`<root>/lock` with Jettison's `Core::FileLock`. A second opener, in the same process or another,
is refused with the directory named. The kernel releases the lock when its holder dies, so a crash
leaves nothing to clear. The lock is for a local file system: a world on NFS is not supported.

### The identity

A world is tied to the build and content that made it. Its `identity` file
(`Manifest::Host::Identity`, written once, as the world is made) holds:

| Field | Holds |
| --- | --- |
| `world` | 128 bits from `std::random_device`, in hex, made with the world. It is no part of the simulation's state or its hash; every batch and catalogue names it. |
| `game` | The project's version and its source tree, as `0.0.1+<tree>`. |
| `sdk` | The Jettison source tree the build was made on. |
| `fixedStep` | The world's step in seconds, which the engine's world save does not hold. |
| `commands` | Every registered command's name and version, in name order (`Command::Requests::Commands`). |
| `content` | The canonical content manifest's bytes (`Content::ContentIdentity::manifest`): see [content identity](glossary.md#content-identity). |

A tree is git's own hash of a checkout's `source`, `cmake`, `CMakeLists.txt` and
`CMakePresets.json` as they are on disk, tracked or not, taken at every build by
`cmake/Revision.cmake`. So uncommitted changes make another build, while Debug, Release and
sanitised builds of one tree are the same build (their replays must agree). How that is compiled in
is the [host's](host.md).

A world opens only when `game`, `sdk`, `fixedStep`, `commands` and `content` each equal the
running build's (`RunningIdentity`), the step compared to the bit
([D-111](decision-ledger.md#d-111)). The reason is that nothing weaker tells two builds apart:
formats change in place until player testing ([D-109](decision-ledger.md#d-109)), so equal version
numbers do not promise equal layouts or rules. A journal replayed under other rules would reach
other outcomes than the ones it answered. Until that ends, a world does not outlive the build that
hosts it.

### The journal and its batches

The world steps and answers [requests](glossary.md#request) at once; it does not wait for the disk.
Every flush interval the server writes what has happened since the last flush as one
[batch](glossary.md#batch-journal) (`journal/<sequence>`, a `Manifest.Host.Batch`):

| Field | Holds |
| --- | --- |
| `world` | The world's identity. |
| `sequence` | The batch's number, from 1. |
| `previous` | The identity of the batch before it, 0 for the first. |
| `step`, `steps` | The [step](glossary.md#step) it begins at, and how many it covers (at least one). |
| `ran` | Each request that ran in those steps with the step it ran at, in the order they ran. |

A batch's identity is its file's checksum, so the chain and the integrity check are one number. A
batch is never changed once written. Replaying a batch means taking its steps again with each
request queued at the step it first ran at, and `Command::Requests` rebuilds its [request
ledger](glossary.md#request-ledger) as the requests run. The simulation is deterministic, so a replay
from the world's start reaches the same state to the bit. A replay from a snapshot does not quite:
Jettison makes the bodies again from their records as it loads, without the contacts Jolt
warm-starts from, so the world keeps to the run that wrote the batches within a load's drift (a body
to a tenth of a millimetre, crates pressed into a block to millimetres: [physics' saves in
Jettison](../../jettison/docs/physics.md)), with the same requests running at the same steps, and
two recoveries from one snapshot reach the same bytes.

### Snapshots and the catalogue

A snapshot (`snapshots/<batch>`) is the engine's save game (`Sim::SaveGame`, the world's
`SimWorld::Save` within it) as the batch of that sequence left the world, with what the mods'
scripts keep by key as its `Script.Store` section (`Script::kStoreSection`) when the journal's
storage names the scripts (`Storage::pScripts`, as the server's does); a recovery gives the scripts
the keys of the snapshot it starts from, none from the world's start. It bounds how much a start replays. It is taken between
steps, so nothing is queued and no request is pending; what the save holds, component by component,
is listed in [the hosted world](world.md).

The [catalogue](glossary.md#catalogue) (`Manifest.Host.Catalogue`) is the one file that changes. It
names the head of the journal and its identity, the step after the head's last, and the snapshots
kept, oldest first, each with its batch, that batch's identity, the snapshot file's checksum and its
step. Whatever the catalogue does not name is not part of the world, which is what makes a write
cut off harmless.

### Backups

A backup is a copy of one snapshot that a restore can turn back into a world, kept in a directory
outside the world's (on another disk, ideally). It is a directory `<world>.<number>`, numbered as the
world's backups there are made, holding the world's `identity`, the snapshot, and a catalogue naming
that snapshot alone.

## How it works

The diagram shows a world's directory and which file names which.

```mermaid
flowchart LR
    lock["lock (flock)"]
    identity["identity: build, content, world ID"]
    catalogue["catalogue: head, step, snapshots kept"]
    batches["journal/: batches, by sequence"]
    snaps["snapshots/<batch>: world saves"]
    catalogue -- "head and its checksum" --> batches
    catalogue -- "two kept, with checksums" --> snaps
    batches -- "each names the one before" --> batches
```

### Every file

Each file is written whole with Jettison's `Core::WriteFileDurably` and ends with its 64-bit
FNV-1a, low byte first. A file name in `journal/` and `snapshots/` is its sequence in twenty
digits, so names sort as the batches run. A file that is missing, cut short, longer than any of its
kind, or whose checksum does not match is refused by name. Records are written in Jettison's binary
archive, all at format 1.

### Opening a world

`Journal`'s constructor opens the world in a held `WorldDirectory`.

- **A new world.** A directory with no `identity`, `catalogue` or `journal` is new: the
  identity is made and written, then a catalogue with no head. The identity goes first, so a world
  cut off between the two has no catalogue and is refused rather than made again.
- **An existing world** reads its identity and refuses a build or content other than its own. The
  refusal names the first field that differs and both values: for `commands` the first command
  that differs, for `content` the two manifests' [fingerprints](glossary.md#fingerprint) and the
  first definition that differs (`Content::FirstDifference`).
- **The catalogue** must be this world's. A missing or damaged one is refused.

### Stepping and flushing

`Journal::Advance(world, steps)` takes the world's steps for the server, noting each request
queued at the step it runs at the start of. It stops at every flush and snapshot due on the way, so
one long advance writes what many short ones would.

- **A flush** is due when the steps since the last reach the flush interval
  (`Cadence::flushSteps`, 30 s by default), or when 4,096 requests have run since it, so a flood
  cannot grow one batch without bound. The batch is written, then the catalogue naming it as the
  head. `Flush` with nothing new writes nothing.
- **A snapshot** is due every snapshot interval (`Cadence::snapshotSteps`, an hour by default): a
  flush, then the world's save, then the catalogue naming it, then the backup.
- **Two snapshots are kept**, with every batch since the older. Once the catalogue names two, older
  snapshots and batches are removed, a cut-off write's leavings among them. Until then every batch
  from the first is kept, so a start can always replay from the world's beginning.

Only requests may be queued on a journalled world: anything else would run now and not in a
replay. The journal refuses (`std::logic_error`) a world stepped anywhere but through it since it
was recovered.

The sequence shows one flush: the steps run first and are written after.

```mermaid
sequenceDiagram
    participant C as Client
    participant S as Server loop
    participant J as Journal
    participant D as Disk
    C->>S: request
    S-->>C: receipt (queued)
    S->>J: Advance(world, n)
    J->>J: steps, the request runs, noted with its step
    S-->>C: completed
    Note over J: flush interval reached: the batch handed to the journal's thread
    J->>D: the next batch file, durably
    S->>J: Advance(world, n), meanwhile
    J->>D: the catalogue naming it, durably
```

### Beside the steps

A server's journal (`Storage::beside`, [D-211](decision-ledger.md#d-211)) writes on a thread of its own, one
of Jettison's `Jobs::IoWorker`, so the disk holds neither the world's steps nor the loop's answers. Without
it, as in a restore and most tests, each call returns with its writes made. Both run the same code, and
write the same files in the same order, the same to the byte.

| On the step's thread | On the journal's |
| --- | --- |
| The batch's record and the catalogue's, with their checksums | The batch's file, then the catalogue |
| The world's save (`SimWorld::Save`), with the scripts' keys, and the catalogues of it, with their checksums | Its file, then the catalogue; what that no longer needs removed; then the backup, written and the oldest removed |

The journal's thread is given finished bytes and never a record to serialise, as the engine registers some types when
they are first used, on the step's thread (found by the thread sanitiser, 2026-12-24).

- **In order, one at a time.** A catalogue is written only after what it names is on the disk, and a file is
  removed only after a catalogue that does not need it is, as when one thread did it all. So a crash between
  any two writes leaves what one there always left.
- **Head and step** (`Journal::Head`, `Journal::Step`) are the last batch's known to be on the disk, not the
  last handed over: the activity log waits for them.
- **A disk that falls behind slows the world; nothing is dropped.** At most two flushes and snapshots are
  handed over and not yet written; the next waits for them. And the world never runs more than a
  second of steps (`kMostStepsBehind`, 60) past a flush interval from the last step on the disk: it waits there.
- **A write that fails** throws from the journal's next call, within a turn of the server's loop, and the server
  stops as [below](#when-a-write-fails). Nothing handed over after it is written, so no catalogue names a batch
  whose predecessor was lost.
- **A stop** returns once all is on the disk. A journal that goes otherwise, as the server leaves by an
  exception, finishes what was handed over first, and logs a failure no call has thrown.

Making the save still holds the step's thread ([limits](#limits-and-open-work)).

### What a crash loses

A crash or a power cut loses what ran since the last flush on the disk, and the requests answered in it
([D-113](decision-ledger.md#d-113)): the flush interval of steps, and those run while that flush was being
written, some milliseconds' on a healthy disk and never more than a second's
([beside the steps](#beside-the-steps)). Everyone's world goes back
to the same step, so nothing is duplicated; a client holds no authoritative state. A
[receipt](glossary.md#receipt) means a request was queued or ran, not that it is on disk. A lost
request's sequence is free again, and a retry of one that was kept is answered from the ledger, not
run twice. How a reconnecting client learns which sequence to send next is the
[server's](server.md).

This is a deliberate trade. Writing a batch before every step, as first designed, wrote about 16 GB
a day to an idle server's disk (measured 2026-11-24, recorded in
[write volume and wear](history/stage-5-recovery-plan.md#write-volume-and-wear)). A game does not
need a bank's durability.

### The running clock

A world's running clock (`World::RunningClock`, [D-160](decision-ledger.md#d-160)) counts the
milliseconds its server has run it, for a frontier concession's term
([economy](economy.md#frontier-concessions-and-extraction)). The server's `Host::RunningTime` reads the
host's monotonic clock from the moment the world is recovered and served, so starting, recovering and
downtime are not running. `Journal::Advance` calls it before each run of steps that ends in a flush, and
it queues the time since its last observation as the administrator `Clock`'s
`Manifest.Company.ObserveRunning`, which runs at that run's first step and so is written in the batch of the
steps it covers; the server observes once more as it stops, before `Journal::Stop`. The
request queue's last place is the clock's alone, so a full queue does not hold it up. The clock never goes
back, and a replay or a recovery runs the recorded observations and reads no clock.

**What a crash loses:** the running time since the last flush on the disk, with its steps
([what a crash loses](#what-a-crash-loses)), never more, and downtime is never counted instead. A flush the 4,096-request bound brings
early is foreseen, as the request count is known before the run; a stretch that crosses a flush puts the
observation in the earlier batch, so a crash then loses steps whose time is kept, never the other way.

### Recovering at a start

`Journal::Recover(world)` brings a world as `Host::Start` left it to the journal's last flushed
step, before any client can reach the server. The flowchart shows the order.

```mermaid
flowchart TD
    A["newest snapshot the catalogue names"] --> B{"reads and matches its checksum?"}
    B -- yes --> R["load it"]
    B -- no --> C{"an older snapshot named?"}
    C -- yes --> A2["try the older"] --> B
    C -- "no, and two were named" --> F["start fails, naming the file"]
    C -- "no, fewer than two" --> S["replay from the world's start"]
    R --> P["each batch after it: checked as the next in the chain, its steps taken"]
    S --> P
    P --> E{"reached the catalogue's step?"}
    E -- yes --> OK["serve"]
    E -- no --> F
```

A snapshot that does not read is logged as a warning and the one before it tried, and it no longer
counts as kept: the next one written is paired with the one that did load, whose batches stay. A batch that is
missing, damaged, another world's, not the next in the chain, or whose requests fall outside its
steps fails the start by name: nothing is skipped. The world is then part-way and is discarded.

### A clean stop

On SIGINT or SIGTERM the server admits nothing more and calls `Journal::Stop`. Any request admitted
since the last step runs in one more step, so none is left with a receipt and no answer. Then a
snapshot (and its backup) is written, unless the newest is already of this step, so the next start
loads it and replays nothing. A clean stop loses nothing; a second stop writes nothing.

### Writing a backup

When the server is given a backups directory, every snapshot also writes a backup: hourly, and at a
stop. The identity, the snapshot and the backup's own catalogue are written in that order, from the
same bytes the world's snapshot was written from, so the backup is consistent by construction and
no changing directory is copied.

- **Each is numbered on** from the world's last in the directory, not by its batch: a world restored
  from an older backup comes to the same batches again, and writes over none of them.
- **One cut off** before its catalogue is not a backup, and is removed by the next. One whose
  catalogue cannot be looked up is not taken for that: it is reported, and no complete backup is
  removed meanwhile.
- **A backup that fails** is logged as an error and costs nothing else: the world's own files are
  already whole, and the server goes on.
- **The newest 24** made of this world's backups are kept (`Storage::kept`), a day of hourly ones and
  every stop's, the oldest removed only once the new one is whole. One that will not go is reported.
  Another world's backups in the same directory are left alone.
- **A daily copy** of the newest goes to another machine, kept 30 days, when the server runs as
  the bundle's service ([server: host it as a service](server.md#host-it-as-a-service)).
- **The backups directory must be apart from the world's**: neither may be within the other, as
  they are on disk, symlinks resolved. It is checked before the world is made and again after the
  backups directory is created.

A backup's recovery point is its snapshot's step, up to an hour behind the world's head.

### Restoring

`Host::Restore(backup, directory, running, world)` turns a backup, or a stopped world's own
directory, into a world:

1. The target directory must hold nothing but its lock: a restore never writes over a world.
2. The backup's identity must match the running build (as at an opening), and its catalogue must be
   this world's. Nothing is written before both hold.
3. Every file the catalogue needs (the identity, each snapshot named, every batch after the oldest
   snapshot) is read and checked against its checksum.
4. Each is copied durably, read and checked again, the catalogue last.
5. The world is recovered as a start does, and the `Journal` returned serves on from there.

If anything fails, what was written is removed, the catalogue first. The backup is only read. A
restore cut off by a crash leaves an identity with no catalogue, which a server refuses rather than
make a new world over it: clear the directory and restore again.

### When a write fails

A failed write is uncertain, not rolled back: the writer may have left the new file in place, and
the catalogue may already name it. The exception, thrown from the journal's next call when it wrote
[beside the steps](#beside-the-steps), leaves the server's loop and the process exits 1;
a `Journal` that is kept refuses every later call (`std::logic_error`). The next start reads the
catalogue to find out which it was. A batch or snapshot written but never named is ignored and
written over by the next of that sequence.

### What a world stores

| What | Bound |
| --- | --- |
| `identity` | One; read up to 64 MiB. |
| `snapshots/` | Two. A save larger than `Storage::snapshotBytes` (`kMaxSnapshotBytes`, 4 GiB) is refused as it is written, since a start would refuse it as it is read: the server exits 1 and the world keeps its last recovery point. |
| `journal/` | The batches since the older snapshot: two hours, 240 at the default 30 s, more when requests flush one early. Each read up to 32 MiB, a bound a `static_assert` checks against the request limits. |
| `catalogue` | One; read up to 4 KiB. |
| `activity/` | A file for each day, never removed: see [the activity log](#the-activity-log). |
| Backups | The newest 24, each an identity, a snapshot and a catalogue. |

### The activity log

The server also writes what companies and their ships did to `activity/` in the world's directory, for
people and scripts to read afterwards: why a trade lost money, which gates are used, how long journeys
take, what each station makes and uses. It is CSV, one file for each UTC day (`2026-12-08.csv`), its first
line naming the columns: `step`, `what`, `company`, `ship`, `place`, `to`, `item`, `totes`, `credits`
(below 0 for what the company paid) and `seconds`. `Host::ActivityLog` writes it.

| `what` | When |
| --- | --- |
| `buy`, `sell` | A fill of a company's order, the listing fee in its credits. |
| `stores` | Fuel bought as a ship refuels. |
| `undock`, `dock`, `journey-failed` | A ship leaves `place` for `to`, docks at `place`, or fails on its way `to` it, the last two with the seconds since its journey started. |
| `gate-in`, `gate-out` | A ship goes into the gate `place` for the gate `to`, with the seconds the lane takes, and comes out at `place`. |
| `docking`, `toll`, `fine`, `berth`, `arrears` | What a journey pays as it starts, the hour's berth fee, with any arrears it pays off, arrears paid on leaving or from a seizure, and a fine owed, paid later to `place` with no ship. |
| `handling`, `haul` | What the venue `place` takes of a ship's load or unload ([fees](stations.md#fees-by-fee-class)), in negative `credits`, the rest owed as arrears; and what a company pays for `totes` of an `item` hauled up from the region `place` to the venue `to`. |
| `raided` | Raiders take `totes` of an `item` from a ship on its way `to` a venue ([raiders](travel.md#raiders)), its company's or a shipper's. |
| `seized-by-customs` | [Customs](travel.md#customs) at `place` take `totes` of contraband `item` from a ship; its fine is a `fine`. |
| `fare`, `passengers-put-off` | A party of [passengers](travel.md#passengers) leaves the ship at `place`: where it was going (`to`), for `credits`, or anywhere else, for none |
| `tow`, `rescue` | A tug takes a ship out of air for the station `to` ([rescues](travel.md#rescues)); and what its company pays as it docks at `place`, in negative `credits`, the rest owed and later paid as a `fine`. |
| `fuel-call` | [Fuel brought](travel.md#fuel-brought-to-a-ship) to a ship docked at `place`: what its company pays, in negative `credits`, the rest owed and later paid as a `fine`. |
| `premium`, `uninsured`, `claim-paid` | A ship's cargo insured as it leaves `place` for `to`, in negative `credits`; one set to be insured whose company could not pay; and what the insurer pays for a raid. |
| `report` | A company buys a venue `place`'s [market report](trading.md#market-observations): its price, in negative `credits`, paid to the venue. |
| `storage` | A day's storage fee for a company's consignment or [warehouse receipt](trading.md#warehouse-receipts) at the venue `place`: its `totes` of an `item` left on sale or held, the fee in negative `credits`, paid to the venue. |
| `receipt` | A warehouse receipt for `totes` of an `item` at `place` bought: the price and fee its buyer pays in negative `credits`, and the price less the fee its seller gets. |
| `forward`, `forward-margin` | A [forward contract](trading.md#forward-contracts) for `totes` of an `item` at `place`: on delivery the price and fee its buyer pays in negative `credits`, and the price less the fee its seller gets; and the margin a side puts up, in negative `credits`, gets back or takes from a side that failed. |
| `seized`, `auction-bid`, `auction` | Goods taken from a company at `place` for an [auction](trading.md#auctions), `totes` of an `item`, from the `ship` whose arrears they were taken for or none for storage; a bid held, in negative `credits`, or returned as another passes it; and the winning bid as the debtor is credited it, the debt it pays logged as `storage` or `arrears`. |
| `loan`, `loan-repaid`, `loan-default` | A [loan](trading.md#loans-against-receipts) against `totes` of an `item` at `place`: the principal lent, and the principal and interest repaid, each in both companies' `credits`; and the goods passing from the borrower to the lender, with no credits. |
| `region-credit`, `region-repaid`, `region-default` | A company's [credit](economy.md#credit) to the region `place`: what a loan draws, in negative `credits`; what the region repays; and a debt gone into default, with no credits. |
| `fine-forgiven` | A region `place`'s governor forgives the company the `credits` it owed it of its fines. |
| `booking`, `booking-served`, `booking-cancelled`, `booking-missed`, `booking-refused`, `booking-timed-out`, `booking-breached` | A ship's [booking](glossary.md#booking) at the private venue `place`: its cap held as it is accepted, then the `credits` returned as it closes, a breach's refund among them ([stations: private-port bookings](stations.md#private-port-bookings)). |
| `port-start`, `port-goods`, `port-built`, `port-takings`, `port-abandoned`, `port-expired` | A company's port on the site `place`: the cost it pays as it starts, its mobilisation charge and the credits held; the `totes` of an `item` a ship delivers for it at `place`; its building; the day's takings its company is paid; and the held `credits` returned as it is abandoned or expires ([stations: port construction](stations.md#port-construction)); `port-built` with no company is a region's public port. |
| `operation-awarded`, `operation-takings`, `operation-share`, `operation-defaulted`, `operation-ended` | A public port `place`'s operation: the security its winner locks, the day's takings it collects, the share it pays its region, and its security returned, less what default forfeits ([stations: public ports](stations.md#public-ports)). |
| `concession-granted`, `concession-expired`, `concession-lost`, `concession-claimed` | A frontier region `place`'s concession granted to a company as its port is built, its term of running time spent, and one a [creditor](economy.md#credit) takes over, to the company that lost it and to the creditor ([economy: frontier concessions and extraction](economy.md#frontier-concessions-and-extraction)). |
| `extraction-start`, `extraction-goods`, `extraction-working`, `extracted`, `extraction-received`, `extraction-upkeep`, `extraction-exhausted` | A company's extraction project in the region `place`: started; the `totes` of its equipment's `item` a ship delivers at `place`; at work; the totes it takes from the reserves; the totes its haul brings to its company's warehouse at `place`; the day's upkeep in `credits`; and its reserves and haul gone. |
| `extraction-wages`, `extraction-robots` | An extraction project's hour of labour in the region `place`, its wages in `credits`; and the `totes` of robots a ship installs at `place` to stand in for its workers ([economy](economy.md#extraction)). |
| `colony-start`, `colony-goods`, `colony-founded` | A company's colony in the region `place`: started; the `totes` of its goods' `item` a ship delivers at `place`; and founded, its founders arrived and its puppet government governing ([economy: a company's colony](economy.md#a-companys-colony)). |
| `colony-provisions`, `terraformed` | The `totes` of an `item` delivered to a founded colony on a generated world, for its people or its terraforming; and a stage of that terraforming done in the region `place` ([economy: a company's colony](economy.md#a-companys-colony)). |
| `frontier-generated` | A star system `place` generated at the map's edge, with no company ([space plan: a generated frontier](space-plan.md#a-generated-frontier-l12), [region supply](governance.md#region-supply)). |
| `toll-earned` | What a company's gate `place` earns it of a toll, less the regions' tax. |
| `contract`, `bond`, `bond-returned` | A tender's payment for what was delivered, and its bond. |
| `freight`, `bond-forfeit` | A freight contract's fee: charged to its shipper as it posts and returned to it, paid to its carrier for the totes it delivered; and the bond's share a defaulting carrier forfeits to the shipper, its bond locked and returned as a tender's is ([trading: freight contracts](trading.md#freight-contracts)). |
| `strike`, `strike-ended` | A region `place`'s workers [strike](economy.md#wages-forced-up), with no company, and the `seconds` the strike lasts; and it ends, on its last step. |
| `influence` | [Influence](governance.md#corruption-and-influence) paid with a bid on a tender of the region `place`. |
| `lobby`, `lobby-ended`, `lobby-resisted` | A company's [lobby](governance.md#lobbying-a-government) of the region `place`'s government: its price in `credits`, and its end, by its term or a player's government, or early by its people's resistance. |
| `station-fitting` | A tier of an upgrade fitted to the station `place` by its operator's company, its goods in the day's `consumed` lines ([stations: station upgrades](stations.md#station-upgrades)). |
| `start`, `ship`, `fitting`, `licence`, `founding` | A new company's credits, and what it spends on a ship claimed or bought, a ship's systems, a licence or a polity. |
| `ship-sold` | What a dry dock at `place` pays for a ship. |
| `produced`, `consumed` | Each game day's totes by venue and item, as the day ends. Goods used from a ship's hold have no `place`. |

A company's credits, its buy orders' escrow with them, are the sum of its lines, which the `fixture` suites
check at every step.

- **It costs the world nothing:** the lines come from the events the simulation raises for presentation,
  which are no part of its state, and go to no client.
- **Lines wait in memory until the journal's flush is on the disk,** then are added to the file in one write, not forced to
  disk. So the log never holds what a crash took back; a crash between the two loses those lines.
- **A crash also loses the game day's goods so far.** A clean stop writes them, and the day's are then in two parts.
- **A failed write** is logged as an error, its lines lost, and the server goes on.
- **Nothing removes old files,** nor do backups hold them: an operator deletes what is no longer wanted.

`manifest-traders --activity <directory>` writes the same log for a balance run.

### Where the files go

With no option naming a place, Manifest writes under the XDG base directories for `manifest`
(`source/game/host/include/manifest/host/Locations.h`), never beside the executable
([D-114](decision-ledger.md#d-114)):

| Function | Default path |
| --- | --- |
| `DefaultWorld` | `$XDG_DATA_HOME/manifest/world` (`~/.local/share/manifest/world`) |
| `DefaultBackups` | `$XDG_DATA_HOME/manifest/backups` |
| `DefaultTokens` | `$XDG_CONFIG_HOME/manifest/accounts/tokens` |
| `DefaultDiscordSettings` | `$XDG_CONFIG_HOME/manifest/discord.yaml` |
| `DefaultTranscript` | `$XDG_STATE_HOME/manifest/tui-session.log` |

Each is resolved alone, touching nothing on disk, so a program needs only the variables of the
places it writes; with neither the variable nor an absolute `HOME`, it fails naming the variable.
`MakePrivateDirectories` makes each missing directory durably and 0700 from the moment it is made,
leaving one already there as it was. The distribution's other places are the [host's](host.md).

## Using it

### From the command line

From `source/apps/manifest/serve-smoke.sh` (the `cli_serve` test), which serves a world, kills
it, serves it again, stops it, and restores its backup:

```bash
manifest --content "$content" --scenario trading --serve --world "$work/world" \
  --tokens "$work/tokens.yaml" --port 0 --flush-seconds 1 --snapshot-seconds 2 \
  --backups "$work/backups"
# serving on 127.0.0.1:<port> at step 0, world <32 hex digits> at batch 0, key <64 hex digits>

manifest --content "$content" --scenario trading --restore "$backup" --world "$work/restored"
# restored world <32 hex digits> at batch <n>, step <s>, into .../restored
```

| Option | Meaning |
| --- | --- |
| `--world <directory>` | The world's directory; `DefaultWorld` when absent. |
| `--flush-seconds <n>` | The flush interval, a positive whole number of seconds; 30 by default. |
| `--snapshot-seconds <n>` | The snapshot interval; 3,600 by default. |
| `--backups <directory>` | Where backups go; `DefaultBackups` when absent. |
| `--restore <backup>` | Restores the backup into `--world`, which must be empty, and recovers it to check it. |

Seconds become steps at the world's fixed step, rounded and at least one. The other `--serve`
options are the [server's](server.md); the command line as a whole is the [host's](host.md).

### From C++

Abridged from `source/game/host/tests/JournalTests.cpp`: a world flushed every hundred steps,
with no snapshot, then recovered in a fresh session.

```cpp
const Host::Cadence cadence{100, 1'000'000};
{
	Hosted hosted;
	const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
	Host::Journal journal{directory, hosted.Identity(), cadence};
	REQUIRE(hosted.Provision("Ada").status == Receipt::Status::Queued);
	journal.Advance(hosted.world, 601);
	journal.Flush();
}

Hosted again;
const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
Host::Journal journal{directory, again.Identity(), cadence};
journal.Recover(again.world);
```

`Hosted::Identity()` is `Host::RunningIdentity(session)`. A server gives a `Storage` as the fifth
argument to write backups (`Host::Journal journal{directory, identity, cadence, {}, {backups}}`), and
sets its `beside` to write off the step's thread;
the fourth replaces the writer, which the tests use to fail where a disk would.

## Limits and open work

- **Making a snapshot's save holds the step's thread**, more as the world grows; its writes do not
  ([L40](kanban/03-done/hosting-and-recovery/p7-ft-l40-saves-off-the-steps-thread.md)). Spreading it
  is [L118](kanban/01-to-do/hosting-and-recovery/p8-ft-l118-a-snapshot-made-over-several-steps.md).
- **The client's own world is not journalled.** The save its player asks for is Jettison's shell's
  (`Application::Save`), made and written on the frame's thread: moving that write off it is Jettison's.
- **The activity log is written on the loop's thread**, as a plain append that is not forced to disk.
- **No migrations.** A world does not outlive its build until player testing
  ([D-109](decision-ledger.md#d-109)); from then a build names the earlier builds whose worlds a
  migration brings up.
- **Scripts' keys are the snapshot's.** A script has handled the events of a snapshot's steps before it
  is taken (`Journal::Advance`, `afterRun`), a clean stop's included. A crash loses what the mods' scripts kept since the newest
  snapshot, up to an hour, while the world runs on to the last flush. Batches carry no keys while a
  script cannot change the world ([D-004](decision-ledger.md#d-004)).
- **The 4 GiB snapshot limit** is exercised only at a test's 1 KiB: no scenario makes a world that
  large.
- **Durability** is proved at the writer's seam and with a process killed outright; no power cut has
  been tested, and no backup is read back from the disk as it is written.
- **No refusing write.** A world's first file is checked for, then written; a write that refuses to
  replace a file is [J32](../../jettison/docs/persistence.md#a-write-that-refuses-to-replace), and fault injection under the system
  calls [J33](../../jettison/docs/kanban/03-done/runtime-and-platform/p2-ft-j33-fault-injection-under-durable-writes.md).
- **A request heard complete, then lost** to a crash before its journal is written, is not sent
  again by the TUI, and those after it are refused as `SequenceGap`
  ([console](console.md#limits-and-open-work)).

## Decisions

The decisions are under
[Saves, the journal and backups](decision-ledger.md#saves-the-journal-and-backups) in the ledger.
The key ones: [D-111](decision-ledger.md#d-111) (a world opens only for its own build and content),
[D-113](decision-ledger.md#d-113) (a crash may lose up to 30 s; batches after
the steps; superseding [D-112](decision-ledger.md#d-112)), [D-114](decision-ledger.md#d-114) (where
writable data goes), [D-115](decision-ledger.md#d-115) and [D-211](decision-ledger.md#d-211) (saves off the
step's thread, and how far the world runs ahead of the disk). How
the design came to be is in
[Stage 5's plan](history/stage-5-recovery-plan.md#the-journal-and-its-snapshots-r03-r04-2026-11-24).

## Source

| Item | Where |
| --- | --- |
| Journal, identity, catalogue, restore | `source/game/host/include/manifest/host/Journal.h`, `source/game/host/src/Journal.cpp` |
| The activity log | `source/game/host/include/manifest/host/ActivityLog.h`, `World::Activity` in `source/game/world/include/manifest/world/State.h` |
| The world's directory and lock | `source/game/host/include/manifest/host/WorldDirectory.h` |
| Default places | `source/game/host/include/manifest/host/Locations.h` |
| The build's trees | `cmake/Revision.cmake`, `source/game/host/src/Revision.cpp.in` |
| The server's loop, `--serve`, `--restore` | `source/apps/manifest/main.cpp` |

| Suite | Holds |
| --- | --- |
| `host` | `JournalTests.cpp`: identity refusals, flush and recovery, snapshot fallback, every write failure at the writer's seam, the journal's thread (its files against the ones written on the steps, a crash after each write, a slow disk, a failing one, a stop with work handed over), a clean stop, backups, restore, the size limit, backups apart from the world, and a mod's script's key (the `keeper` overlay's Rust script, built against the bindings Manifest's types make, `tests/scripts/jettison_script.rs`, which the case checks are this build's) through a stop and a start. `HostTests.cpp`: the activity log's lines, the directory's lock and permissions, and the saved state inventory. |
| `remote` | Several clients across a crash: what was kept is answered, what was lost retried in order. |
| `fixture`, `fixture_development` | The trading loop backed up in flight and restored; the development loop through its journal across a stop and a crash, reaching the uninterrupted world's state hash. |
| `cli_serve`, `cli_serve_no_home`, `cli_serve_missing_tokens` | The server killed, recovered, stopped, its backup restored and stopped by a write that fails (`serve-smoke.sh`); no XDG place to write; no token file. |
