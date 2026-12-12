# Review: command

Reviewed at `6b08c8d`, 2026-12-12, by Sol at high effort.

Admission, retries and replay agree in the command suite, including across a save. The most valuable
change is to let the engine queue own the pending requests and keep progress and completed results
in the ledger. This removes the two lists that admission, execution and loading keep in step.

## Findings

### 1. [structure] [medium] The queue and the ledger both own every pending request

- **Where:** `source/game/command/include/manifest/command/Request.h:135` (`ActorLedger`),
  `source/game/command/src/Requests.cpp:164` (`Admit`), `:240` (`Execute`) and `:328` (`Prepare`),
  and Jettison's `source/engine/sim/src/SimWorld.cpp:312` (`Save`).
- **Now:** Admission copies the command name, actor and payload into the engine queue and keeps
  the same request in the actor's pending vector. `Execute` compares the copies and erases the
  ledger's front. A save writes each pending request twice, and `Prepare` checks their equality
  before it can load either list. Queue insertion and the ledger update are separate mutations.
- **Better:** Keep the request and its bytes in `SimWorld::Commands()`. Use the actor's `next`
  and completed range to track the sequences still pending, and consult the bounded queue to
  compare an incoming retry with a pending request. On load, check that the queue covers each
  actor's pending range in sequence and global order and that supported commands decode. During
  execution, check the next completion against the actor's range and keep journal replay's path
  for requests first seen after a snapshot. Exercise a multi-actor queue at the global limit
  through admission, a save, a retry and a step.
- **Checked:** Read the SDK's drain and save paths in `SimWorld.cpp:240` and `:312` at the pin and
  journal recovery in `source/game/host/src/Journal.cpp:427`. The command suite tests the pending
  save and replay separately. `source/game/command/tests/CommandTests.cpp:316` exercises the
  per-actor limit.
