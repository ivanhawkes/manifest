# The dedicated server and remote clients

The dedicated server runs a [hosted world](glossary.md#hosted-world) on its own, with no window or
terminal, and lets players play it over the network. `manifest --serve` steps the world against the
wall clock whether anyone is connected or not. A remote client, such as the terminal UI after
`connect`, sends the player's requests and receives what the player may see. This document covers
Manifest's protocol on top of Jettison's `net` module, the token file that admits players, and the
server's loop. The transport itself (ENet over UDP, the handshake, bounds and reasons) is
Jettison's: see [networking](../../jettison/docs/networking.md).

## Concepts

| Term | What it is |
| --- | --- |
| Server | `Remote::Server`: serves one started world to remote clients. It admits a connection by its [token](glossary.md#token), passes its requests to the world's one admission path, and sends it its own view after each step. |
| Client | `Remote::Client`: one connection to a server, for a frontend. It never holds or steps a world. It is spent once closed; to reconnect, make another. |
| [Token](glossary.md#token) | A bearer token: 64 hex characters that `manifest-token` prints once. Whoever presents it connects as the actor it was issued to. |
| Token file | The server's list of credentials: each token's digest, never the token, with the actor it names. YAML, written by `manifest-token`. |
| Server key | The server's key pair (Jettison's `Net::ServerKey`). `manifest-token key` keeps the secret half in the key file, its owner's alone, and prints the public half, which every client pins. |
| Server list | A client's pinned keys: each server's `host:port` with the public half of its key. YAML; a build ships one beside its content, and a player's own is read instead when it is there. |
| [Actor](glossary.md#actor) | Who a request acts for: a player's [principal](glossary.md#principal), or the administrator. A remote session's actor comes only from its token, never from a message. |
| [Session](glossary.md#session) | One admitted connection. A reconnection is a new session for the same actor. An actor may hold three at once. |
| [Snapshot (query)](glossary.md#snapshot-query) | `Query::Snapshot`: what one actor may see of the world at a step, as `Query::Observe` builds it. It is the body of every network snapshot the server sends. |
| Protocol | The name `manifest` and a version, `Remote::kVersion` (5 today). A client of another version is refused at the handshake. |

The identity, what a player may do and admin rights stay three separate things. The token says who
is connecting; the command's own rules decide what that actor may do; only an administrator's token
grants what only an administrator may send, such as provisioning another player's company. A
player's token provisions its own, once ([D-122](decision-ledger.md#d-122)).

## How it works

### The messages

Manifest defines seven message kinds (`Remote::Kind` in
`source/game/remote/include/manifest/remote/Protocol.h`). Each body is encoded in Jettison's binary
archive at the protocol's version, so a change to a message's shape, or to the snapshot's, is a new
protocol version, unless it changes in place as formats do until player testing
([D-109](decision-ledger.md#d-109)): the welcome's world content came so at 5 (L53), and its scenario
and the `Flight` (L81), since the client and server ship together and no player holds an older one.

| Kind | Direction | Body | Sent |
| --- | --- | --- | --- |
| `Welcome` | server to client | the actor's kind and ID, the sequence to send next, the server's world content (`Host::EncodeWorldContent`'s bytes), the account's role and the scenario | once, on admission |
| `Submit` | client to server | a [request](glossary.md#request): its sequence, command name, command version and payload | for each request |
| `Watch` | client to server | a venue's ID, or empty for none; and the burn its trips are [quoted](travel.md#quoting-trips) at and the ship of the player's they are for, its first when not named, or none for no trips | when the market its player looks at, or the travel screen's burn, changes |
| `Reply` | server to client | the sequence, the ledger's [receipt](glossary.md#receipt), and the actor's next sequence | at admission, then again once the request has run |
| `Account` | client to server | an admin's account command (`AccountRequest`): its verb, the player's ID, an email, a role and whether to ban | when an admin acts in the [admin panel](client.md#screens) |
| `Accounts` | server to client | the answer (`AccountReply`): why it was refused, the token issued, once, and every player's account without its digest | for each `Account` |
| `Flight` | server to client, unreliable | the step, the flown ship's transform, velocities, frame, controls and business with a berth, its station's berths' states, and up to 16 ships within 10 km, all by ID with what their thrusters fired and where their landing gear is, and whether the session steers | about 20 a second while the actor holds a helm |

Snapshots are not a Manifest kind. The server hands each session's `Query::Snapshot` to Jettison,
which sends it on the unreliable channel with the step it was taken at. A client keeps only the
newest; an older one in flight is dropped by the transport.

A request's payload is the same command payload a local caller admits, such as `Company::Move` for
`Manifest.Company.Load`. The server does not read it: `Command::Requests::Admit` checks it, as it
does for every request (see [the hosted world](world.md)).

### A session's life

This sequence shows a player connecting, sending one request and seeing it run:

```mermaid
sequenceDiagram
    participant C as Client
    participant S as Remote::Server
    participant R as Command::Requests
    participant W as World
    C->>S: hello: "manifest", version 5, token
    S->>S: Verify: token digest to actor
    S-->>C: Welcome: actor, next sequence, world content
    C->>C: ContentDifference(held, served): none
    C->>S: Submit: sequence, command, payload
    S->>R: Admit(actor, sequence, ...)
    R-->>S: receipt: Queued, order
    S-->>C: Reply: Queued
    Note over W: the next step runs the request
    S->>R: Outcome(actor, sequence)
    S-->>C: Reply: Completed, result, step
    S-->>C: snapshot: Observe(world, actor)
```

**Admission.** Jettison checks the protocol's name and version, then calls the server's verifier
with the credential. The verifier looks the token up in the token file, comparing digests in
constant time (`Remote::Resolve`). It refuses a token issued to nobody, and a token naming a
principal that is the world's own [NPC trader](glossary.md#npc-trader)
([D-097](decision-ledger.md#d-097)), as `BadCredential`; a locked account's token as `LockedOut`; and
an actor's fourth session as `ServerFull`. Only a session it admits is recorded. Once admitted, the session
is sent its `Welcome`, with the next sequence the [request ledger](glossary.md#request-ledger)
expects from that actor.

**Three sessions an actor.** An actor may hold three sessions at once, for a few frontends watching
one company ([D-082](decision-ledger.md#d-082)). Each is sent its own replies and the actor's
snapshot. They share the actor's sequences, so two sessions sending one sequence with different
content get `RequestConflict` for the second, and nothing runs twice. One of them steers the actor's
ship flown by hand: the session that last took the helm, or the first to fly while none steers, each
once that has run and succeeded, so a take that fails leaves the pilot steering. That session admits `Fly`, `Undock`, `Gear` and leaving the helm, which the others are refused `NotAuthorised` before
the ledger sees them; they still watch and trade, and a session taking the helm takes the steering
from another. A retry of a sequence already admitted is the ledger's to answer, as the request it
named, whichever session steers now, and takes no steering. A fourth session is refused as
`ServerFull` before it is admitted, so it never takes one of the server's places, and as a full server
it does not count against its address's failed attempts. The cap
is each actor's; the whole server admits 128 sessions (`kMaxSessions`), enough for a guild's 60
players with two frontends each.

**Requests.** Between steps, `Server::Poll` takes each session's waiting messages, oldest first, and
admits each as a request of the session's actor. Admission answers at once with a `Reply`: `Queued`
with its global order, `Completed` for a sequence that already ran, or `Refused` with the reason. A
refusal consumes no sequence, so the reply's next sequence tells the client to send that sequence
again. A message that is neither a `Submit` nor a `Watch`, or does not decode, closes the session as `BadMessage`. The
network never steps the world: requests wait for the next step, which runs them in admission order.

**Replies and snapshots.** After each step, `Server::Publish` sends a `Completed` reply for every
request the session queued that has now run, with its result and step. It then asks Jettison to send
snapshots. Jettison asks for a session's view at most once a second (`kSnapshotInterval`, chosen
because the economy turns hourly and journeys take minutes to days), so a snapshot may follow its
step's replies. The view is `Query::Observe` for the session's actor, as [the hosted
world](world.md#queries) says.

**Flights.** While an actor holds a helm, each of its sessions is sent a `Flight` on the unreliable
channel at most every 50 ms (`kFlightInterval`), from `Publish`: the server's step, the flown ship's
transform, velocities, physics frame, controls and business with a berth (its stage, its berth by
number and the berth's state, `FlightDocking`), the state of every berth of its station, for the pads'
lamps (some 90 bytes for 20), and the ships within 10 km of it,
nearest first, at most 16 (`kNearMetres`, `kMostNearShips`), every one by its ID and with the dock hull it is drawn as
what its thrusters fired (`Travel::Fired`, each axis's share in 127ths, as a `Fly`'s) and where its
[landing gear](travel.md#landing-gear) is;
and whether the session steers, or may, no other session of the actor steering, so a watching frontend
shows the ship without flying it. A lost one is passed by the next. A `Fly` is an ordinary `Submit`, journaled, and runs at the first step after
it arrives, never back-dated; the server waits on no pilot, and one gone silent loses the helm to
its lease ([travel: flying by hand](travel.md#flying-by-hand)). The client predicts its ship from them
([client: flying on a server](client.md#flying-on-a-server)).

**A market's tenders.** A view does not carry the galaxy's tenders. A client sends `Watch` with the
venue its player is looking at, and the session's views then also hold every tender at that venue, until
it watches another or none. It is answered by the next view, so however many are sent, a session costs
one view a second.

**Closing.** A session ends with one of Jettison's
[reasons](../../jettison/docs/networking.md#reasons). These are the ones the server chooses:

| Reason | When |
| --- | --- |
| `BadCredential` | The token is in no credential, or names an NPC's principal. |
| `LockedOut` | The token's account is locked out, at admission or once the token file says so. |
| `ServerFull` | The actor already holds three sessions. |
| `BadMessage` | A message that is not a request, or does not decode. |
| `Revoked` | The token file no longer holds the session's token: revoked, replaced or its account deleted. |
| `Shutdown` | The server is stopping, or a connection arrived after it began to stop. |

Jettison adds its own: `InboundOverflow` for a session with too many messages waiting, `Closed` for
a peer gone silent, and the handshake's refusals.

### The content check

A client must run on the world its server plays by, so a server's welcome carries its world content
and the client checks it against its own before it takes the welcome (Jettison's
[server's world content](../../jettison/docs/files-and-mods.md#the-servers-world-content)). The
server describes its session's file system once, as it is made (`Host::DescribeWorldContent`):
each mount holding world content under `defs/` or `scripts/`, by its mount name, its release and
a digest of its world files, Manifest's package first ([D-124](decision-ledger.md#d-124)). A
package of presentation alone, the engine's assets or a client's cosmetic mod, is not listed, so it
need not match; a server's overlay mounts as `mod:<identifier>`, as the shell mounts a player's
mod, so the same mod on both ends is the same package.

The client is given its own content before the welcome can arrive (`Remote::Client::Hold`): the
graphical client its session's file system's (`Host::HostedContent`), or connected with no
session its shell's, the player's writable directory left out, the console its content source's, mounted as the server
mounts its package. A welcome whose content differs is not taken: the client disconnects, never
welcomed, and `Refused` holds `Host::ContentDifference`'s words, which name the first package that
differs, such as `This client's 'manifest' 0.0.1 is not the server's: its world content differs`.
A client given nothing to check against is refused so too. The welcome's new field changed its
shape in place, with no new protocol version, as every format does until player testing
([D-109](decision-ledger.md#d-109)).

### Tokens and revocation

`manifest-token` issues and revokes tokens. Issuing makes 32 random bytes with libsodium
(`Jettison::Net::GenerateToken`), prints them once as hex, and keeps only their BLAKE2b digest. Each
actor has at most one token: issuing again replaces it. A leaked token file gives away no token.

### Accounts and roles

The token file is the server's accounts ([D-148](decision-ledger.md#d-148)). A player's account holds
their username, which is their principal's ID in the world, their email, the digest of their token,
their role and whether they are locked out:

| Command | What it does |
| --- | --- |
| `issue principal <id> --email <email> [--role player\|moderator\|admin]` | Makes a player's account, a player's role unless given, and prints its token. A player's email is required, an email belongs to one account, and a banned username or email, or the username of a player deleted, is refused. Issued again, a new token replaces the old, the email and role kept unless given. |
| `revoke principal\|administrator <id>` | Takes the token away, keeping the account; `issue` gives a new one, as for a token lost. |
| `lock <id>`, `unlock <id>` | Locks a player out, keeping the account and token, and lets them back in. |
| `role <id> player\|moderator\|admin` | Sets a player's role. An admin's powers are the account commands; a moderator's are not yet known. |
| `delete <id> [--ban]` | Deletes a player's account: their email and token go, their company passes to the AI, and their username is never issued again. With `--ban`, their username, email and Discord ID are banned. |
| `list` | Prints every account: its kind, ID, role, email, whether it has no token or is locked, and the Discord ID [`/join`](#join-from-discord) linked it to. |

An email is ASCII alone, in the common form (`name@example.org`), so no letter of another script that
looks like a Latin one passes.

An admin account is made, locked out, demoted or deleted only here, on the server.

A ban is kept as BLAKE2b of the file's `secret` and the email or username, trimmed and in lower
case, so the file names no one banned to one who guesses addresses, and a ban outlives the account
it came from. Each command takes `tokens.yaml.lock` beside the file while it reads, changes and
writes it (`Remote::EditTokens`), so the CLI and the server never write over each other. A tool waits
up to two seconds for another's lock (`kTokenLockWait`); the server, whose loop steps the world,
waits for none, and refuses an admin's edit that finds the file being changed.

A running server reads the file again when it changes. It closes, as `Revoked`, every session whose
token is gone or replaced or whose account is deleted, and as `LockedOut` every one whose account is
locked, and refuses a locked account's connection as `LockedOut`. The same commands come from an admin's client, in its admin panel, as
`Account` messages, which the server runs on the file under its lock for a session whose account is
an admin's or an administrator's. It never changes an admin's account or makes an admin from there,
so a stolen admin login cannot shut the others out; a player's is refused. For each player the file lists as `retired` whom the world still
counts as a player, it admits `Manifest.Policy.Retire` as the administrator `Server`: the player
becomes the world's own, so no client connects as them, their ships trade on autopilot as an NPC
trader's do, and any polity they direct is the AI's, its regions AI-run and, a colony's aside, for sale.
A port they were building or had bid to run goes to the Corporation that started it or bid. A server not
running then does so as it next starts, and a player deleted as their company was being founded is
retired once it is there. A retirement the server's 32 places in the queue refuse goes
again at a later poll, once they drain, so a batch of deletions finishes with no further edit.

The server reads the token file at start and fails if it cannot. Before each poll it checks the
file's modification time, and reads it again when it changed. Every session whose token is gone is
closed as `Revoked`. A file that no longer reads is logged and ignored, so the last good set stays:
a token is revoked by the CLI rewriting the file, not by the file being lost. `Remote::WriteTokens`
replaces the file whole and durably, so a running server never reads half of one.

### The server's loop

`manifest --serve` (`source/apps/manifest/main.cpp`) starts the host as every mode does (see [the
host](host.md)), opens and locks the [world directory](glossary.md#world-directory), and recovers
the world from its [journal](glossary.md#journal). Only then does it start the server, so no client
sees a world before recovery. This flowchart shows the loop that follows:

```mermaid
flowchart TD
    A["Poll: admit sessions and requests, up to 10 ms"] --> B{"a step due by the wall clock?"}
    B -- no --> A
    B -- yes --> C["Journal::Advance: the due steps, handed to the journal's thread when a flush is due, the running time observed before"]
    C --> S["Scripts: the world's events dispatched, the world as it stands to read"]
    S --> D["Publish: completed replies and snapshots"]
    D --> E{"SIGINT or SIGTERM?"}
    E -- no --> A
    E -- yes --> F["Journal::Stop: the running time observed, what was admitted run, a snapshot written"]
    F --> G["Publish, then Stop: close every session as Shutdown"]
    G --> H["Poll until the clients have their last replies, up to 2 s"]
```

The world steps at its fixed [step](glossary.md#step) against the wall clock
(`Jettison::Time::FixedStepAccumulator`), with or without clients. [Quiet
steps](glossary.md#quiet-step) are passed over at once. A clean stop admits nothing more, runs what
it admitted in one last step, answers it, and writes a snapshot, so it loses nothing. A crash loses
what ran since the last flush on the disk, 30 s by default and at most a second more: a `Completed` reply is not a durable acknowledgement
([D-113](decision-ledger.md#d-113)). The world's [running clock](persistence.md#the-running-clock), which a
frontier concession's term spends, counts from the moment the world is served: the server observes its
monotonic clock before each flush and as it stops, never its speed or its steps, so `--speed` spends no
term, and a crash loses the running time of the steps it loses. How the journal, snapshots and backups work is in [saves, the
journal and backups](persistence.md).

The mods' scripts run in the server's session as in a client playing alone ([the host](host.md)):
after each advance the server gives them every event the world raised (`ScriptHost::Dispatch`),
with a snapshot of the world as it then stands to read (`Sim::Capture`, `ScriptHost::ReadFrom`), and
the journal writes their keys into each snapshot. A replay gives them nothing: they send no command, so
the world replays without them.

### Retries across reconnects

A client that loses its connection without hearing a request complete reconnects, as a new client,
and calls `Client::Retry` with the sequence it first sent. The ledger answers a sequence it already
ran as `Completed` with the original result, order and step, and never runs it twice. A sequence the
journal lost in a crash is free again: the welcome names the sequence after the last one the journal
kept, and the client sends what it lost again, in order. Sending a later one first is `SequenceGap`.
The `remote` suite proves this across a crash with two players on three sessions
([R08](history/stage-5-recovery-plan.md#reconnect-and-recovery-r08-2026-11-24)). The console, the
terminal UI and the graphical client dial again after a lost connection and send what they had not
heard complete, each from a `Remote::Outbox` ([the console](console.md#connected-to-a-server), [server
play](client.md#server-play), [D-125](decision-ledger.md#d-125), [D-126](decision-ledger.md#d-126));
the `console` and `client_model` suites prove a buy resent so runs once. An outbox matches an
admission's answer to the oldest request it sent under that sequence and has not heard answered, as
the server answers in the order sent. After a refusal the next sequence is the server's, past any
request already sent that the server reaches in turn: another of the actor's sessions may have used the
refused sequence, and the ones after it are then admitted. The rest are refused as a gap and give back
no sequence, so the new requests that take their sequences are kept apart from them. A session the
server cannot queue an answer for is closed, so its client dials again and asks the ledger.

### Bounds

Every resource a client can make the server spend is bounded, here or in Jettison
([bounds](../../jettison/docs/networking.md#bounds)):

| Bound | Value | Where |
| --- | --- | --- |
| Sessions an actor | 3 | `kSessionsPerActor`, `source/game/remote/src/Server.cpp` |
| Sessions in all | 128 | `sessions` in [the settings file](#the-settings-file) |
| Connections waiting to be admitted | 64, each for up to 2 s | `waiting` in the settings file |
| Connections from one address | 10; past it a new one goes unanswered | `connectionsPerAddress` in the settings file |
| Failed attempts from one address | 4 a minute; past it `TooManyAttempts` | `failedAttemptsPerMinute` in the settings file |
| Requests an actor may have queued | 32; one more is `QueueFull` | `Command::kPendingPerActor` |
| Request payload | 4,096 bytes; more is `PayloadTooLarge` | `Command::kMaxPayloadBytes` |
| Messages waiting in a session | 256; one more closes it as `InboundOverflow` | Jettison's `maxInbound` |
| A message, either way | 512 KiB | `Remote::kMaxMessageBytes` |
| Snapshots to a session | one a second | `kSnapshotInterval` |
| A watched venue's ID | 256 bytes; more is `BadMessage` | `Remote::kMaxVenueIdBytes` |

The longest message is a snapshot. The limit is three times the trading scenario's 63,567-byte view
at step 0 (measured 2026-11-23), which Jettison's 64 KiB default dropped ten orders later. It bounds
a view as it expands: on the wire a view goes packed, or as its difference from the one the client
last acknowledged (Jettison's [J108](../../jettison/docs/kanban/03-done/network-and-scripts/p2-ft-j108-snapshots-compressed.md) and
[J109](../../jettison/docs/kanban/03-done/network-and-scripts/p2-ft-j109-snapshot-deltas.md)), so it
crosses well under the 256 KiB at which an unreliable message still crosses whole. A view longer
than the limit is logged and not sent. With each known venue's fees in it ([stations](stations.md#saves-and-the-snapshot)), a new
player's view in that scenario, twelve markets at step 2, is 89,618 bytes, 7,431 of them the fees
(measured 2026-11-28): under half the limit. It stays there as the world ages, 88,356 to 89,796 bytes
from day 0 to day 90 (`manifest-views`, measured 2026-12-07), since a view holds no tenders but its
player's own and the watched venue's; with every tender in it, it was 162,269 bytes at day 30
([L75](kanban/03-done/economy/p0-ft-l75-station-tenders-trimmed-in-the-view.md)).

### Connections are sealed

Every message is sealed to keys made, connection by connection, with the server's key
([D-081](decision-ledger.md#d-081)): the token in the hello included, so no one on the path reads it
or poses as the server. How the handshake and the sealing work is Jettison's
([networking](../../jettison/docs/networking.md),
[J01](../../jettison/docs/kanban/03-done/network-and-scripts/p2-ft-j01-encryption.md)). TLS is not used, since it does not run over UDP.

The server reads its secret key at start (`Remote::ReadServerKey`) and fails, naming the file, when
the file is missing or holds no key. `manifest-token key` writes it through Jettison's durable
write, 0600 from the moment it is made, in a 0700 directory when it is the default place, and refuses to
replace a key already there unless given `--replace`.

A client pins the server's public key from its server list (`Remote::ReadServers`,
`Remote::PinnedKey`), looked up by the endpoint exactly as `connect` takes it. A server that does
not hold the pinned key is closed as `KeyMismatch` before the token is sent, and so is a client
pinning another server's key. The list is the player's `$XDG_CONFIG_HOME/manifest/servers.yaml`
when it is there, else the one the build ships beside its content
(`share/manifest/servers.yaml`, from `source/apps/manifest/servers.yaml`), which is how a test build
carries its server's key (`Host::DefaultServers`). The graphical client's server picker keeps, in the
player's list, the name they gave each server they save and their token for it beside its pin,
writing the list whole and its owner's alone, 0600 ([D-128](decision-ledger.md#d-128),
[choosing a server](client.md#choosing-a-server)); the console reads the list as before. A secret
lost or leaked is a new key, and every client given its public half.

## Using it

### Issue tokens and serve

Issue a token for the administrator and an account for each player, with their email. The token
goes to stdout, once, for the operator to copy and mail; the file keeps its digest. Without
`--tokens`, the file is `$XDG_CONFIG_HOME/manifest/accounts/tokens`, its directories made private to
their owner. The accounts have a directory of their own so that the [Discord
endpoint](#join-from-discord) can be given them and nothing else ([D-151](decision-ledger.md#d-151)):

```console
$ manifest-token --tokens tokens.yaml issue administrator Operator
ae8475f14e506e608a1370e388f4b372856a5e8068ab58bd0520699b45fb5c0b
$ manifest-token --tokens tokens.yaml issue principal Ada --email ada@example.org --role admin
fc13eaaa61c2c47a6af3381d3ea9b67441faaeddf22bb2a3861bc006f0e150b5
$ manifest-token --tokens tokens.yaml issue principal Bea --email bea@example.org
5d0c…91e7
$ manifest-token --tokens tokens.yaml lock Bea
$ manifest-token --tokens tokens.yaml list
administrator Operator
principal Ada admin ada@example.org
principal Bea player bea@example.org (locked)
$ manifest-token --tokens tokens.yaml delete Bea --ban
```

The file then holds only digests, the accounts' emails and roles, and the bans:

```yaml
version: 1
tokens:
  - digest: 0410fc237a9af6af85d650d831561e3c3fdcc4bc84ad4989214768272c1abb97
    kind: Administrator
    id: Operator
    email: ""
    role: Player
    locked: false
  - digest: 8490b9c3bb0bd18ed685d8f65ee19aa6c20c1e3b81d38fcd8abde14d09d193fe
    kind: Principal
    id: Ada
    email: ada@example.org
    role: Admin
    locked: false
secret: 3f6b…a204
banned: [91c2…7d10, e04a…5b38]
retired: [Bea]
```

`manifest-token` exits 1 for a command refused, such as a token to revoke that is not there or a
banned name, or a file that cannot be read or written, and 2 for a bad command line.

Make the server's key once. The public half goes to stdout, for every client to pin, and the
server names it again in its serving line at each start; the file keeps the secret, 0600. Without `--key`, the file is `$XDG_CONFIG_HOME/manifest/server-key`.
A key already there is kept, and the command exits 1, unless `--replace` is given:

```console
$ manifest-token --key server-key key
3c0f2a1e9b7d4c5a8e6f1d2b3a4c5e6f7a8b9c0d1e2f3a4b5c6d7e8f9a0b1c2d
$ manifest-token --key server-key key
server-key already holds a key: --replace makes a new one, which every client must then pin
```

Start the server. `--serve` follows the host's own options (`--content`, `--scenario`, `--overlay`;
see [the host](host.md)):

```console
$ manifest --scenario stargates --serve --world world --tokens tokens.yaml --key server-key \
    --backups backups
[info] [manifest] ready, from .../share/manifest/manifest.pack, scenario stargates
[info] [manifest] serving on 127.0.0.1:47720 at step 0, world 3d8facdd32ac93e5b0e26772a7c9b08f at batch 0, key 3c0f2a1e9b7d4c5a8e6f1d2b3a4c5e6f7a8b9c0d1e2f3a4b5c6d7e8f9a0b1c2d
^C
[info] [manifest] stopping at step 161, batch 1, 0.0 s dropped
```

| Option | Default | What it sets |
| --- | --- | --- |
| `--world <directory>` | `$XDG_DATA_HOME/manifest/world` | The world's directory, made or recovered, held by one server at a time |
| `--tokens <file>` | `$XDG_CONFIG_HOME/manifest/tokens` | The token file; the server fails to start without one |
| `--key <file>` | `$XDG_CONFIG_HOME/manifest/server-key` | The server's secret key; the server fails to start without one |
| `--settings <file>` | `$XDG_CONFIG_HOME/manifest/server.yaml` | [The settings file](#the-settings-file); the server keeps its defaults when the default one is not there, and fails to start when a named one cannot be read |
| `--address <ipv4>` | `127.0.0.1` | The address to listen on, dotted IPv4; `0.0.0.0` for every interface. Given over the settings file's |
| `--port <n>` | `0` | The UDP port; 0 takes an ephemeral one, which the serving line names. Given over the settings file's |
| `--flush-seconds <n>` | 30 | How often the journal is written: the most a crash loses, a second more on a slow disk |
| `--snapshot-seconds <n>` | 3,600 | How often a snapshot and its backup are written |
| `--backups <directory>` | `$XDG_DATA_HOME/manifest/backups` | Where backups go, outside the world's directory |
| `--status-seconds <n>` | 60 | How often the status line is logged |
| `--speed <n>` | 1 | For development: simulated seconds a real second, up to 1,000,000, or as many as the machine can step |

Each option may be given once, and an interval must be at least a second. The flush and snapshot
intervals and the backups are [persistence](persistence.md)'s. They are simulated time, so a fast
server writes that much more often: give it longer ones. A bad command line exits 2; a start that fails, such as a token
file that cannot be read, exits 1.

### The settings file

What an operator sets without a rebuild is in a YAML file of the server's, every setting optional
([D-146](decision-ledger.md#d-146)). The defaults, here, are a public host's, so a server hosted on the
internet as it comes is safe:

```yaml
version: 1
address: 0.0.0.0             # dotted IPv4, empty for every interface; 127.0.0.1 unless given
port: 47720                  # 0 takes an ephemeral one
sessions: 128                # admitted at once: a guild's 60 players, two frontends each
waiting: 64                  # connections not yet admitted, places enough for players joining
connectionsPerAddress: 10    # 0 for no bound
failedAttemptsPerMinute: 4   # 0 for no bound
launchRegions: 0             # generated regions a new world starts with, 100 at most
```

`launchRegions` is read as a world is made and changes nothing in one already made: the regions are generated in the
world's first step ([region supply](governance.md#region-supply)). In a scenario with an `openShare` they stop short
once the share open to founding reaches its `most`.

An address past `connectionsPerAddress` is ignored, as a server past its waiting places is. A
handshake refused for any reason but a full server counts against its address, and one refused
`failedAttemptsPerMinute` times in a minute is closed as `TooManyAttempts` until the first of them is
a minute old, and logged, naming the address, for a firewall to read. Admissions do not count, so
players reconnecting after a restart do not lock themselves out. The bounds are Jettison's
([bounds](../../jettison/docs/networking.md#bounds)).

### The word filter

What no player may name a company or a ship ([the rules](companies.md#the-word-filter)) is the package's
`filters/names.yaml`. A server adds and takes out words with an [overlay](content.md#mods-and-overlays) of its own, given to
`--overlay`, with a `mod.yaml` and `filters/names.patch.yaml`:

```yaml
version: 1
words:
  en: !append [zorg, "*blarg*"]
  de: !remove [arsch]
  nl: [klootzak]             # another language's, all of them
```

The list is read as the server starts, and a word that is not one stops it, named. A pack of the package's world alone
(Jettison's packer with `--server`), which no bundle of Manifest's is, has no list: the server warns that it holds names to
none, and an overlay with a `filters/names.yaml` of its own gives it one. Players need no copy: the
[content check](#the-content-check) does not list it. Names given before a word was listed stay; an administrator
renames a ship with the console's `ship moderate`, and it stays as they name it.

### Host it as a service

The [bundle](host.md#the-distribution) carries a systemd service for a server's machine, in
`share/manifest/systemd/`. It runs the server as a user of its own, `manifest`, with a read-only
system, no home directories, no new privileges and no capabilities, and restarts it when it fails.
What it writes goes in three places:

| Place | What |
| --- | --- |
| `/var/lib/manifest` | The world and its hourly backups |
| `/etc/manifest` | The settings file and the server's key, and the token file in `accounts/` |
| `/var/log/manifest` | Crash reports |

Its log goes to a journal of its own, the `manifest` namespace, kept 14 days since its lines name
players' addresses (`journald@manifest.conf`). A timer copies the newest backup once a day to a disk
mounted from another machine and keeps the copies 30 days (`manifest-backup-copy`). An hour of play is
the most a lost machine costs, and an older copy covers a mistake noticed within a month.

Install it from the tarball, as root:

```sh
tar -xzf manifest-<version>-<tree>-linux-x86_64.tar.gz -C /opt
ln -sfn /opt/manifest-<version>-<tree>-linux-x86_64 /opt/manifest
cd /opt/manifest/share/manifest/systemd
cp manifest.service manifest-backup-copy@.service manifest-backup-copy@.timer /etc/systemd/system/
cp journald@manifest.conf /etc/systemd/
cp manifest.sysusers /etc/sysusers.d/manifest.conf && systemd-sysusers
install -d -o manifest -g manifest -m 0700 /etc/manifest
```

Then make the key and the administrator's token as the server's user, and give the endpoint in the
settings file, `/etc/manifest/server.yaml` ([the settings file](#the-settings-file)), with the port
open in the firewall for UDP:

```sh
sudo -u manifest /opt/manifest/bin/manifest-token --key /etc/manifest/server-key key
sudo -u manifest /opt/manifest/bin/manifest-token --tokens /etc/manifest/accounts/tokens issue administrator Operator
printf 'version: 1\naddress: 0.0.0.0\nport: 47720\n' | sudo -u manifest tee /etc/manifest/server.yaml
systemctl daemon-reload
systemctl enable --now manifest
journalctl --namespace=manifest -u manifest -f
```

The service serves the `trading` scenario; another is given by a drop-in (`systemctl edit manifest`)
that clears `ExecStart=` and gives the line again. Players' accounts are made as in [issue tokens and
serve](#issue-tokens-and-serve), with `--tokens /etc/manifest/accounts/tokens`, from an admin's client,
or by the players themselves through [Discord](#join-from-discord).

**The daily copy.** Mount a disk of another machine (NFS, SMB or sshfs) owned by `manifest`, at
`/mnt/manifest-copies` say, and start the timer for that path:

```sh
systemctl enable --now "manifest-backup-copy@$(systemd-escape -p /mnt/manifest-copies).timer"
```

Each copy is `<the mount>/<UTC date>/<backup>`, written under another name and renamed once it is
on the disk. A copy that finds no mount there fails rather than fill the server's own disk.

**A restore drill.** Restore a copy into a new directory, which checks it to the step it was taken
at; to serve it, stop the server and move it in place of the world:

```sh
sudo -u manifest /opt/manifest/bin/manifest --scenario trading \
    --restore /mnt/manifest-copies/<date>/<backup> --world /var/lib/manifest/restored
systemctl stop manifest
mv /var/lib/manifest/world /var/lib/manifest/world.old
mv /var/lib/manifest/restored /var/lib/manifest/world
systemctl start manifest
```

**Upgrades** are by hand: unpack the new bundle beside the old one, point `/opt/manifest` at it and
restart. Until player testing a world loads only in the build that made it
([D-111](decision-ledger.md#d-111)), so a new build starts a new world; keep the old bundle to serve
the old one.

### Host it on NixOS

On NixOS the same server is a module, `services.manifest`, in Manifest's flake (`nix/module.nix`). It
runs the bundle's tarball as it is, with its programs' loader pointed at Nix's glibc
(`nix/package.nix`), so no nix-ld is needed ([D-150](decision-ledger.md#d-150)). The services are
those of [host it as a service](#host-it-as-a-service), except that the token file and the key are in
`/var/lib/manifest` (the token file in `accounts/`), since the server writes the token file and NixOS
owns `/etc`:

```nix
{
  inputs.manifest.url = "github:ivanhawkes/manifest/feature-base";
  outputs = { nixpkgs, manifest, ... }: {
    nixosConfigurations.host = nixpkgs.lib.nixosSystem {
      system = "x86_64-linux";
      modules = [
        manifest.nixosModules.default
        {
          services.manifest = {
            enable = true;
            bundle = ./manifest-0.0.1-<tree>-linux-x86_64.tar.gz;
            scenario = "trading";
            settings.port = 47720;       # the settings file's keys; address 0.0.0.0 unless given
            openFirewall = true;
            backupCopy = "/mnt/manifest-copies";   # another machine's disk, owned by manifest
            discord = {                                  # see "Join from Discord"
              enable = true;
              settings = { publicKey = "…"; guild = "…"; role = "…"; address = "192.168.1.10"; proxy = "192.168.1.1"; };
              allowFrom = [ "192.168.1.1" ];             # the reverse proxy
            };
          };
        }
      ];
    };
  };
}
```

The server waits, rather than fails, until its key and a token are made:

```sh
sudo -u manifest manifest-token --key /var/lib/manifest/server-key key
sudo -u manifest manifest-token --tokens /var/lib/manifest/accounts/tokens issue administrator Operator
systemctl start manifest
```

`scripts/test-nixos.sh <bundle.tar.gz>` boots a NixOS machine in a VM with the module on that
bundle: it checks that the server waits for its key and token, serves and stops, that the
newest backup's copy on a second disk restores at the step it stopped at, and that the Discord
endpoint answers a `/join` signed as Discord signs one with a new player's token, seeing nothing of the
state directory but the accounts. It needs KVM and takes about two minutes; it is not in the gate.

### Join from Discord

`manifest-discord` lets a member of the game's Discord server make their own account: `/join`,
the first time with their email, and the reply, which they alone see, is their token. A later `/join`
gives a new token in place of the old, as for one lost ([D-151](decision-ledger.md#d-151)). Discord
posts each use of the command to the endpoint over HTTPS, so it runs behind a reverse proxy, such as
Caddy on the firewall; it makes no connection of its own and holds no secret.

Who may join is a role: only a member of the server named in the settings, holding the role named
there and past the server's membership screening. Their account is named their Discord username and
linked to their Discord ID, so a member who renames still gets their own account's token. `/join`
never hands over an admin's or a moderator's account, or a locked one: those are the operator's. A
username another account has or had is refused, and an email the accounts refuse is refused with one
message, banned or another's alike, so the reply tells no one whose email is whose.

**What it takes.** The endpoint reads every request as data from anyone, so it reads as little as it
can before it knows the request is Discord's:

- **The head:** printable ASCII alone, at most 8 KiB, 64 headers of at most 1 KiB each, a request line
  of a method, a target of at most 256 characters and HTTP/1.0 or 1.1, and header names of letters,
  digits and hyphens. A POST alone, to the settings' path, with a stated `Content-Length` of at most
  32 KiB and no `Transfer-Encoding`; each header it reads given once.
- **The signature:** Ed25519 by the application's public key (libsodium), over the timestamp and the
  body, checked before the body is parsed. The timestamp must be within five minutes of the clock and
  the same request is answered only once, so a request copied in transit cannot be replayed.
- **The fields it uses:** each bounded and matched whole by a pattern of ASCII alone: Discord IDs are
  digits, the username Discord's own form (`[a-z0-9_.]{2,32}`), the email as the accounts take it.
  What else Discord sends, a display name in any script, say, is not read.
- **The time:** Discord gives a reply up after three seconds, so a token is issued within two of the
  request's start or not at all: past them, waiting for the accounts while the operator's tools or other
  joins change them, say, the member is told to try later and keeps the token they had. A reply that
  cannot be sent is logged with its status and why.
- **The limits:** 30 requests a minute from a client, counted before the body is read; behind the
  proxy, the client is the last address the proxy added to `X-Forwarded-For`, which the endpoint
  trusts from the proxy's address alone; an IPv4 address mapped into IPv6 counts as the IPv4 one. Three joins a member in ten minutes. Sixteen connections at
  once, a seventeenth closed unread, each given five seconds for its request. Every table it keeps is
  bounded, so a flood of addresses or requests cannot grow it.

Its service sees the accounts' directory and its settings file and nothing else of the server's,
not its key, world, backups or crash reports. It answers only the addresses its unit allows, runs
as `manifest` with no capabilities, a system-call filter and no writable memory that executes, and
logs to the `manifest` journal. It never logs a token.

**Set it up.** In Discord's developer portal, make an application; note its ID and public key, and on
its Bot page reset and copy its token, which is needed once, to register the command. Add the
application to the Discord server with
`https://discord.com/oauth2/authorize?client_id=<application ID>&scope=applications.commands`, and
register `/join` there (the guild's ID from Discord's developer mode, "Copy Server ID"):

```sh
curl -X PUT "https://discord.com/api/v10/applications/<application ID>/guilds/<guild ID>/commands" \
  -H "Authorization: Bot <bot token>" -H "Content-Type: application/json" \
  -d '[{"name":"join","description":"Your Manifest token, seen by you alone","contexts":[0],
        "options":[{"type":3,"name":"email","description":"Your email, the first time",
                    "required":false,"max_length":254}]}]'
```

Then, on the server's machine, the settings file, `/etc/manifest/discord.yaml`, owned by `manifest`,
mode 0600 (`Discord::Settings`):

```yaml
version: 1
address: 192.168.1.10          # the server's own address, which the proxy forwards to
port: 47721
path: /interactions
publicKey: <the application's public key>
guild: "<the Discord server's ID>"
role: "<the player role's ID>"
proxy: 192.168.1.1             # the proxy's address, whose X-Forwarded-For names the client
welcome: |                     # added to the reply: printable ASCII, at most 1,000 characters
  Server: game.example.org:47720
  Key: 3c0f…1c2d
```

Install and start the unit, and allow the proxy's address, which the unit's `IPAddressAllow`
otherwise limits to localhost:

```sh
cp /opt/manifest/share/manifest/systemd/manifest-discord.service /etc/systemd/system/
systemctl edit manifest-discord      # [Service] then IPAddressAllow=192.168.1.1
systemctl daemon-reload
systemctl enable --now manifest-discord
```

On the firewall, Caddy gives the endpoint a name and HTTPS, and forwards that path alone. In a
Caddyfile, or OPNsense's Caddy plugin as a domain with one handler:

```text
discord.example.org {
    request_body {
        max_size 32KB
    }
    handle /interactions {
        reverse_proxy 192.168.1.10:47721
    }
    respond 404
}
```

The firewall's own limit on new connections from a source (pf's `max-src-conn-rate`, a rule's
advanced options in OPNsense) stops a flood before it reaches Caddy. Last, give the application's
Interactions Endpoint URL in the developer portal, `https://discord.example.org/interactions`: Discord
checks it there with a PING and a request it signed wrongly, which must be refused, before it keeps it.
Give the player role to whom you invite, and they type `/join email:you@example.org`.

### Watch it run

Every status interval the server logs what a soak watches
([L01](kanban/01-to-do/hosting-and-recovery/p8-ft-l01-hardening-capacity-and-a-soak.md)):

```console
[info] [manifest] status: step 120, 0.0 s dropped (0.0 s since the last), 0 sessions, 2 requests run, longest poll 10.1 ms, advance 8.4 ms (flush 0.0 ms, snapshot 8.3 ms), write 20.2 ms, publish 0.0 ms, resident 37.6 MiB, world 0.6 MiB, backups 0.0 MiB, sent 0.0 MiB (0.0 KiB/s), received 0.0 MiB (0.0 KiB/s)
```

| Figure | What it is |
| --- | --- |
| dropped | Simulation time the step could not keep to the wall clock, since the start and since the last line: a number that grows is a server falling behind. A stall of up to a second is caught up, not dropped. With `--speed`, it is the speed asked for and not reached |
| sessions, requests run | Sessions admitted now; requests the world ran since the last line |
| longest poll | The longest wait for and admission of what arrived, the 10 ms wait included |
| longest advance | The longest run of due steps, with what its flush and snapshot held of it (`Host::Journal::TakeCosts`): making them, and any wait for a disk that has fallen behind |
| write | The longest a flush, or a snapshot with its backup, took from being handed to the journal's thread to being seen on the disk: near the flush interval, the disk is not keeping up |
| longest publish | The longest sending of replies and snapshots |
| resident, world, backups | The process's resident memory, from `/proc`, and the bytes under the world's and the backups' directories |
| sent, received | Every connection's sealed bytes since the start, and their rate since the last line (Jettison's `TotalTraffic`, [J107](../../jettison/docs/kanban/03-done/network-and-scripts/p2-ft-j107-traffic-counted-per-session.md)); ENet's headers and acknowledgements are the host's to count |

### Load it with bots

`manifest-bot` plays as several players at once, one session a token, for the capacity profile and the
soak. Each player provisions its company if the server has not, asking again while the starter venue
has no room, then sets its ship trading on its own, as a player's does on autopilot and the world's own
traders do ([policies](policies.md)). It sets the same again every interval, one request at a time, each
after the snapshot that shows what the last did: that changes nothing, and keeps the server's requests
under load. It plays through Client's model, so a lost connection is dialled
again and what was not heard complete is sent again, as the graphical client does
([D-125](decision-ledger.md#d-125)). Its token file holds a token a line, as `manifest-token issue`
prints them:

```console
$ for name in Ada Bea Cyd; do manifest-token --tokens tokens.yaml issue principal "Bot$name" --email "bot-$name@bots.invalid"; done > bot.tokens
$ manifest-bot --scenario stargates --server 127.0.0.1:47720 --key 3c0f…1c2d --tokens bot.tokens \
    --seconds 600 --interval-ms 2000
[info] [bot] player 1 (BotAda): 25000 credits, 4 sent, answered: Succeeded 4; refused before sending: none; 1 reconnections, 0 unanswered
[info] [bot] 3 players: every request answered
```

After `--seconds` (60 unless given) it sends nothing more and waits up to 45 s for every request it
sent to be answered, then prints a line a player: its credits, how the server answered each request, those its
model refused before sending, its reconnections, and any unanswered. It exits 0 when every request
was answered, 1 when one was not or the run could not start, and 2 for a bad command line. It is a
development tool, not in the release bundle. Its players all come from one address, so a load past ten
needs `connectionsPerAddress: 0` in the server's [settings file](#the-settings-file). A journey takes minutes to days, so a long life is run with
the server's `--speed`; a bot acts on a view a real second, so the faster the server, the fewer its
requests a simulated day.

### Play from the console or the terminal UI

The console's `connect <host:port> <token>` plays on a server as the token's actor, and `disconnect`
leaves it while the world goes on. It pins the key the [server list](#connections-are-sealed) gives
the endpoint, and refuses an endpoint the list does not name. A player adds a server to their own
list, `$XDG_CONFIG_HOME/manifest/servers.yaml`, with the public key its operator gave them:

```yaml
version: 1
servers:
  - endpoint: 127.0.0.1:47720
    key: 3c0f2a1e9b7d4c5a8e6f1d2b3a4c5e6f7a8b9c0d1e2f3a4b5c6d7e8f9a0b1c2d
```
 While connected, `observe`, `provision`, `cargo`, `trade`,
`cancel`, `travel`, `service`, `fit`, `policy`, `refuel`, `fees`, `found`, `tender`, `project` and
`development` go to the server, and take no principal: the actor is the
token's. `step` and `book` are refused, since the server steps its own world and the book is the
host's view. The terminal UI shows the connection in its side pane. These lines are from the
`console` suite (`source/tools/console/tests/ManifestConsoleTests.cpp`):

```text
> connect 127.0.0.1:47720 <administrator token>
Connecting to 127.0.0.1:47720.
Connected to 127.0.0.1:47720 as Operator; your next request is 1.
> provision Ada "Ada Freight"
Sent request 1 to the server.
Request 1 queued in order 1: it runs at the server's next step.
Request 1: Succeeded at step 0.
> connect 127.0.0.1:47720 <Ada's token>
Connected to 127.0.0.1:47720 as Ada; your next request is 1.
> cargo load Ship1 VenueKaupangr ItemCopper 1
Sent request 1 to the server.
Request 1 queued in order 2: it runs at the server's next step.
Request 1: InsufficientStock at step 1.
> trade buy VenueKaupangr ItemFurs 1 0.5
Sent request 2 to the server.
Request 2 queued in order 3: it runs at the server's next step.
Request 2: Succeeded at step 2.
> disconnect
Disconnected from 127.0.0.1:47720.
```

The console's commands themselves are in [the console and the terminal UI](console.md).

### Play from the graphical client

`manifest_client --connect <host:port> --token-file <file>` plays on a server as the token's actor,
pinning the key from the same server list, with no local world; a server the player saved and picks
on the client's [server picker](client.md#choosing-a-server) is played the same way. The player
founds their company from the start screen or the console's `found`, and the screens are made from
the server's snapshots ([server play](client.md#server-play)). Its model flies a ship on the server,
predicted, and the window shows it ([flying on a server](client.md#flying-on-a-server)).

### Write a client in C++

A frontend makes a `Remote::Client` with the server's public key, gives it its own world content,
polls until it is welcomed, then submits payloads. This is from `source/game/remote/tests/RemoteTests.cpp`, where `Await` polls both
ends until the reply arrives:

```cpp
Client player{"127.0.0.1", port, serverKey, adaToken};
player.Hold(Jettison::Host::DescribeWorldContent(files));
// Poll until player.Welcomed() is set, or player.Closed() gives the reason it was refused:
// KeyMismatch for a server that does not hold the key, and player.Refused() the content's difference.
const std::vector<std::byte> move = Jettison::Serialise::BinaryArchive::Write(
    Company::Move{"Ship1", "VenueJorvik", "ItemCopper", 1},
    Jettison::Serialise::FormatVersion{Company::kVersion});
const std::uint64_t sequence = player.Submit(Company::kLoad, Company::kVersion, move).value();
// player.Poll() returns the replies: Queued at admission, then Completed once the step has run.
// player.Latest() holds the newest Query::Snapshot.
```

After a reconnect, a request whose completion never arrived is sent again under its first sequence:

```cpp
Client again{"127.0.0.1", port, serverKey, adminToken};
REQUIRE(served.Welcome(again));
REQUIRE(again.Retry(sequence, Company::kProvision, Company::kVersion, Provision("Ada")));
CHECK(
    served.Await(again, sequence, Receipt::Status::Completed).value().result == Result::Succeeded);
```

## Limits and open work

- One key a server, pinned: a new key means every client given its public half. A client with no
  entry for an endpoint does not connect; there is no trust on first use.
- Capacity profiling and an unattended soak before public hosting
  ([L01](kanban/01-to-do/hosting-and-recovery/p8-ft-l01-hardening-capacity-and-a-soak.md)).
- A request pending when its session closes is reported to a later session only when it is retried.
- A session closing while its actor reconnects in the same poll counts against the cap until the
  server hears it go, so the reconnect may meet `ServerFull` and try again.
- A view must fit `kMaxMessageBytes` as it expands, and a larger one is not sent: a new player's
  is at 85% of it by a world's thirtieth day.
- No IPv6, as Jettison's ENet has none.
- The Discord endpoint's limits are its own and each host's: a flood from many addresses is the
  firewall's to stop. Its fuzz targets ran 30 minutes each on 2026-12-09, a request's bytes and a
  signed interaction, 75 million inputs together, with nothing found
  ([fuzzing](build-and-gates.md#fuzzing)).

## Decisions

The settled choices are in [decisions](decision-ledger.md#the-dedicated-server-and-remote-clients):
the split between Jettison's networking and Manifest's server ([D-057](decision-ledger.md#d-057)),
UDP through ENet ([D-079](decision-ledger.md#d-079)), bearer tokens
([D-080](decision-ledger.md#d-080)), every connection sealed to the server's key
([D-081](decision-ledger.md#d-081)),
and three sessions an actor ([D-082](decision-ledger.md#d-082)). How the server came to be is in the
records: the [network
contract](history/gameplay-and-server-plan.md#network-contract-n01-2026-11-20), [the dedicated
server](kanban/03-done/foundation/p2-ft-n02-the-dedicated-server-and-remote-tui.md) and [several
clients](kanban/03-done/foundation/p2-ft-n03-several-clients-and-reconnects.md).

## Source

- `source/game/remote`: the module, on `query`, `host` and `Jettison::Net`.
  - `include/manifest/remote/Protocol.h`: `kProtocol`, `kVersion`, `kMaxMessageBytes`, `Kind`,
    `kMaxVenueIdBytes`, `Welcome`, `Submit`, `Reply`, `Watch`, `RegisterTypes`.
  - `include/manifest/remote/Server.h`: `Server` (`Poll`, `Publish`, `Stop`, `Stopping`,
    `PublicKey`, `SessionCount`, `Traffic`).
  - `include/manifest/remote/Client.h`: `Client` (`Hold`, `Poll`, `Submit`, `Retry`, `Watch`, `Disconnect`,
    `Welcomed`, `Closed`, `Refused`, `Latest`).
  - `include/manifest/remote/Tokens.h`: `Credential`, `TokenFile`, `ReadTokens`, `WriteTokens`,
    `Resolve`.
  - `include/manifest/remote/Keys.h`: `ReadServerKey`, `WriteServerKey`, `PinnedServer`,
    `ServerList`, `ReadServers`, `PinnedKey`.
- `source/apps/discord`: `manifest-discord` and its module, on `remote`, libsodium and yaml-cpp.
  - `include/manifest/discord/Http.h`: `ParseHead`, `RequestHead`, `Refusal`, `Response`,
    `FormatResponse`, `SendResponse`, and the bounds.
  - `include/manifest/discord/Interactions.h`: `Settings`, `ReadSettings`, `CheckSettings`, `RateLimit`,
    `Join`, `Endpoint` (`Screen`, `Handle`).
  - `main.cpp`: the socket, a thread a connection.
- `source/apps/manifest/main.cpp`: `--serve`, its loop and status line;
  `source/apps/manifest/token.cpp`: `manifest-token`; `source/apps/manifest/bot.cpp`: `manifest-bot`; `source/apps/manifest/views.cpp`:
  `manifest-views`, a new player's views over a world's first days; `source/apps/manifest/traders.cpp`: `manifest-traders`,
  companies on standing policies with no server, and where their ships go, or with `--visits` ships on them only in a
  player's visits (L76); `source/apps/manifest/servers.yaml`: the server list a build ships;
  `source/apps/manifest/service/`: the systemd services, the Discord endpoint's among them, the daily copy's script, timer and service, the
  journal's namespace and the user; `flake.nix` and `nix/`: the NixOS module, the bundle as a package
  and the module's VM test (`scripts/test-nixos.sh`).
- Tests: the `remote` suite (`source/game/remote/tests/RemoteTests.cpp`); `cli_serve`
  (`source/apps/manifest/serve-smoke.sh`: served with no client, killed, recovered, stopped,
  restored, and its key made, refused a replacement unasked, and refused missing or holding no key);
  `bot_smoke` (`source/apps/manifest/bot-smoke.sh`: three bot players through a kill and restart,
  every request answered, each reconnected, and the status line naming their sessions and traffic);
  `cli_serve_missing_tokens`, `cli_serve_no_home`, `token_no_home`, `token_revoke_none`,
  `token_no_arguments`; the `discord` suite (`source/apps/discord/tests/DiscordTests.cpp`: heads within
  and past their bounds, settings of their form, signatures, replays, the limits, joins made, renewed
  and refused, one out of time issuing nothing, and a reply that cannot be sent) and `discord_smoke` (`source/apps/discord/discord-smoke.sh`: the socket's refusals, its
  connections at once, an idle one timed out and a client's limit), and its fuzz targets' seed replays
  `fuzz_discord_request` and `fuzz_discord_interaction`, in the `clang-fuzz` tree; the `console` suite's connect case; the graphical client's `client_model`
  server case and `client_serve` (`source/apps/client/client-serve.sh`).
