# Review: remote

Reviewed at `6b08c8d`, 2026-12-12, by Sol at high effort.

The server and frontends share the world's request ledger, and the loopback suite covers recovery and
view isolation. Fix sequence reuse after a refusal first, so a late reply cannot make a frontend
forget a different request whose outcome is still unknown.

## Findings

### 1. [bug] [high] A late refusal can remove a newer request from the outbox

- **Where:** `source/game/remote/src/Client.cpp:196` (`Outbox::Send`), `:208` (`Hear`) and
  `:218` (`Welcome`), `source/game/command/src/Requests.cpp:148` (`Requests::Admit`), and
  `source/apps/client/src/ClientModel.cpp:626` (`Receive`) and `:886` (`Pilot`).
- **Now:** The frontends can have several requests awaiting admission, especially with flight
  controls sent up to 20 times a second. If a request takes sequence N and is refused at admission,
  `Hear` rewinds to N while N+1 may still be in flight. Two new sends then reuse both numbers.
  The old N+1 reaches the server before the replacements and gets `SequenceGap`. When that reply
  arrives, `Hear` erases both entries for N+1 and rewinds again. The replacement can already be
  queued on the server. If the connection drops, the frontend has lost the request it promised to
  keep under D-125 and D-126. The model also matches the old refusal to the replacement by sequence.
- **Better:** Track admission separately from completion. When a refusal opens a gap, hold fresh
  requests locally until the later sends in that batch have admission answers, then resume numbering.
  Keep admitted requests under their original sequences through completion and redial. Give the
  frontend a stable local identifier for a request held before sequence assignment. Test delayed
  admission replies with a new send between them and a disconnect before its completion.
- **Checked:** Traced the ordered sends, `SequenceGap` before a ledger increment, and the erase by
  sequence. `source/game/remote/tests/RemoteTests.cpp:1024` tests one refusal with no later send in
  flight. The interleaving was checked in source and still needs a loopback regression.
- **Effort:** medium, in the outbox, graphical client and console tracking, and reconnect tests.
**Fixed 2026-12-12** (`Outbox::Hear` matches an admission answer to the oldest request sent and unanswered under its sequence, and a refusal marks those sent after it as refused gaps whose refusals give back no sequence; the client model skips a reply whose sequence a newer request holds. Test: "an outbox refused with a later request in flight keeps the new ones that take its sequences" in `remote`.)

### 2. [bug] [high] A watching frontend acts as if it owns the helm

- **Where:** `source/game/remote/src/Server.cpp:368` (`Admit`) and `:418` (`Publish`),
  `source/game/remote/include/manifest/remote/Protocol.h:176` (`Flight`),
  `source/apps/client/src/ClientModel.cpp:646` (`Follow`) and `:918` (`AtHelm`), and
  `source/apps/client/ClientGame.cpp:531` (`UpdateHelm`) and `:543` (`PollInput`).
- **Now:** The server streams the same `Flight` to the pilot and the actor's watchers. The graphical
  client treats a fresh `Flight` as proof that it holds the helm. A second graphical frontend
  therefore shows the pilot HUD and predicts its own inputs for the same ship while the server
  refuses those inputs under D-082. After a handoff the former pilot keeps doing this for as long
  as the new pilot flies.
- **Better:** Carry steering authority per recipient alongside the flight state, so watchers still
  see the ship and only the pilot enables controls and local input prediction. Test a handoff with
  two graphical client models that keep receiving the stream, checking that the former pilot
  leaves input mode once the handoff reaches it.
- **Checked:** Traced HUD and input activation to `Flight` arrival.
  `source/game/remote/tests/RemoteTests.cpp:1068` checks server refusals and a successful retake.
  The graphical behaviour was checked in source and still needs a two-model regression.
