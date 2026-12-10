# Session handoff

Where Manifest stands and what comes next. How each task went is in [history](history.md); the
open work, in order, is the [task queue](kanban/README.md).

## Where things stand — 2026-12-10

The day went to a review-driven clean-up of both repositories; L81 waits behind it. Both repositories'
`feature-base` are pushed, and Manifest is pinned at Jettison `47ad4ee0`.

- **Done and merged (both repositories):**
  - The [DRY and YAGNI audit](../../jettison/docs/reviews/dry-yagni.md) of both repositories, taken up whole (the user's):
    every finding fixed, kept with a recorded reason, or kept as planned work. Shared helpers in Jettison's core, math,
    time, sim, reflect and `Jettison::TestSupport`, and Manifest's copies moved onto them; `market`, `EntityStore`
    and the unused effect engines deleted (D-152); Manifest's scripts are Jettison's, found through
    `scripts/lib/jettison.sh` from the build's own Jettison.
  - Jettison's first-round module-review fixes for audio, scene, transit, host, dock, ai (but 2), ui, app and script
    (but 1); Jettison's second Codex pass stopped after nine modules, at the user's word.
  - Rules the user set: a dependency is used through its own interface, never wrapped without a compelling reason
    (Jettison's coding standards, "Dependencies"); cross-reviews and module reviews check for DRY, YAGNI and wrappers,
    and leave alone what an open card plans (Jettison's `scripts/cross-review-prompt.md`, `module-review-prompt.md`).
  - [L81](kanban/01-to-do/graphical-client/p0-ft-l81-piloting-a-ship-by-hand.md) is placed first, with the user's
    answers on latency (320 ms), rubber-banding and docking recorded on its card.
- **Paused at the usage limit (later on 2026-12-10), at the user's word to start nothing new:** every agent was stopped;
  each lane's `build/lane.md` says what it holds. Pushed: Jettison `8cbfe4f8`, Manifest `f8c6a00`. Manifest lane D holds
  the host follow-ups and a pin to Jettison `8cbfe4f`, rebased but not merged: its company and fixture suites failed
  after the rebase (likely the steering hash ai 1 moved); check and re-pin before merging. The worktree agent (ai 2,
  dock 4, script 1) is under `jettison/.claude/worktrees/`, unmerged.
- **Was running before that:** (each lane's `build/lane.md` says what it holds):** Jettison lanes B and C, render
  findings 12–22 and 1–11 (B also re-runs the steering benchmark for `docs/ai.md`'s costs); lane D, input, jobs,
  profile, ecs and devtools; an agent worktree under `jettison/.claude/worktrees/`, ai 2, dock 4 and script 1 as the
  user settled them (iterated projection, least-bad course; a departure stalled 30 s handed back with an event; old
  script modules load with a warning); Manifest lane D, host findings 1 and 3 in Manifest's code. A lane whose agent
  ended without merging is rebased onto `feature-base`, rebuilt, tested and fast-forwarded.
- **Still to do, in order:**
  1. Jettison's remaining first-round review findings: resource, vfs, core, platform, reflect, time, geometry,
     serialise, net, sim, animation, physics, spatial, math 2 (`Random::FromKeys`, with Manifest's two `Policy`
     sites), audio 4's rest (a playlist piece prepared off the frame thread); sim 1 changes Manifest's services too.
  2. Manifest: pin past it all (ai 1 moved the steering replay hash; expect Manifest's hashes that ride on steering
     to move, each shown to be that), dock 4's `Departing` step handing a stalled ship to its standing policy, and
     `ci.sh` configuring before it reads Jettison's `gate.sh` (it reads it first, so the run after a pin change uses the
     old copy).
  3. Tidy and the full gate in both repositories (Jettison `--werror --asan`), then push Jettison, then Manifest.
     Time the cook: it moved to the worker pool and may use fewer threads.
  4. The cross-review of the day's work, when Codex's budget allows.
- **Lane builds run in parallel** while the local AI is down: `JETTISON_HEAVY_HELD=1` in front of `heavy.sh`; the gate
  keeps the lock.
- **Codex:** Manifest's first module reviews start after the weekly reset (about 18:15), run from `manifest.lane-c`
  with `build/reviews/modules/codex/run.sh` (leaves first, `python3 ../jettison/scripts/module-review.py --repo .`
  for the queue); records go to a new `docs/reviews/`. Pause early rather than leave a module locked halfway.
- **Open from L01's work, 2026-12-09:** no full gate on the Discord commits (`febf94d`, `6377c5e`); the endpoint has not met
  the real Discord, Caddy or OPNsense; an install made before must move its token file to `accounts/tokens`.
- Health and happiness multiply (D-153), and player governors set their regions' fines (D-154, [L83](kanban/01-to-do/economy/p3-ft-l83-fines-set-by-a-regions-governor.md)).
- The queue: [L81](kanban/01-to-do/graphical-client/p0-ft-l81-piloting-a-ship-by-hand.md) first, then
  [L01](kanban/01-to-do/hosting-and-recovery/p1-ft-l01-hardening-capacity-and-a-soak.md)'s capacity profile and first soak.

- All five [stages](glossary.md#stage) are closed. The last, persistence, recovery and the
  distribution, closed on 2026-11-25, and its cross-review ended after round 6
  ([history](kanban/00-epics/foundation/p2-ep-s5-stage-5-recovery-and-distribution.md)).
- The first loop runs: a [dedicated server](server.md) over a journalled world, the TUI as its
  client, and the bundle staged and tested on Ubuntu 24.04 and Debian 13 ([host](host.md)).
- CI stages and smoke-tests the bundle; it is not the gate ([D-116](decision-ledger.md#d-116)).
  The gate runs locally when a large section of work is finished ([build and gates](build-and-gates.md#the-gate)).
- The documents were restructured on the `docs-review` branch: one document per feature, a
  glossary, and history as a folder.

## Next

The first loop plays in the graphical client, `manifest_client` (L15a, done 2026-11-27,
[the graphical client](client.md)), on a local world or, since L52 (2026-11-28), on a dedicated
server. What it still lacks is in the [kanban](kanban/README.md#the-graphical-client): the galaxy panel, the shipyard and fleet
screens, names, and the looks. The
owners' screens are [L15b](kanban/01-to-do/graphical-client/p3-ft-l15b-the-owners-screens.md), which waits on [L04](kanban/01-to-do/corporate-power/p1-ft-l04-private-port-bookings.md) and
[L05](kanban/01-to-do/corporate-power/p1-ft-l05-corporate-port-construction.md); the regions' tax rates it edits are in (L29, 2026-11-28). The pin is Jettison's `3ddbb4c2`, with a `--run` line's seconds counted by the run rather than the shown world's clock; `47ad4ee0` before it has `Shell::Show` showing a world the game steps at its own pace and through its own step (`App::ShownSteps`), which the client's flight on a server is; `d2bb815d` before it has the docks no longer landing a ship hard when another lands near it, `Dock::FlyApproach` (a vehicle's approach handed from the docks to its pilot and back, its berth kept), the clamp's limits public in `jettison/dock/Docks.h` (`Dock::kClampAcross` and the rest), and a cook that cooks again when its own code changes; `d3545360` before it has `Ai::Helm::Attach`, the helm taken and left without behaviour trees, and the day's engine fixes; `f6049101` before it has dock 4's `Dock::LetGo` left on a ship whose stalled departure the docks let go (and cleared by its next request for a berth or by parking it), and `e1785739` before it has the module review's sim 1 (a world service prepares its state const and commits it without throwing), the console as a CPU module of its own, net 3's refusals with their reasons, ai 2's braking for every obstacle at once, dock 4's stalled departures, math 2's `Random::FromKeys` and script 1's layouts in a module; `8cbfe4f8` before it has the host describing a package from its open mount and one set of package rules for the shell and a session, with the dock, AI, UI, app and script work beside it; `170638b1` before it is the engine half of the DRY and YAGNI audit (Moddable, ScaledDelta, JETTISON_PROFILE_ZONE and the UI's EventArgument gone, Order.h's entity order and StepsFor in their place); `121a0671` before it bounds an address's connections and failed attempts (J112); `8f4b41d4` before it has the module review's fixes to animation, spatial, physics and sim; `9cdcf511` before it has its first six, the simulation's clock exact among them; `01d9034d` before it has physics pass over a platform at rest, and `423199d0` before it brought J107's traffic counts in the server's status line, and
J108's and J109's views packed and sent as deltas, only the server packing
([L01](kanban/01-to-do/hosting-and-recovery/p1-ft-l01-hardening-capacity-and-a-soak.md)); before it `d9e70d9`
([L73](kanban/03-done/process/p1-ft-l73-kanban-checks-in-the-gate.md)), with the kanban's tools and nothing else
changed for Manifest since `57d2359` ([L58](kanban/03-done/graphical-client/p2-ft-l58-manifests-model-drawn-by-meshlets.md)): meshlets drawn by mesh shaders and streamed, which the client's scene shows on Manifest's first cooked model, `hauler-a`, from the art source tree in `art/source/`. The pin before it ([L57](kanban/03-done/graphical-client/p2-ft-l57-the-pin-past-j64-to-j70.md)) brought texture coordinate and colour sets by role, the character controller, the deform pass, the material library and the art standards' names, and saves that hold no Jolt state, so a loaded world keeps close to the unsaved run rather than to the bit: a lone body within a tenth of a millimetre, crates pressed into a block millimetres off. The drives past the torch
are done ([W22b](kanban/03-done/ships-and-drives/p2-ft-w22b-drives-past-the-torch-the-rest.md), 2026-11-27): the pulse carrier, its dry docks, licence and
override, and the freighter granted. Saves still
run on the step's thread ([L40](kanban/01-to-do/hosting-and-recovery/p7-ft-l40-saves-off-the-steps-thread.md), [D-115](decision-ledger.md#d-115)).
