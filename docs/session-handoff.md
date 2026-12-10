# Session handoff

Where Manifest stands and what comes next. How each task went is in [history](history.md); the
open work, in order, is the [task queue](kanban/README.md).

## Where things stand — 2026-12-09

- L03 is done (2026-12-09): a company buys an AI-run region's rights ([buying a region](governance.md#buying-a-region),
  D-147). Accounts with roles followed the same day ([accounts and roles](server.md#accounts-and-roles), D-148),
  then the bundle's systemd service, its log kept 14 days and a daily copy of its backups kept 30
  ([host it as a service](server.md#host-it-as-a-service), D-149), and the NixOS module
  ([host it on NixOS](server.md#host-it-on-nixos), D-150), and Discord's `/join`
  ([join from Discord](server.md#join-from-discord), D-151), fuzzed 30 minutes a target with nothing found
  ([fuzzing](build-and-gates.md#fuzzing)). All of it is pushed (`6377c5e`). Next is the rest of L01's plan, the capacity
  profile and the first soak; start it only at the user's word.
- **Open from L01's work, 2026-12-09:**
  - No full gate has run on the Discord commits (`febf94d`, `6377c5e`); it is due when L01 ends.
  - The endpoint has not met the real Discord, Caddy or the user's OPNsense: the user makes the application, registers
    `/join` and sets the proxy up from [join from Discord](server.md#join-from-discord).
  - The token file moved to `accounts/tokens`; an install made before must move its file before the server restarts.
- **Waiting on the user's word:**
  - Jettison's first module-review pass is complete (`docs/reviews`, to `09e287c9`): the findings not yet fixed, the
    16 of ui, app and script among them, and sim's finding 1 (the service preparation API, which changes Manifest too).
  - Whether the 35% that the worst health takes of production caps health and happiness together, and whether player
    governors set fines.
- L58 is done and pushed: the client draws Manifest's own cooked model, `hauler-a`, by meshlets.
  The next major piece of work is [L81](kanban/01-to-do/graphical-client/p0-ft-l81-piloting-a-ship-by-hand.md), a player
  piloting their ship by hand, placed ahead of the queue (the user's, 2026-12-10); its open questions are settled with the
  user before its plan. The queue then starts at [L01](kanban/01-to-do/hosting-and-recovery/p1-ft-l01-hardening-capacity-and-a-soak.md).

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
[L05](kanban/01-to-do/corporate-power/p1-ft-l05-corporate-port-construction.md); the regions' tax rates it edits are in (L29, 2026-11-28). The pin is Jettison's `170638b1`, the engine half of the DRY and YAGNI audit (Moddable, ScaledDelta, JETTISON_PROFILE_ZONE and the UI's EventArgument gone, Order.h's entity order and StepsFor in their place); `121a0671` before it bounds an address's connections and failed attempts (J112); `8f4b41d4` before it has the module review's fixes to animation, spatial, physics and sim; `9cdcf511` before it has its first six, the simulation's clock exact among them; `01d9034d` before it has physics pass over a platform at rest, and `423199d0` before it brought J107's traffic counts in the server's status line, and
J108's and J109's views packed and sent as deltas, only the server packing
([L01](kanban/01-to-do/hosting-and-recovery/p1-ft-l01-hardening-capacity-and-a-soak.md)); before it `d9e70d9`
([L73](kanban/03-done/process/p1-ft-l73-kanban-checks-in-the-gate.md)), with the kanban's tools and nothing else
changed for Manifest since `57d2359` ([L58](kanban/03-done/graphical-client/p2-ft-l58-manifests-model-drawn-by-meshlets.md)): meshlets drawn by mesh shaders and streamed, which the client's scene shows on Manifest's first cooked model, `hauler-a`, from the art source tree in `art/source/`. The pin before it ([L57](kanban/03-done/graphical-client/p2-ft-l57-the-pin-past-j64-to-j70.md)) brought texture coordinate and colour sets by role, the character controller, the deform pass, the material library and the art standards' names, and saves that hold no Jolt state, so a loaded world keeps close to the unsaved run rather than to the bit: a lone body within a tenth of a millimetre, crates pressed into a block millimetres off. The drives past the torch
are done ([W22b](kanban/03-done/ships-and-drives/p2-ft-w22b-drives-past-the-torch-the-rest.md), 2026-11-27): the pulse carrier, its dry docks, licence and
override, and the freighter granted. Saves still
run on the step's thread ([L40](kanban/01-to-do/hosting-and-recovery/p7-ft-l40-saves-off-the-steps-thread.md), [D-115](decision-ledger.md#d-115)).
