# Review: command

Reviewed at `40a81d22`, 2026-12-20, by Sol 6.2 at high effort.

Admission, retained replies and replay agree across saves, and all four earlier fixes are present.
The priority is to make a new command result fail at registration if its saved name is missing.

## Findings

### 5. [dry] [medium] The result count and its test can both miss a new result

**Fixed 2026-12-20.**

- **Where:** `source/game/command/include/manifest/command/Request.h:94` and `:99` (`Result`,
  `kResultCount`), `source/game/command/src/Request.cpp:17` (`RegisterTypes`) and
  `source/game/command/tests/CommandTests.cpp:658` (result round trip).
- **Now:** Adding a result after `InService` can leave the literal count, the registration and
  the test's upper bound as they were. Registration and the test then pass, and the new result
  first fails when a normal play outcome is written to a save or sent in a remote reply. This
  happened with `NotForSale` before its registration was added.
- **Better:** End the contiguous enum with a count marker and use it for `ExpectCount` and the
  round trip. Check that every value below the marker has a reflected name. Keep the existing
  names. Use the same convention for `ActorKind` and `Receipt::Status`, whose counts also live
  separately at `Request.h:109` and `Requests.h:41`.
- **Checked:** Read the pinned SDK's `Reflect.cpp:207` and `BinaryArchive.cpp:233`, and confirmed
  the historical `NotForSale` omission in Jettison's `docs/reviews/dry-yagni.md:20`. The current
  round trip passes for all 47 results.
- **Effort:** small, in the enums, their registrations and the command suite.

### 6. [speed] [medium] Every accepted request builds two unused ledgers for a returning actor

**Fixed 2026-12-20.**

- **Where:** `source/game/command/src/Requests.cpp:37`, `:147` and `:264` (`Fresh`, `Admit`,
  `Execute`), and `source/game/command/include/manifest/command/Request.h:153` (`completed`).
- **Now:** Admission constructs a fresh actor ledger even when the lookup finds one. Execution
  does the same because `try_emplace` evaluates the `Fresh` argument before looking up the actor.
  Each temporary deque allocates a map and a block in the configured libstdc++. This puts four
  avoidable allocations on the path of each accepted steering update from a returning pilot.
- **Better:** For an actor with no ledger, use the initial sequence and zero pending for the
  admission checks. Construct the deque in place only when the first request is accepted or
  first seen in replay. Reuse the admission lookup and update the counters after queue insertion.
  Keep the existing retry, retention and replay cases and count allocations on repeat commands.
- **Checked:** Read the configured libstdc++ `bits/stl_deque.h:461` and `:641`, and traced
  the pilot path at `source/apps/client/src/ClientModel.cpp:1726` and `:1759`. It can submit
  20 control changes per simulated second. Allocation count is from source. Wall time unmeasured.
- **Effort:** small, in the actor lookup and first insertion paths.

### 7. [structure] [medium] Receipt consumers pull in the hosted-world service

**Fixed 2026-12-20.**

- **Where:** `source/game/command/include/manifest/command/Requests.h:23` and `:30`
  (`Identities.h`, `Receipt`), `source/game/remote/include/manifest/remote/Protocol.h:19` and
  `:94` (`Reply`), and `source/game/remote/src/Protocol.cpp:25` (receipt registration).
- **Now:** The remote protocol includes the full command service to embed one value in a reply.
  Through `Identities.h:19` and `State.h:12`, that pulls in the hosted state and content definitions.
  The bot and the helm readout inherit the dependency. The wire layer also owns the registered
  names of a command type, while command owns the names of its result.
- **Better:** Put the receipt with the other command values and register it alongside `Result`
  with its existing type and field names. Forward-declare `Identities` in the service header.
  Keep the ledger records in an internal header shared with the save tests. Include the service
  explicitly in callers that actually admit or dispatch requests.
- **Checked:** Followed the includes in `source/apps/manifest/bot.cpp:18` and
  `source/apps/client/include/manifest/client/HelmReadout.h:14`. Searched both source trees for
  `ActorLedger|RequestLedger`. Their callers are the command implementation and its tests.
  Confirm the include boundary with the remote and client builds after the change.
- **Effort:** small, in the command headers, reflection and direct includes.

## Looked at and sound

- The locked `clang-debug` build and the locked `command` suite passed with CTest at `-j 24`.
  All 18 cases and 1,568 assertions passed.
- The queue owns pending requests. The suite covers retries at the global limit, a save with
  requests still pending and replay over a snapshot with requests already in its queue.
- Native acts pass the typed value straight to the handler. Completed receipts use indexed
  deque access. The world guide now points to the feature registrations and build identity.
- D-111's same-build rule is enforced by the journal. The command suite covers retained receipts
  after a command version changes in a bare `SimWorld`. D-113 defines which receipts a crash can lose.