- **Effort:** medium, in admission, ledger persistence and command tests, with a journal check.
**Fixed 2026-12-12** in `edf7dbc` (an `ActorLedger` holds no pending requests: those from its last completed sequence to `next` are the world's queue's alone. A pending retry is answered from the queue, `Execute` checks a request is its actor's next pending sequence in admission's order, and `Prepare` checks the queue holds exactly each actor's pending sequences, in sequence and admission's order, each within the payload limit and readable. Tests: `command` checks a retry before and after a save answered once, a replay from a save with requests pending running each once, a 1,024-request queue across 32 actors through a save, a retry and a step, and the broken saves refused; every suite passes, with five state-hash pins moved by the save's bytes alone.)

### 2. [simplify] [medium] Native policies serialise a typed command and decode it twice to run it

- **Where:** `source/game/command/include/manifest/command/Requests.h:84` (`Register`) and `:131`
  (typed `Act`), `source/game/command/src/Requests.cpp:176` (byte `Act`), and
  `source/game/policy/src/Policy.cpp:651` (`Context::Act`) and `:2104` (`ProvisionTraders`).
- **Now:** The policy already has a typed payload. `Act` writes an archive, reads it to check
  that it decodes, then reads it again inside the handler adapter. Both reads build a typed
  value, and the first discards it. The separate byte overload has one direct caller outside
  the forwarding template, the truncated-archive test at `CommandTests.cpp:574`.
- **Better:** Store the registered payload type with one handler that accepts an EnTT meta value.
  Check the command, version, actor and type for a native `Act`, then pass the existing payload
  by const reference to that handler. The queued path can use the same handler after reading
  its archived bytes. Drop the byte `Act` overload and test the native call with the wrong payload
  type. Admission already tests archive refusal. D-097's policy and player commands would still
  share the handler.
- **Checked:** Searched `\.Act\(|->Act\(` in both source trees and read the policy calls. The SDK
  already supports the required type-erased archive read in
  `source/engine/serialise/include/jettison/serialise/Archive.h:216`.
- **Effort:** medium, in registration, dispatch and command tests, with policy fixtures to rerun.
**Fixed 2026-12-12** (a handler is a reader of its bytes and one apply on an EnTT meta value; `Act<T>` hands the payload by `entt::forward_as_meta`, the handler refusing a value not of its type as `MalformedPayload`; the byte `Act` overload is gone. Test: the `command` Act case now checks a wrong payload type; `policy`, `procurement`, `host` and every `fixture` suite pass with no pin moved.)

### 3. [speed] [medium] Every completed request shifts a full ledger once retention fills

- **Where:** `source/game/command/src/Requests.cpp:52` (`FindCompleted`), `:230` (`Outcome`) and
  `:283` (`Execute`), plus `source/game/remote/src/Server.cpp:395` (`Publish`).
- **Now:** Each completion at capacity moves 256 retained entries to evict the oldest. Result
  lookups scan those same entries by sequence, and `Outcome` copies the command and its payload
  for the server to read the order, result and step. Ordinary steering can send up to 20 requests
  per simulated second as controls change (`source/apps/client/include/manifest/client/ClientModel.h:244`
  and `source/apps/client/src/ClientModel.cpp:903`).
- **Better:** Store completed requests in a `std::deque`, evict with `pop_front` and index by
  `sequence - floor` after checking the range. The SDK archive already supports a deque as a
  sequence. Return just the completion metadata to frontends, including the command name for
  the console (`source/tools/console/ManifestConsole.cpp:1628`). Keep the payload inside the
  ledger for exact retry comparison.
- **Checked:** Counted the moves from `kRetainedResults` and the front erase. Read the server and
  console result consumers and the SDK's sequence contract at `Archive.h:89`. The prune and
  save round-trip case at `CommandTests.cpp:328` checks the retention boundary. Wall time unmeasured.
- **Effort:** small, in the ledger and completion readers, with the existing retention and replay tests.
**Fixed 2026-12-12** (an actor's completed requests are a `std::deque`, pruned with `pop_front` and found by `sequence - floor`; `Requests::Outcome` returns a pointer to the completed request rather than a copy with its payload, the server, console and tests reading it in place. The archive writes a deque as it wrote the vector, so saves and pins are unchanged. Tests: `command`'s retention and save cases and every suite linking it pass, no pin moved.)

### 4. [docs] [medium] The command inventory omits steering and other live commands

- **Where:** `docs/world.md:411` (the registered commands), `source/game/host/src/Start.cpp:123`
  (`RegisterWorld`) and `source/game/host/src/Journal.cpp:312` (`RunningIdentity`).
- **Now:** The guide says there are 27 commands. The host registers 36, including `Buy`, `Helm`,
  `Fly`, `Undock` and the administrative `Retire`, all absent from the table. The version-1 helm
  commands also have a different version from the four travel commands the guide lists.
- **Better:** Point to the feature registrations for authorisation and command rules, and to
  `Requests::Commands()` and the world's `identity` file for the build's actual names and versions.
  Remove the hand-maintained count and table.
- **Checked:** Counted the registrations in `source/game/company/src/Company.cpp:1600`,
  `source/game/trade/src/Trade.cpp:2434`, `source/game/travel/src/Travel.cpp:1720`,
  `source/game/policy/src/Policy.cpp:2192` and `source/game/procurement/src/Procurement.cpp:1262`.
  `source/game/travel/include/manifest/travel/Travel.h:192` sets the helm version to 1.
- **Effort:** small, in `docs/world.md`.
**Fixed 2026-12-12** (the count of 27 and the table, which lacked `Buy`, `Helm`, `Fly`, `Undock` and `Retire` among the 36 registered, are gone from `docs/world.md`; it points to the features' registrations and to `Requests::Commands()` and the world's `identity` file.)

## Looked at and sound

- The `clang-debug` build and `ctest --test-dir build/clang-debug -j 24 -R '^command$'` passed
  through `../jettison/scripts/heavy.sh`. CTest ran one suite in 0.03 seconds.
- The suite checks that requests run once even when retried before and after completion, that
  conflicting requests run in admission order, that failed loads preserve the live world and that
  replay rebuilds the same state hash. Rejections at execution keep their sequence and result.
- The same-build rule in D-111 is enforced by the journal. The bare `SimWorld` version-change
  test covers the lower-level ledger's retained receipts, and D-113 defines the crash loss window.