- **Effort:** medium, in the server, wire state, graphical client and two-session tests.
**Fixed 2026-12-12** (each `Flight` carries `steers`, set per recipient from the server's steering record (the session steers, or may, no other steering), and the client model leaves the helm at a Flight that says another session steers. Tests: the `remote` helm case checks the watcher's and the former pilot's Flights; "Of two client models of one player, only the one that steers is at the helm, and it hands over" in `client_model`.)

### 3. [bug] [medium] A helm handoff can hide the outcome of a command that already ran

- **Where:** `source/game/remote/src/Server.cpp:368` (`Admit`),
  `source/game/command/src/Requests.cpp:127` (`Requests::Admit`), and
  `source/game/remote/src/Client.cpp:208` (`Outbox::Hear`) and `:218` (`Welcome`).
- **Now:** A pilot can send `Undock`, lose the connection before receiving its completion, then
  return after another session takes the helm. The retry is checked against today's steering
  owner before the request ledger sees it. The server replies `NotAuthorised` even though the ship
  already undocked and paid its arrears. The outbox drops the request on that refusal, contrary
  to D-125 and D-126's promise to recover the original result.
- **Better:** Let the ledger resolve already admitted sequences before applying the live steering
  check to new work. Keep the command and payload match for retries, and never transfer steering
  on a replay of a queued receipt. Test an `Undock` retried after a handoff and verify that the
  same client still cannot issue a new steering command.
- **Checked:** Traced the transport check ahead of the ledger's completed and pending lookups.
  `source/game/remote/tests/RemoteTests.cpp:784` checks reconnect without a handoff, and `:1068`
  checks handoff without a reconnect. The combined path was checked in source.
- **Effort:** medium, in the admission boundary and a two-session regression.
**Fixed 2026-12-12** (`Server::Admit` skips the steering check and the steering transfer for a sequence below the actor's next, so the ledger answers a retry as the request it named. Test: "a steering request retried after another session took the helm is answered as it ran" in `remote`, which also checks that a retried queued Fly takes no steering.)

### 4. [resilience] [medium] A full request queue can strand deleted players' companies

- **Where:** `source/game/remote/src/Server.cpp:244` (constructor), `:477` (`ReloadTokens`) and
  `:573` (`RetireDeleted`), `source/game/command/src/Requests.cpp:160` (`Admit`), and
  `source/game/command/include/manifest/command/Request.h:166` (`kPendingPerActor`).
- **Now:** Each deletion leaves a retirement record on disk, but the server tries to act on it only
  at startup or when the file changes. All retirements share the `Server` actor's 32 pending places.
  If an operator deletes more than 32 provisioned accounts while the host is offline, the rest are
  refused at startup. The queue drains and the refusal stays unresolved until another file edit or
  restart. The affected companies and regions remain player-run after the accounts are gone,
  contrary to D-148. The only log says the handover was refused without naming the result.
- **Better:** Keep unfinished retirements pending locally, submit as command slots free up and finish
  each one when the world shows the principal is an NPC. Keep the file's retirement records for
  recovery. Log distinct terminal admission failures with the result. Test that a batch larger than
  the actor's queue finishes without a second file edit.
- **Checked:** Traced the 32-place cap and both call sites. The retirement case at
  `source/game/remote/tests/RemoteTests.cpp:515` covers one deletion with space available.
  A batch recovery case would confirm the queue boundary through the server.
- **Effort:** medium, in retirement scheduling, completion checks and recovery coverage.
**Fixed 2026-12-12** (`Server::RetireDeleted` runs at each `Poll` while a retired player is still one in the world, remembers the sequences it queued so it never queues one twice, and sends a retirement refused for a full queue again once it drains. The only refusal the server's registered administrator command can meet is `QueueFull`, so no other is logged; an assertion holds that. Test: "a deletion refused for the server's full queue is retired once it drains, with no edit" in `remote`.)

### 5. [bug] [medium] The account tools can issue a token for a retired principal

- **Where:** `source/game/remote/src/Tokens.cpp:149` (`Issue`) and `:201` (`Delete`),
  `source/game/remote/src/Server.cpp:265` (`Verify`) and `:518` (`Account`), and
  `source/apps/discord/src/Interactions.cpp:214` (`Join`).
- **Now:** Deleting without a ban removes the account and records its principal in `retired`.
  The token CLI, the console and the remote admin panel can then issue a fresh token for that same
  ID. If the world already handed the company to the AI, `Verify` refuses the token as
  `BadCredential`. Discord already checks the same retirement list before creating an account.
- **Better:** Put the retired-ID check in `Issue` so every account creator applies the same rule.
  Keep Discord's user-facing explanation for a reserved name. Test deletion without a ban and
  reissue through the shared command, as well as renewal for an account that was merely revoked.
- **Checked:** `manifest-token` successfully ran `issue`, `delete` without a ban, then `issue`
  again. `list` showed Ada as a player while the file still held `retired: [Ada]`. The server's
  NPC refusal was checked in source. The Discord copy of the retired-ID check is at
  `source/apps/discord/src/Interactions.cpp:241`.
- **Effort:** small, in shared issuance, Discord's refusal text, account tests and the operator guide.
**Fixed 2026-12-12** (`Remote::Issue` refuses a new account for a player ID in `retired`, so the CLI, the console, the admin panel and Discord share the rule; Discord keeps its own check for its "name is taken" wording. Test: the account commands case in `remote` refuses reissue after an unbanned delete and renews a revoked account.)

### 6. [resilience] [medium] Waiting for an account edit can pause the whole server

- **Where:** `source/game/remote/src/Server.cpp:289` (`Poll`), `:350` (`Admit`) and `:536`
  (`Account`), `source/game/remote/src/Tokens.cpp:103` (`EditTokens`), and
  `source/apps/manifest/main.cpp:365` (the serving loop).
- **Now:** An admin panel edit runs under `Poll` on the thread that advances the world. A concurrent
  CLI edit or Discord `/join` can hold the accounts lock while it writes durably. The server then
  sleeps and retries for up to two seconds before it can poll again or advance any player. At the
  default speed the loop can catch up only one second of steps per turn, so a full wait drops time.
- **Better:** Use an immediate try-lock for edits issued from the server loop and return a clear
  busy reply. The CLI and Discord can retain their wait. If durable writes themselves cause stalls
  in the L01 profile, send edits to one worker and let the server apply results between polls.
  Hold the lock in a loopback test while an admin edits and check that another player still progresses.
- **Checked:** `source/game/remote/tests/RemoteTests.cpp:235` holds the lock until the shared helper
  times out. The server uses that helper synchronously, and `main.cpp:373` accounts for the elapsed
  time only after it returns. No two-client timing test was run.
- **Effort:** small for a busy reply and a contention test. Moving durable writes needs a larger change.
**Fixed 2026-12-12** (`EditTokens` takes how long to wait for the lock, `kTokenLockWait` by default for the CLI, console and Discord; the server's admin edits wait for none and answer "being changed" at once. Moving durable writes off the loop is left until the L01 profile shows a stall. Test: the admin account case in `remote` holds the lock and checks the refusal comes in under half the tools' wait.)

## Looked at and sound

- The locked `clang-debug` build and `remote` CTest suite passed, with 25 cases and 404 assertions
  in 18.53 s.
- The suite checks key pinning, world-content refusal, per-actor session limits and per-session
  watched tenders. The recovery case compares each client's snapshot with the authoritative query
  and checks that a flushed request recovers its original order, result and step.
- Orderly shutdown delivers its last completion before closing. The large-view test passes the SDK's
  default size while retaining the order rows, and the sixty-client test covers simultaneous admission.
