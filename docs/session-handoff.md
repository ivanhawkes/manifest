# Session handoff

Where Manifest stands and what comes next. How each task went is in [history](history.md); the
open work, in order, is the [task queue](kanban/README.md).

## Where things stand — 2026-12-25

Manifest is pinned at Jettison `471d6a0f`
(`source/external/CMakeLists.txt`), which was not yet on GitHub when the pin moved (2026-12-26). The entries below are not every card closed since
2026-12-13: `03-done` in the [kanban](kanban/README.md) is.

- **Done 2026-12-26 (lane B, `jettison-pin-temporal`):** the pin moved to `471d6a0f`. Temporal anti-aliasing is the only
  one, so the video screen's choice of it is gone, and it offers soft shadows, off in every preset. To do before a push:
  `scripts/check-env-parity.sh`, which fetches the pin from GitHub.
- **Done 2026-12-25 (lane C, `l130-landing-gear`):** [L130](kanban/03-done/space/p1-ft-l130-landing-gear-on-our-ships.md), landing
  gear on the starter, the trader and the freighter ([D-221](decision-ledger.md#d-221)), worked by the pilot or the docks.
  Five pins moved: a save holds the gear, and ships touch down on feet.
- **To be tried by hand, L130:** the gear on a real gamepad, whose PS button it took from the lamps; its sound, by ear; how
  long it takes (2.5, 4 and 6 s, best guesses); and the trader and the freighter in the game, seen so far only in Blender.
- **Done 2026-12-26 (lane B, `l131-traders-pace`):** [L131](kanban/03-done/economy/p7-is-l131-the-traders-tool-slows-past-day-19.md),
  the bots' run no longer slows past day 19.
- **Done 2026-12-26 (lane B, `l132-ships-out-of-pellets`):**
  [L132](kanban/03-done/economy/p2-is-l132-ships-out-of-pellets.md), ships out of pellets: refineries sell again, every station
  keeps a reserve, a stuck ship has fuel brought, and players are warned and told who is short
  ([D-224](decision-ledger.md#d-224)). Hosted worlds made before it do not open under it, as for any change of content.

- **Done (2026-12-10 and 11):**
  - [L81](kanban/03-done/graphical-client/p0-ft-l81-piloting-a-ship-by-hand.md), piloting a ship by hand,
    locally and on a server, closed in eight stages across both repositories; its card holds the record. Then
    [L84](kanban/03-done/graphical-client/p2-ft-l84-the-berth-in-a-flights-prediction.md): the docks' lift
    and clamp predicted on the client. Not checked by anyone yet: real joysticks and a HOTAS, and the helm's
    view on screen (lighting, camera framing, the streamed ships drawn).
  - The review-driven clean-up of both repositories: every first-round Jettison module-review finding and every
    [DRY and YAGNI](../../jettison/docs/reviews/dry-yagni.md) finding fixed or kept with a reason; the first
    round of the day's Codex cross-review (Jettison's build and scripts scope) fixed; the rest of that
    cross-review skipped at the user's word.
  - Fixes found on the way: Manifest's gate dropped every flag at the lock (its "full" gates ran without
    `--werror`, ASan or tidy until 7167f90); the cook did not re-cook when its own code changed (now keyed on
    the cook's build ID, and a changed or missing output is cooked again); the docks' autopilot was pushed
    into a deck by another ship's separation; a player-owned gate's owner was not saved.
  - Both gates run only what a change reaches (Jettison's `scripts/affected.py`, from CMake's target graph);
    `--full` runs everything. Rules from the user: run only the suites a change touches, and a pin proof
    re-runs only the suites whose pins moved.
- **Done after L81 (2026-12-11):** the content's validators moved beside their validator
  (`source/apps/manifest`), so a suite reading the content depends on the pack alone; a travel change now
  reaches 64 suites rather than 66 (content and world drop out; the rest link travel, and the travel suite,
  about 245 s under ASan, bounds the wall time). ASan left the routine gate in both repositories: a routine
  gate is `--werror` (`--werror --tidy` in Manifest), and `--werror --full --asan` (`--tidy` too in
  Manifest) runs at the end of a card or a stage.
- **J113** (GPU objects owned by RAII types, [card](../../jettison/docs/kanban/03-done/rendering/p1-is-j113-gpu-objects-owned-by-raii-types.md)) merged into Jettison's `feature-base` at
  `026f5d6a`; its closing gate is `--werror --full --asan` from the primary checkout.
- **Done 2026-12-12 (no gate run; the user's call, merged with the suites each change reaches):**
  - Module reviews of Manifest, all fixed: Codex's travel, trade, world, remote, command and query (command 1,
    one owner for pending requests, left open: it changes the save layout), then the local model's (pi) company,
    procurement, policy, host, client_model and discord, records in `docs/reviews/`. The trade fix makes an employer
    buy a recipe's inputs only as the live bids would take the output, which roughly halved `stargates`' batches
    under way; the L79 trials read what follows.
  - [L02](kanban/03-done/corporate-power/p1-ft-l02-corruption-and-bribery.md) (D-157; players see a region's corruption as a band, the user's),
    [L04](kanban/03-done/corporate-power/p1-ft-l04-private-port-bookings.md) (D-158), [L05](kanban/03-done/corporate-power/p1-ft-l05-corporate-port-construction.md) (D-159),
    [L06](kanban/03-done/corporate-power/p1-ft-l06-resource-concessions-and-colonies.md)'s first slice (D-160; the colony moved to
    [L87](kanban/03-done/corporate-power/p2-ft-l87-company-colonies-and-puppet-governments.md)),
    [L76](kanban/03-done/players-tools/p1-ft-l76-auto-trading-worse-than-a-player.md) and
    [L86](kanban/03-done/corporate-power/p2-ft-l86-port-sites-in-the-hosted-world.md); their open questions settled by the lead, each in its
    decision. Jettison: `Docks::FreeBerth` (`90a1a966`, pinned), pi on the new local model.
- **Done 2026-12-12 (lane C, `l35-moongates`, not yet merged):** [L35](kanban/03-done/space/p3-ft-l35-moongates.md), a moongate pair
  hauled out to a planet with none (`Manifest.Company.HaulMoongate`, D-169), a ship's kit and its company's services
  its cost, priced and entered as a galaxy's moongates are; a player directing a gate sets its fare from 0.1 to 10
  (both proved in the `travel` and `company` suites). No pin moved.
- **Done 2026-12-13 (lane B, `l104-ship-models`):** [L104](kanban/03-done/graphical-client/p0-ft-l104-ship-models.md), a model for
  each of the four hulls in play, made by `scripts/make-ship-models.py`, each filling its collision box. No simulation code changed.
- **Done 2026-12-13 (lane D, `l103-thrusters-seen`):** [L103](kanban/03-done/graphical-client/p0-ft-l103-thrusters-seen.md), plumes,
  jets and nozzles that warm, from what the thrusters fire; a server's ships are drawn on their station, and no longer
  hundreds of metres off it. L69 and L71 closed with it. No pinned hash moved.
- **Done 2026-12-13 (lane C, `l105-flight-hud`):** [L102](kanban/03-done/graphical-client/p0-ft-l102-hull-damage-shown-to-the-pilot.md),
  a hard landing warned of, told and priced at the helm, and what a docked ship owes shown before it leaves. No saved state
  changed.
- **Done 2026-12-13 (lane C, `l105-flight-hud`):** [L105](kanban/03-done/graphical-client/p0-ft-l105-a-flight-hud.md),
  a HUD over the helm's view, with the height over what is below the ship and the engines' heat. No
  simulation code changed.
- **Done 2026-12-13 (lane C, `l101-text-names-the-bound-key`):** [L101](kanban/03-done/graphical-client/p0-ft-l101-the-texts-name-the-bound-keys.md),
  the client's texts name the input a control is on now, and the server suites read nothing of the user's
  (Jettison's J121). No simulation code changed.
- **Done 2026-12-13 (lane C, `l100-remap-the-engines-keys`):** [L100](kanban/03-done/graphical-client/p0-ft-l100-the-engines-keys-remapped.md),
  the controls screen lists and remaps the engine's keys too, and only the helm and the free camera may share an input
  (Jettison's J120). No simulation code changed.
- **Done 2026-12-13 (lane C, `l99-remap-controls`):** [L99](kanban/03-done/graphical-client/p0-ft-l99-remap-controls.md),
  the controls screen lists each control's key, gamepad and joystick input and remaps it by pressing the new one
  (Jettison's J119). The user tested it with a PS5 controller. No simulation code changed.
- **Done 2026-12-13 (lane B, `l98-one-settings-file`):** [L98](kanban/03-done/graphical-client/p0-ft-l98-one-settings-file.md),
  the client's rebound controls, settings, saves and log under `manifest`, not `jettison` (Jettison's J118). No pinned hash moved.
- **Done 2026-12-13 (lane C, `l20-price-reports`):** [L20](kanban/03-done/economy/p4-ft-l20-paid-price-reports.md),
  a company buys a venue's market report (D-182), read in place of an older published one.
- **Done 2026-12-13 (lane B, `l97-consignment-played`):** [L97](kanban/03-done/economy/p3-ft-l97-consignment-played.md),
  goods consigned from the console (`trade consign`) and the client's market screen. No pin moved.
- **Done 2026-12-23 (lane B, `l23-raids-and-insurance`):** [L23](kanban/03-done/economy/p4-ft-l23-cargo-insurance.md), raiders and cargo
  insurance ([D-195](decision-ledger.md#d-195), its numbers best guesses for the user's review); and before it
  [L111](kanban/03-done/graphical-client/p3-ft-l111-market-tabs-and-routes.md), the market's tabs and the travel screen's routes.
- **Done 2026-12-24 (lane D, `l30-regional-debt`):** [L30](kanban/03-done/economy/p5-ft-l30-regional-debt-and-banking.md), regions
  fed on companies' credit ([D-204](decision-ledger.md#d-204), its rules the user's and its numbers best guesses for their
  review), repaid from the wage tax or in default. Five pins moved, bytes alone.
- **Done 2026-12-23 (lane D, `l22-loans`):** [L22](kanban/03-done/economy/p4-ft-l22-loans-against-stored-goods.md), loans against
  warehouse receipts ([D-194](decision-ledger.md#d-194), best guesses for the user's review): asked for at up to the usury
  limit, lent by any company, repaid or the receipt the lender's.
- **Done 2026-12-23 (lane B, `l24-auctions`):** [L24](kanban/03-done/economy/p4-ft-l24-auctions-of-seized-goods.md), auctions of seized
  goods ([D-193](decision-ledger.md#d-193), best guesses for the user's review): unpaid storage and the seized cargo no
  live bid takes, sold to the best open bid in three days, the debt paid first. Five pins moved, bytes alone.
- **Done 2026-12-23 (lane B, `l21-forward-contracts`):** [L21](kanban/03-done/economy/p4-ft-l21-forward-contracts.md), forward contracts
  ([D-192](decision-ledger.md#d-192), best guesses for the user's review): offered to sell or buy, a fifth of the price
  as margin on each side, delivered by a warehouse receipt or settled by the margins. Five pins moved, bytes alone.
- **Done 2026-12-22 (lane B, `l19-warehouse-receipts`, merged):** [L19](kanban/03-done/economy/p4-ft-l19-warehouse-receipts.md),
  warehouse receipts ([D-191](decision-ledger.md#d-191), best guesses for the user's review): issued from goods held,
  sold whole at the holder's price, stored at the consignment's fee and collected. Five pins moved, bytes alone.
- **Done 2026-12-21 (lane B, `l90-colony-market`, not yet merged):** [L90](kanban/03-done/corporate-power/p3-ft-l90-terraforming-and-a-colonys-market.md)
  closed: a colony's built port opens its market, its region then in the economy, its people buying their needs with
  their own money and its concession extracted and sold there ([D-188](decision-ledger.md#d-188), best guesses for the
  user's review; the broker's capital 600,000). No pin moved.
- **Done 2026-12-13 (lane B, `l90-terraforming`):** [L90](kanban/03-done/corporate-power/p3-ft-l90-terraforming-and-a-colonys-market.md)'s
  second part, a colony's world terraformed (D-183); its market is what is left.
- **Done 2026-12-13 (lane B, `l96-governors-wage`):** [L96](kanban/03-done/economy/p0-ft-l96-governors-minimum-wage-strikes-logged.md),
  AI and NPC governors steer their minimum wages (D-181), and the activity log has each strike's start and end.
- **Done 2026-12-13 (lane B, `l93-strikes`):** [L93](kanban/03-done/economy/p2-ft-l93-strikes-and-a-minimum-wage.md),
  wages forced up (D-178): an unhappy region's workers strike against an employer gaining far more than it pays, and a
  governor sets a minimum wage. Best guesses, for the user's review. Five pinned hashes moved by the saved bytes alone.
- **Done 2026-12-13 (lane D, `small-followups`):** [L95](kanban/03-done/graphical-client/p0-ft-l95-helm-views-and-typed-settings.md),
  the ship drawn and seen from outside at the helm, fixed views its camera file authors (D-180), and the controls
  screen stepping by a hundredth or typed into. No pin moved.
- **Done 2026-12-13 (lane B, `helm-gamepad`):** [L94](kanban/03-done/graphical-client/p0-ft-l94-helm-controls-for-a-gamepad-and-throttle.md),
  the helm made flyable with a PS5 controller at the user's request (D-176): a held throttle on R2/L2, invert pitch, rotation
  and thrust scales, dead zone and curve on a new controls screen, kept in `$XDG_CONFIG_HOME/manifest/settings.yaml`, and
  auto-dock (Square) over the existing commands. The user flew it with a PS5 controller. No pin moved.
- **Done 2026-12-13 (lane C, `l14-influence`, not yet merged):** [L14](kanban/03-done/corporate-power/p3-ft-l14-government-and-media-influence.md),
  a company lobbies a government the AI runs, paying its treasury, to drive its people at a quota for three days
  (`Manifest.Company.Lobby`, `manifest.lobbies`; [D-173](decision-ledger.md#d-173), best guesses for the user's
  review), ended early by its people's resistance or a player's government. Six pins moved by the new component's
  empty storage alone (proved: unregistered, every old pin held). Left: NPCs lobbying, a client screen, other channels.
- **Done 2026-12-12 (lane C, `l13-settlement`):** [L13](kanban/03-done/corporate-power/p3-ft-l13-settlement-and-terraforming.md),
  a generated world settled from its settlers, carried as passengers, and its goods, its people then living and
  growing on the provisions their company delivers ([D-170](decision-ledger.md#d-170), best guesses for the user's
  review). Terraforming, a colony's market there and settlers on sale moved to
  [L90](kanban/03-done/corporate-power/p3-ft-l90-terraforming-and-a-colonys-market.md). No pin moved.
- **Done 2026-12-12 (lane B, `l16-consignment`):** [L16](kanban/03-done/economy/p3-ft-l16-consignment-storage.md),
- **Done 2026-12-12 (lane B, `l16-consignment`):** [L16](kanban/03-done/economy/p3-ft-l16-consignment-storage.md),
  consignment storage (`Manifest.Trade.Consign`, D-171): a no-expiry sell of goods in a warehouse, 20 credits a tote a day,
  2,000 totes a market and 200 a company, an unpaid listing withdrawn. Its numbers and rules are best guesses, for the
  user's review. Four fixture pins moved by the order's one new saved byte (proved: unsaved, every old pin held). Left: a
  console verb, a client screen and the warehouse owner's own fee (D-098).
- **Done 2026-12-13 (lane B, `l18-freight`):** [L18](kanban/03-done/economy/p3-ft-l18-freight-contracts.md), freight
  contracts (`Manifest.Freight.*`, D-174): a company's goods posted from one venue to another, the lowest fee wins on a
  tender's lifecycle, carried in the winner's ship and paid as delivered, a late or abandoned one forfeiting the bond's
  share to the shipper. Its rules are best guesses, for the user's review. The new component moved five pinned hashes
  (`fixture`, `fixture_alone`, `fixture_governance`, `fixture_development`, `company`), proved to be its registration
  alone (unregistered, every old pin held). Left: NPC carriers.
- **Done 2026-12-13 (lane C, `l92-freight`):** [L92](kanban/03-done/economy/p4-ft-l92-freight-in-the-console-and-screens.md),
  freight seen and played (D-179): the snapshot's open and own contracts, the console's `freight` verbs and the client's
  freight screen. No world state or pin changed.
- **Done 2026-12-13 (lane D, `tests-sharded`, not yet merged):** the slow suites run their cases side by side:
  `company` (12 shards), `company_expeditions` (34) and `company_stargates_ports` (3) are CTest tests `<suite>/<i>`
  ([sharded suites](build-and-gates.md#sharded-suites)). A whole Debug `ctest -j 24` 956 s to 224 to 267 s (the same
  assertions run); the gate's four passes drop from ~830 s to ~250 s each. Where an expedition case's time goes (case 14,
  75 s alone in Debug): 99% in the test's `PassTo` stepping the stargates world day by day (`Scheduler::Run` 87%,
  of it the trade step 32%, `Requote` 43% and `Households` 16%, string comparisons in the id lookups a fifth); the
  world's start is 0.2 s and a save-and-replay case (3, 8) is 32 to 38 s, two stretches of the same stepping. So the
  cost is the simulated days, not the start or the save. A cheaper step (Requote's and Households' id lookups) or a
  smaller test world would cut it; no test was changed.
- **Done 2026-12-13 (lane D, `step-cost`, not yet merged):** a cheaper step, serial, every pin and save byte as
  before (the whole Debug `ctest -j 24`, 112 tests, passed with none moved). `Identities`' lookup is hashed and
  copies no ID ([world](world.md#kinds-and-their-ids)), the Books' markets are hashed, the sweep and its next step read an
  index of the book by expiry ([trading](trading.md#cancelling-and-expiry)), `Trade::Cost` keeps the decimals it reads, each made row's
  planned batch is worked out with the rules, `Produce` adds a quiet step's work in place, the projects' next step
  skips finished projects, and issued IDs' prefixes are read from the reflection once. Release, base and new run in
  turn beside the other lanes: the expedition cases "A government funds an expedition..." 35.3 to 28.1 s, "An
  outage refuses..." 49.4 to 40.3 s and "A ship crosses an open pair..." 38.8 to 32.7 s; a 2-hour `stargates` trial
  (15 ships, `--established 10000`) 51.3 to 45.2 s, its output the same. Not done, and why: entity handles cached
  by the rules (a load replaces the registry while the systems keep their rules, so a held handle could name another
  entity), `EconomyNext` cached per region (its inputs are written through plain references in several systems, so
  nothing could invalidate it exactly) and a star system's bodies hashed by name (tried: slower than the scan of its
  few bodies). What is left is the orders' churn in `Requote` (about 38% of the expedition case: each reposted order
  is an entity made, named and destroyed, which its policy decides) and physics' own lookups by name (Jettison).
- **Done 2026-12-13 (lane D, `parallel-step`, not yet merged):** the step shared over threads where it pays, every
  pin as before. The pin moved to Jettison `e98c4648` (`SimWorld::ComputeThenApply`, the world's own pool, physics',
  spatial's and the docks' cheaper bookkeeping). The brokers' requotes are worked out venue by venue beside each other
  and applied in the venues' order ([trading](trading.md#brokers)); production and payroll are split per region the
  same way but run on the stepping thread, and the households, sales, buying and policies stay serial: why, and the
  numbers, are in [threads](architecture.md#threads). A star system's frame places only the bodies physics asks for,
  each once a time ([space](space.md)). Release, before and after in turn: "A government funds an expedition..."
  27.4 to 23.3 s, "An outage refuses..." 35.6 to 29.0 s, "A ship crosses an open pair..." 31.3 to 23.4 s, the
  2-hour `stargates` trial 32.3 to 26.9 s with the same output. Every pin held with the shared work on the stepping
  thread alone and on the default threads (the whole Debug `ctest -j 24` both ways), a fixture case compares a day
  of the traders at 0 and 3 workers, and the `clang-tsan` preset ([presets](build-and-gates.md#presets)) ran trade,
  procurement, the company shards and the fixtures clean. Not done: reusing a reposted order's entity (its new ID,
  sequence and the entity's version are saved, so no pin could be shown to move by bytes alone), and travel and
  cruise per ship (a few ships' microseconds a step, as production's, cost more to share than they take).
- **Done 2026-12-13 (lane B, `l90-settlers-on-sale`, not yet merged):** the settlers part of
  [L90](kanban/03-done/corporate-power/p3-ft-l90-terraforming-and-a-colonys-market.md) (D-177, best guesses for the user's
  review): the stargates world's populous highports (eight regions of 25 thousand people written or more) sell settlers
  and habitat modules and stock the rest of a colony's goods, so a player founds a colony from one market, bought and
  loaded, none by hand; the region that makes settlers loses them, never below `colony.emigrationFloor` (50,000, the
  user's emigration from the core worlds). One household rule (`Trade::Eaten`) for the economy and a supplied colony.
  Terraforming and a colony's own market stay in L90 (to-do).
- **Codex is on hold** until the user lifts it (Astra 6.3 at medium is set but this account cannot use it yet).
  Company (its session kept), procurement, policy, host, client_model and discord wait in
  `manifest.lane-c/build/reviews/modules/codex/queue.held`; pi has reviewed those six meanwhile. pi reviews Manifest
  from its own worktree, `manifest.pi` (`PI_REPO`; refresh it to `feature-base` before a review).
- **Done 2026-12-12, lane D:** [L79](kanban/03-done/economy/p1-ft-l79-development-by-ranks.md) closed. The climb's
  pace is its queue's, one project at a time, some three months from rank 1 to 5, and is kept; `fixture_climb`
  (labelled `balance`) shows a region climbing all six developments with no player in 85 days, on a test world.
- **Done 2026-12-12, lane D (`l89-climb-paid`, not yet merged):**
  [L89](kanban/03-done/economy/p1-ft-l89-a-climb-paid-for-and-kept-going.md), D-172, best guesses for the user's
  review: a region the world's own trader buys keeps the AI's development policy; the AI's basic income rises only
  while its people cannot afford the goods they want (raised for what money cannot buy, it had emptied the climb
  world's treasury); and `stargates` grants each region 750,000 for each rank it starts below the fifth, so an
  undeveloped one climbs with its wage tax at 15% at most (`fixture_climb`, its region made like Briseis Shoals).
  `fixture_governance`'s and `fixture_development`'s pins moved with the basic income. What such a region lives
  on after its climb is [L91](kanban/03-done/economy/p1-ft-l91-a-poor-regions-income.md).
- **L91 closed (2026-12-13) on the user's rulings:** wages stay fixed as prices rise (strikes and a minimum wage are
  [L93](kanban/03-done/economy/p2-ft-l93-strikes-and-a-minimum-wage.md)), and a region nobody buys from stagnating is
  gameplay. Built in lane D, `l91-poor-income`:
  [D-175](decision-ledger.md#d-175), best guesses for the user's review: an AI governor's basic income is paid only
  from what its treasury holds over its reserve, so it no longer spends the reserve and drives the wage tax to half
  (`fixture_climb`, now run to day 150, keeps 0.94 million of its million), and it rises too while its people hold
  less than a day of their essentials. No pin moved. The climb world's region still cannot live on its wages,
  since no one else buys its goods; a 60-hour `stargates` trial of the three undeveloped regions at their fifth
  ranks kept their treasuries over their reserves at 10%, too short to close the card. Its record says what remains.
- **L01 and L74, hardening and the soaks, are p4** since 2026-12-13 (the user's): no longer next. Waiting on the user: L87 (where a colony's people come
  from; today a region's population never changes). L07, oxygen banks and tank exchange, is built in lane C.
- **Lane builds run in parallel:** `JETTISON_HEAVY_HELD=1`; the gate keeps the lock. Since 2026-12-12 the local AI (Qwen 4 35B-A3B on llama.cpp) needs little RAM, so nothing waits on it; it fills both GPUs' VRAM (1-2 GB left on each), so runs of the code outside the gate go to lavapipe while it is up; the gate picks its GPUs as before.
- **Open from L01's work, 2026-12-09:** the Discord endpoint has not met the real Discord, Caddy or OPNsense; an
  install made before must move its token file to `accounts/tokens`.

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
server. What it still lacks is in the [kanban](kanban/README.md#the-graphical-client): the shipyard and fleet
screens, names, and the looks. The
owners' screens are done ([L15b](kanban/03-done/graphical-client/p3-ft-l15b-the-owners-screens.md), 2026-12-12): a venue's fees and booking terms, a gate's fare, a
region's wage tax, a company's port and a private station's booking; and the rest
([L15c](kanban/03-done/graphical-client/p3-ft-l15c-the-owners-screens-the-rest.md), 2026-12-12): the frontier's
extraction and colonies, expeditions, a tender's bid with influence, a ship's tank exchange, a public port's operation
bid and a venue's bookings to its owner. What earlier pins brought: Jettison's `f9245978`, a warning for a model drawn with no rig, a mounted camera rig, a world's own pool of workers and `SimWorld::ComputeThenApply` (per-item work over threads, the state the same on any number) and physics', spatial's and the docks' cheaper bookkeeping each step; `6c671743` before it has frames and places added while the world runs (J115); `72e6d748` before it has `Transit::Join` and `FindRoute`, links joined while the world runs (J114); `90a1a966` before it has `Docks::FreeBerth`, the pad an arrival would be given, which provisioning asks before it makes a ship; `cdebd54c` before it has `Core::FindSorted` (jettison/core/Sorted.h) in place of Manifest's own and `DefinitionRegistry::Sources`, the files each definition was read from, which content names a broken record's layers by; `fa86377b` before it has a clock put elsewhere (`SimWorld::StartAt`, a client joining its server again) placing physics' rails and frames at the new time rather than sweeping them there, and J113's GPU objects owned by RAII types (`IRenderer::Destroy` now `Finish`); `3ddbb4c2` before it has a `--run` line's seconds counted by the run rather than the shown world's clock; `47ad4ee0` before it has `Shell::Show` showing a world the game steps at its own pace and through its own step (`App::ShownSteps`), which the client's flight on a server is; `d2bb815d` before it has the docks no longer landing a ship hard when another lands near it, `Dock::FlyApproach` (a vehicle's approach handed from the docks to its pilot and back, its berth kept), the clamp's limits public in `jettison/dock/Docks.h` (`Dock::kClampAcross` and the rest), and a cook that cooks again when its own code changes; `d3545360` before it has `Ai::Helm::Attach`, the helm taken and left without behaviour trees, and the day's engine fixes; `f6049101` before it has dock 4's `Dock::LetGo` left on a ship whose stalled departure the docks let go (and cleared by its next request for a berth or by parking it), and `e1785739` before it has the module review's sim 1 (a world service prepares its state const and commits it without throwing), the console as a CPU module of its own, net 3's refusals with their reasons, ai 2's braking for every obstacle at once, dock 4's stalled departures, math 2's `Random::FromKeys` and script 1's layouts in a module; `8cbfe4f8` before it has the host describing a package from its open mount and one set of package rules for the shell and a session, with the dock, AI, UI, app and script work beside it; `170638b1` before it is the engine half of the DRY and YAGNI audit (Moddable, ScaledDelta, JETTISON_PROFILE_ZONE and the UI's EventArgument gone, Order.h's entity order and StepsFor in their place); `121a0671` before it bounds an address's connections and failed attempts (J112); `8f4b41d4` before it has the module review's fixes to animation, spatial, physics and sim; `9cdcf511` before it has its first six, the simulation's clock exact among them; `01d9034d` before it has physics pass over a platform at rest, and `423199d0` before it brought J107's traffic counts in the server's status line, and
J108's and J109's views packed and sent as deltas, only the server packing
([L01](kanban/01-to-do/hosting-and-recovery/p8-ft-l01-hardening-capacity-and-a-soak.md)); before it `d9e70d9`
([L73](kanban/03-done/process/p1-ft-l73-kanban-checks-in-the-gate.md)), with the kanban's tools and nothing else
changed for Manifest since `57d2359` ([L58](kanban/03-done/graphical-client/p2-ft-l58-manifests-model-drawn-by-meshlets.md)): meshlets drawn by mesh shaders and streamed, which the client's scene shows on Manifest's first cooked model, `hauler-a`, from the art source tree in `art/source/`. The pin before it ([L57](kanban/03-done/graphical-client/p2-ft-l57-the-pin-past-j64-to-j70.md)) brought texture coordinate and colour sets by role, the character controller, the deform pass, the material library and the art standards' names, and saves that hold no Jolt state, so a loaded world keeps close to the unsaved run rather than to the bit: a lone body within a tenth of a millimetre, crates pressed into a block millimetres off. The drives past the torch
are done ([W22b](kanban/03-done/ships-and-drives/p2-ft-w22b-drives-past-the-torch-the-rest.md), 2026-11-27): the pulse carrier, its dry docks, licence and
override, and the freighter granted. Saves are
written off the step's thread ([L40](kanban/03-done/hosting-and-recovery/p7-ft-l40-saves-off-the-steps-thread.md), [D-115](decision-ledger.md#d-115)).
