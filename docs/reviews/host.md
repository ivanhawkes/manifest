# Review: host

Reviewed at `40a81d22`, 2026-12-21, by Astra 6.3 at medium effort.

The journal tests cover interrupted writes and replay well. The first change should protect complete
backups when an operator restores an earlier world and resumes play in the same service.

## Findings

### 2. [bug] [high] Resuming an older backup can delete a complete backup before its replacement exists

**Fixed 2026-12-20.**

- **Where:** `source/game/host/src/Journal.cpp:589-602,613-637` (`Journal::Backup`) and
  `source/game/host/src/Journal.cpp:654-681` (`Restore`).
- **Now:** Restore keeps the world ID and batch number. The drill in `docs/server.md:513-523` also
  keeps the backups directory. Restore batch 8 with batch 12 still there and take the next snapshot
  at 12. The writer assumes the existing 12 was interrupted and deletes it before writing even the
  identity. A failed write loses the old recovery point too. Higher numbers from the abandoned run
  also outrank more recent backups of the resumed game when pruning.
- **Better:** Give each restored history its own backup namespace, preserved across ordinary restarts.
  Keep the world ID for replay. Publish a complete backup before retiring any complete predecessor,
  and order retention across histories by publication. Test a rollback with a failing first backup.
- **Checked:** Traced the drill through `source/apps/manifest/main.cpp:307,331-346,451-459`.
  The daily copy already selects by catalogue time (`source/apps/manifest/service/manifest-backup-copy:15`).
  The restore test resumes with backups disabled. No live rollback run.
- **Effort:** Medium, across restore, backup naming, retention and the service drill.

### 3. [resilience] [medium] The first snapshot after fallback can prune the only working fallback

**Fixed 2026-12-20.**

- **Where:** `source/game/host/src/Journal.cpp:378-408,539-546,574-581` (`Recover`, `Snapshot`, `Prune`).
- **Now:** If snapshot 12 fails and 8 loads, the catalogue still counts 12 as good. At 16 the journal
  drops 8 and removes batches through 12. It now has only one usable snapshot. A failure reading 16
  stops recovery even though the server already knew which older snapshot worked.
- **Better:** Remember which snapshot loaded. When publishing 16, pair it with 8 and prune from 8.
  If recovery replayed from the start, keep the full chain until two usable snapshots exist.
- **Checked:** Followed `source/game/host/tests/JournalTests.cpp:461-488`. Extend the case past the
  successful fallback, write 16, make 16 unavailable and check the recovered hash and ledger.
- **Effort:** Medium, confined to journal recovery, catalogue publication and tests.

### 4. [bug] [medium] A full request queue can leave running time out of a flush or clean stop

**Fixed 2026-12-20.**

- **Where:** `source/game/host/src/RunningTime.cpp:13-23` (`Observe`),
  `source/game/host/src/Journal.cpp:475-491,552-558` and `source/apps/manifest/main.cpp:390,414-415`.
- **Now:** The clock competes for the same 1,024 slots as players. With all slots taken, submission
  fails and both callers discard the result. The flush commits the requests without their elapsed
  time. A crash before the next observation loses more than D-160 allows. At shutdown there is no
  next observation, so concessions and expeditions keep time they have already spent.
- **Better:** Reserve one admission slot for the host clock within the existing bound. Distinguish
  a refusal from a sub-millisecond interval and report any remaining refusal before committing.
- **Checked:** Read `source/game/command/src/Requests.cpp:178-180` and
  `source/game/remote/src/Server.cpp:332-348,392-394`. Thirty-two actors with 32 pending each
  suffice (`source/game/command/include/manifest/command/Request.h:177-178`). The clock test uses
  an empty queue. Repeat with full player admission and recover after both flush and stop.
- **Effort:** Medium, in admission, the server loop and journal tests.

### 5. [bug] [medium] A snapshot saves script keys before scripts see the events it covers

**Fixed 2026-12-20.**

- **Where:** `source/game/host/src/Journal.cpp:486-491,528-533,552-558` (`Advance`, `Snapshot`, `Stop`)
  and `source/apps/manifest/main.cpp:390-405,414-420` (`RunServer`).
- **Now:** A landing on the snapshot step is saved before a mod can count it. Recovery loads the
  landed ship and the previous count, and never dispatches the landing again. The final step on
  shutdown sends no events to scripts at all. This also affects a clean stop, beyond the accepted
  loss of changes since a snapshot on a crash.
- **Better:** Deliver each completed run's events before taking its snapshot, including the last
  run on stop. Keep activity lines buffered until their steps are durable. Test a handler that
  increments a stored count at the boundary and check it after reopening.
- **Checked:** Traced dispatch and `Journal::Recover` at `source/game/host/src/Journal.cpp:434-447`.
  The keeper test calls `remember` before advancing (`source/game/host/tests/JournalTests.cpp:999-1001`).
- **Effort:** Medium, across the journal, server loop and keeper fixture.

### 6. [resilience] [medium] Backup pruning treats a failed catalogue lookup as proof of an incomplete copy

**Fixed 2026-12-20.**

- **Where:** `source/game/host/src/Journal.cpp:617-637` (`Journal::Backup`).
- **Now:** A transient I/O error checking a catalogue returns false with an error code. The writer
  immediately attempts to remove the whole backup. A failed directory scan also leaves a partial
  list, and removal failures go unreported. This breaks the coding standards' error rule.
- **Better:** Delete an incomplete copy only on confirmed absence. On a lookup or scan error, log
  the path and error and skip pruning this round. Report failed removals without stopping play.
- **Checked:** Traced the error-code overload and both deletion paths. The disk double in
  `source/game/host/tests/JournalTests.cpp:117-150` injects write failures only.
- **Effort:** Small, in retention and its filesystem tests.

### 7. [tests] [medium] The restore rollback test never reaches the first write

**Fixed 2026-12-20.**

- **Where:** `source/game/host/tests/JournalTests.cpp:859-872` and
  `source/game/host/src/Journal.cpp:672-691` (`Restore`).
- **Now:** Flipping a snapshot byte fails the checksum pass before copying. Both damage checks
  exercise that pass. Removing the entire rollback block would still leave the target empty.
- **Better:** Keep the preflight case. For rollback, substitute a different intact snapshot under
  the expected name in a single-snapshot backup with a non-zero head. Its own checksum passes,
  the catalogue comparison fails, and replay lacks batch 1. Assert the recovery error and that
  only the lock remains, then restore the original successfully into the same directory.
- **Checked:** Read `ReadFile` at `source/game/host/src/Journal.cpp:149-169` and the catalogue
  comparison at lines 383-386. The existing case passed in the host suite.
- **Effort:** Small, test only.

## Looked at and sound

The wrapped clang-debug build succeeded and the host suite passed with 24 workers in 23.43 seconds.
The pack and directory agree on content identity. The earlier initial-state omission is fixed in
`Start.h` and `docs/host.md`. The suite also confirms exclusive world locking, replay of retained
receipts, and identical state after one long advance and many short ones.
