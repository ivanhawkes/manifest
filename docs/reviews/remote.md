# Review: remote

Reviewed at `40a81d22`, 2026-12-21, by Astra 6.3 at medium effort.

The loopback suite covers recovery, isolation and handoff well. Fix the outbox first. When two
sessions trade together, a conflict can make the second order look successful without placing it.

## Findings

### 7. [bug] [high] A sequence clash can make two orders share one successful receipt

**Fixed 2026-12-20.**

- **Where:** `source/game/remote/src/Client.cpp:197-231` (`Outbox::Send`, `Hear`) and
  `source/game/command/src/Requests.cpp:152-163` (`Requests::Admit`).
- **Now:** Session A uses sequence 1. B sends a different request at 1 and a buy at 2 before
  hearing back. B gets `RequestConflict` with next 2, then `Queued` for 2. The outbox assumes
  everything after a refusal is a gap, rewinds to 2 and leaves it there even after the buy
  completes. Repeat the same buy and the ledger returns the first buy's success. Only one order
  exists. D-082 permits both sessions to trade. The gap assumption in `docs/server.md:278-281`
  fails when another session has already consumed the disputed number.
- **Better:** Keep later sends reserved until their admission answers arrive. On a conflict,
  honour the server's next number and advance past any later admissions. Only reuse a number
  once the earlier send under it is resolved. Apply the same rule to `Client::Submit` at
  `Client.cpp:110-127`, which also resets its counter on refusal alone.
- **Checked:** Traced both replies through `source/game/remote/src/Server.cpp:392-403`.
  `source/game/remote/tests/RemoteTests.cpp:804` waits for the conflict before sending again.
  Line 1154 covers a genuine gap. Combine the cases and check for orders at 2 and 3 with
  distinct global orders. This interleaving was checked in source.
- **Effort:** Medium, across client sequencing, reconnect tests and the retry guide.

### 8. [bug] [medium] A console watching a pilot retains every flight until disconnect

**Fixed 2026-12-20.**

- **Where:** `source/game/remote/src/Server.cpp:432-439` (`Publish`),
  `source/game/remote/src/Client.cpp:105-106` (`Poll`),
  `source/game/remote/include/manifest/remote/Client.h:85-88` (`TakeFlights`) and
  `source/tools/console/ManifestConsole.cpp:2565` (`Poll`).
- **Now:** A TUI connected alongside the graphical pilot receives the same stream, up to 72,000
  flights an hour. Each appends ship, berth and nearby traffic data to a vector. The console
  never drains it, even after the pilot leaves the helm. Memory grows with total flying time.
- **Better:** Return flights with the poll that received them so an uninterested caller drops
  the batch automatically. Preserve arrival order for prediction. A smaller fix is to drain
  the batch in the console on every poll.
- **Checked:** Searched both trees for `TakeFlights`. The only production drain is
  `source/apps/client/src/ClientModel.cpp:1458` (`Follow`). The watcher test at
  `source/game/remote/tests/RemoteTests.cpp:1333` drains as it polls. Add a watcher that
  ignores several batches and check that old flights no longer accumulate. No soak run.
- **Effort:** Small for the console drain, medium to change the poll result and its callers.

### 9. [bug] [medium] A failed helm request can displace the pilot

**Fixed 2026-12-20.**

- **Where:** `source/game/remote/src/Server.cpp:380-403,414-437` (`Admit`, `Publish`) and
  `source/game/travel/src/Travel.cpp:1764-1787` (`Helmed`).
- **Now:** A watcher asking to take a helm gets steering as soon as the command queues. If the
  ship name is wrong, the step returns `UnknownTarget` and leaves the original helm intact.
  The server keeps the transfer. The pilot's next flight says another session steers and the
  pilot's controls are refused. D-082 gives steering to the session that took the helm.
- **Better:** Keep a pending claim for admission within the step. Settle claims in command order
  from successful outcomes before publishing flights. A failed take must leave the previous
  successful owner in place. Keep retries out of the transfer path.
- **Checked:** Traced the failure to `source/apps/client/src/ClientModel.cpp:1461-1465` (`Follow`).
  Extend `source/game/remote/tests/RemoteTests.cpp:1216` with a failed take before the successful
  handoff. Check both steering flags and a fresh input from the original pilot. Source trace only.
- **Effort:** Medium, in session state, completion handling and the two-session test.

### 10. [bug] [medium] Deleting an account during founding can leave its company without a player

**Fixed 2026-12-20.**

- **Where:** `source/game/remote/src/Server.cpp:298-303,526-527,587-621` (`Poll`, `ReloadTokens`,
  `RetireDeleted`) and `source/game/company/src/Company.cpp:388-414` (`Provisioned`).
- **Now:** A player queues founding. Before the step runs, the next poll sees their deletion,
  closes the session and skips the absent principal. With no other retirement due it stops
  checking. The queued command still creates a player company. Its owner cannot return and
  D-148's AI handover waits for an unrelated account edit or a restart.
- **Better:** Recheck retired IDs after provisioning runs, including administrator provisioning.
  A change in the world's principal count could trigger the check without scanning every deleted
  account at every poll. Keep the existing retry for a full queue.
- **Checked:** `source/apps/manifest/main.cpp:378-390` can poll again without advancing. The cases
  at `source/game/remote/tests/RemoteTests.cpp:591,625` cover an existing principal and a deletion
  without a company. Queue provision, delete, poll, step and verify retirement without an edit.
  This ordering was checked in source.
- **Effort:** Small, in retirement scheduling and the loopback fixture.

### 11. [bug] [medium] A refresh can discard a newly issued token before the admin sees it

**Fixed 2026-12-20.**

- **Where:** `source/game/remote/src/Client.cpp:107-108` (`Poll`),
  `source/apps/client/src/ClientModel.cpp:732-743,2005-2014` (`Refresh`, `Accounts`) and
  `source/apps/client/ClientGame.cpp:399-412` (account actions).
- **Now:** Issue an account and refresh the list before the next replies arrive. If both arrive
  in one poll, the list replaces the issue reply before the model can read it. The file holds
  only the digest, so the admin must issue another token. A second reply can hide a refusal too.
- **Better:** Allow one outstanding panel action at a time, matching its returned ID before
  enabling another. Handle a failed send immediately. Keep an issued token visible until the
  admin dismisses it, independently of list updates.
- **Checked:** `mods/manifest/ui/manifest/admin.rml:21` offers refresh. The helper at
  `source/game/remote/tests/RemoteTests.cpp:635-645` waits for each ID separately. Test issue
  followed by refresh before polling the client. No graphical run.
- **Effort:** Small, in the client model, panel and account tests.

### 12. [resilience] [medium] The server discards completed replies even when sending fails

**Fixed 2026-12-20.**

- **Where:** `source/game/remote/src/Server.cpp:235-249,414-428,583` (`Send`, `Publish`, `Account`)
  and Jettison's `source/engine/net/src/Server.cpp:419-429` (`Server::Send`).
- **Now:** The helper discards the queue result for every message. A failed completion send
  still removes the pending sequence. On a live connection the frontend can wait indefinitely,
  since it retries only on reconnect. An account edit can likewise commit without an answer.
  The comment justifies losing a flight only. This breaks the coding standards' error rule.
- **Better:** Check reliable sends and log the session and message kind on failure. Close a
  connection that cannot queue a reliable reply so the outbox can recover through the ledger.
  Report an uncertain account outcome separately, since account edits have no replay ledger.
- **Checked:** Read the pinned SDK's packet creation and queue result. Reliable delivery starts
  only once queued. The clean-stop test exercises successful delivery. Inject a failed queue
  on completion and check reconnect returns the original result. No failure was injected.
- **Effort:** Medium, in server send handling, session closure and failure tests.

## Looked at and sound

The wrapped Clang Debug build passed. CTest ran only `remote` with `-j 24` and passed in 9.58 seconds.
All 28 cases and 541 assertions passed.

All six previous fixes are present. The suite distinguishes late gap refusals from replacement
requests, checks steering per recipient and recovers a prior result after handoff. It also covers
retirement after queue pressure, retired names and immediate refusal of a busy account edit.
