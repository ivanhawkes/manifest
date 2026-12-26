# Scope

What Manifest is for, and what it builds, plans, defers and leaves out, area by area. Each area
links the [feature document](README.md) that says how the built part works, and the plan and
[task IDs](glossary.md#task-id) of the open part. The engine's own scope is Jettison's
[scope](../../jettison/docs/scope.md).

## Product intent

Manifest is an idle, networked space-trading game on the Jettison engine. Its prime purpose (the
user's, 2026-11-21) is a playfield: a place where people experiment with, and learn, how greed,
fear, monopolies and other modern woes affect everyone's lifestyle, income and happiness.

- **No win condition** ([D-010](decision-ledger.md#d-010)). Players seek ever greater corporate
  wealth, power and control over trade, economies, governments and media. Developing and
  expanding planets serves that open-ended aim. A server's lifespan and pacing over days or months
  are undecided.
- **The world runs without its players** ([D-011](decision-ledger.md#d-011)). One authoritative
  [hosted world](glossary.md#hosted-world) runs on a dedicated server; its economy, NPC traders and
  standing policies advance with no client connected, and a disconnect does not pause it.
- **Balance numbers are starting points.** They are refined stepwise, with an understanding of
  macroeconomics, toward an enjoyable game, not a faithful emulation of today's economy. Markets
  are liquid and volatile, their swings driven by [needs](glossary.md#need) and spending power,
  not by noise.
- **Goods are physical.** Credits move at once, but goods are carried in ships and held in
  [totes](glossary.md#tote); supply is limited by production, and scarcity sets the price.
- **A player starts small** ([D-089](decision-ledger.md#d-089)): a company, its credits and a
  starter ship at a neutral public [station](glossary.md#station), trading at once. A homeworld
  comes later, founded with what trading has earned ([D-110](decision-ledger.md#d-110)).

## The boundary with Jettison

Jettison owns rendering, input, audio, physics, scheduling, the VFS, serialisation, networking and
the script runtime; Manifest owns its rules, prices, content and screens, space included. The
boundary and how a gap in the engine is provisioned are in Jettison's
[game integration](../../jettison/docs/game-integration.md); Manifest's side is in
[architecture](architecture.md).

| Item | Verdict | Why |
| --- | --- | --- |
| Authoritative rules in linked native modules | In | One build of the rules, deterministic and tested ([D-004](decision-ledger.md#d-004)) |
| A second renderer or engine dependency stack | Out | Jettison is the engine; a gap is provisioned there and consumed through the [pin](glossary.md#pin) |
| A native shared-library mod ABI | Out | Mods change data, and later policy through sandboxed scripts ([D-004](decision-ledger.md#d-004)) |

## Verdicts

| Verdict | Meaning |
| --- | --- |
| In | Built and tested. Open work on it is a queue row, linked |
| Planned | Accepted, not built: a card in the [kanban](kanban/README.md), linked |
| Deferred | Possibly wanted; taken up only when a later mechanic needs it |
| Out | Not built in Manifest |

## Content and mods

How: [content, scenarios and validation](content.md).

| Item | Verdict | Why |
| --- | --- | --- |
| Authored YAML content, one validated [content set](glossary.md#content-set) | In | Designers change goods, hulls, venues and tuning without code; `manifest-validate` checks a set before it runs |
| [Scenarios](glossary.md#scenario) and [game modes](glossary.md#game-mode) | In | A world starts from authored data, not code |
| Manifest's content as a Jettison [mod](glossary.md#mod) (`mods/manifest`) | In | Overlays layer through the engine's own mounts ([files and mods](../../jettison/docs/files-and-mods.md)) |
| Policy scripts in Wasm | In, [L39](kanban/03-done/players-tools/p6-ft-l39-policy-scripts-in-wasm.md) | Modders' scripts rank a policy's trades as bounded inputs to native rules, and a ship's owner chooses one ([policies](policies.md#policy-scripts)) |
| Player-facing text in English, French, German and Japanese | In, L43 ([history](history/tasks.md)) | Every string key in all four tables (the user's, 2026-11-22), which a check holds ([languages](client.md#languages)). The tables are for stress-testing the GUI now, German's long words, French's diacritics and Japanese kanji, and for native translators later, who replace the first drafts before release. The engine's mechanism is `Ui::StringTable` ([Jettison's UI](../../jettison/docs/ui.md), open parts [J15](../../jettison/docs/kanban/01-to-do/ui-and-localisation/p3-ft-j15-right-to-left-scripts-steams-language.md)) |

## Host, server and clients

How: [the host](host.md), [the server](server.md), [the console and the terminal UI](console.md),
[saves](persistence.md).

| Item | Verdict | Why |
| --- | --- | --- |
| A standalone bundle for x86-64 Linux | In | One tarball: server, validator, token tool and TUI beside the packed content ([D-114](decision-ledger.md#d-114)) |
| A Nix closure as a supported runtime | Out | The bundle is the product; NixOS runs it through nix-ld ([D-114](decision-ledger.md#d-114)), or the server's module runs it with its loader pointed at Nix's glibc ([D-150](decision-ledger.md#d-150)) |
| A dedicated server with no renderer or terminal | In | `manifest --serve` steps the world with zero clients ([D-011](decision-ledger.md#d-011)) |
| The TUI as a remote client | In | `connect` and `disconnect` play on a server as a token's actor ([D-012](decision-ledger.md#d-012)) |
| Administrators apart from players | In | An administrator's token provisions anyone's company; a player's only its own, once ([D-122](decision-ledger.md#d-122)) |
| Manual trading from the TUI | In | Typed commands (`trade buy`, `cargo load`), locally or on a server; the stretch goal of [D-013](decision-ledger.md#d-013) |
| Saves, the [journal](glossary.md#journal) and backups | In | A restart resumes the world where it stopped |
| The world catching up for time the server was down | Deferred | Downtime pauses the world ([D-011](decision-ledger.md#d-011)) |
| Saves off the step's thread | In, [L40](kanban/03-done/hosting-and-recovery/p7-ft-l40-saves-off-the-steps-thread.md) | A large snapshot should not stall the step ([D-115](decision-ledger.md#d-115)) |
| Stage 5's loose ends (TUI retry, the bundle test, debug files) | In, [L41](kanban/03-done/hosting-and-recovery/p2-ft-l41-the-tuis-resend-bundle-containers.md) | The TUI resends a lost request ([D-125](decision-ledger.md#d-125)); CI runs the bundle in containers |
| Encrypted connections, hosting outside a trusted network | In, Jettison's [J01](../../jettison/docs/kanban/03-done/network-and-scripts/p2-ft-j01-encryption.md) | Every connection sealed to the server's key, which clients pin ([D-081](decision-ledger.md#d-081)) |
| Deployment hardening, capacity profiling, unattended soak | Planned, [L01](kanban/01-to-do/hosting-and-recovery/p8-ft-l01-hardening-capacity-and-a-soak.md) | Before public hosting |
| The graphical client | In for the first loop ([the graphical client](client.md)); the rest planned, [L15](kanban/03-done/graphical-client/p3-ft-l15b-the-owners-screens.md) | Shares the server interface with the TUI ([D-012](decision-ledger.md#d-012)); its screens are listed in the [kanban](kanban/README.md#the-graphical-client) |
| The development [sandbox](glossary.md#sandbox) | In | The older skill-tree and effects model, reached only from the console ([the sandbox](sandbox.md)) |

## The hosted world

How: [state, commands and queries](world.md).

| Item | Verdict | Why |
| --- | --- | --- |
| One authoritative world, changed only by admitted [requests](glossary.md#request) | In | Every change is ordered, retried safely and saved |
| Queries that show each actor only what it may see | In | Clients read [snapshots](glossary.md#snapshot-query), never the world |

## Companies, ships and stations

How: [companies, ships and cargo](companies.md), [stations](stations.md),
[travel and fuel](travel.md).

| Item | Verdict | Why |
| --- | --- | --- |
| Companies, the starter ship, cargo and upgrades | In | Upgrades are bought from the console or [the ship's skill tree](client.md#the-skill-trees) |
| [Berths](glossary.md#berth), [life support](glossary.md#life-support), station charges, [arrears](glossary.md#arrears) and [seizure](glossary.md#seizure) | In | A ship lives on what it can pay for |
| Travel by [torch](glossary.md#torch), fuel and cruise profiles | In | |
| Drives past the torch | Built, [W22a and W22b](kanban/03-done/ships-and-drives/p2-ft-w22b-drives-past-the-torch-the-rest.md) | The torch, the hauler fusion drive and the pulse drive ([travel](travel.md)) |
| Modular oxygen banks for larger hulls | Built, [L07](kanban/03-done/ships-and-drives/p2-ft-l07-modular-oxygen-banks-larger-hulls.md) | [Ships plan](ships-plan.md#modular-oxygen-banks) |
| Algae oxygen recycling | In, [L34](kanban/03-done/ships-and-drives/p6-ft-l34-algae-oxygen-recycling.md) | [Ships plan](ships-plan.md) |
| Station appearance: cultures, corporate colours and logos | Planned, [L63](kanban/01-to-do/graphical-client/p9-ft-l63-stations-branding.md) | Detailed visual design waits for the graphical client |
| Raiders | In | A chance of losing cargo on a cruise, with no combat ([D-195](decision-ledger.md#d-195)) |
| Combat and piracy | Deferred | Not designed; the first loop is trade and development |

## Trading and prices

How: [orders, brokers and observations](trading.md), [prices](pricing.md), [standing policies and
NPC traders](policies.md).

| Item | Verdict | Why |
| --- | --- | --- |
| Limit [orders](glossary.md#order), [brokers](glossary.md#broker) and settlement in whole totes | In | |
| Live and stale market [observations](glossary.md#observation) | In | A trader knows a distant market only from its last visit |
| Exact decimal prices from supply and demand | In | [D-001](decision-ledger.md#d-001), [D-102](decision-ledger.md#d-102) |
| Standing policies and NPC traders | In | Trade goes on while the player is away |
| Consignment storage | In | [D-171](decision-ledger.md#d-171), [trading](trading.md#consignment) |
| Freight contracts | In | [D-174](decision-ledger.md#d-174), [trading](trading.md#freight-contracts) |
| Warehouse receipts | In | [D-191](decision-ledger.md#d-191), [trading](trading.md#warehouse-receipts) |
| Forward contracts | In | [D-192](decision-ledger.md#d-192), [trading](trading.md#forward-contracts) |
| Auctions of seized goods | In | [D-193](decision-ledger.md#d-193), [trading](trading.md#auctions) |
| Loans against stored goods | In | [D-194](decision-ledger.md#d-194), [trading](trading.md#loans-against-receipts) |
| Escrow and letters of credit | Out | Dropped 2026-12-24 ([D-074](decision-ledger.md#d-074)) |
| Cargo insurance | In | [D-195](decision-ledger.md#d-195), [travel](travel.md#raiders) |
| Options and futures | Planned, [L17](kanban/01-to-do/economy/p5-ft-l17-options-and-futures.md) | A stretch goal ([D-073](decision-ledger.md#d-073)) |
| Cases for high-value goods | In | [D-104](decision-ledger.md#d-104), [content](content.md) |

## The regional economy

How: [the regional economy](economy.md).

| Item | Verdict | Why |
| --- | --- | --- |
| [Households](glossary.md#household), needs, [condition](glossary.md#condition), production, [payroll](glossary.md#payroll) and [wage tax](glossary.md#wage-tax) | In | A region's people buy what they need and work what they can |
| The physical chain: extraction, warehouses and transport jobs | In | [D-220](decision-ledger.md#d-220), [D-223](decision-ledger.md#d-223), [the haul](economy.md#the-haul); what companies' own works use still changes hands at the station |
| Tax rates set by a region's governor | In | A player governor sets the wage tax, an AI one steers it to its budget ([a region's wage tax](economy.md#a-regions-wage-tax)) |
| Regional debt, lent by players' and NPCs' companies | In | A region feeds its people on [credit](economy.md#credit), and a debt it cannot repay gives its lender a hold on it ([D-204](decision-ledger.md#d-204)) |
| The power grid, compute and the AI economy | Built, [L31](kanban/00-epics/economy/p5-ep-l31-the-power-grid-and-the-ai-economy.md) | |
| Regions by kind of world; a richer, less developed outer map | Built, [L33](kanban/03-done/economy/p5-ft-l33-regions-by-kind-of-world.md) | Inner worlds start advanced with depleted reserves, outer ones rich and raw: a resource gold rush ([D-018](decision-ledger.md#d-018)). A generated world is undeveloped, ruined or a resource world ([kinds of world](economy.md#kinds-of-world)) |

## Regions, governance and corporate power

How: [regions, governors and public projects](governance.md). Open plans:
[planetary development, corporate power and the frontier](planetary-development-plan.md).

| Item | Verdict | Why |
| --- | --- | --- |
| Several governed [regions](glossary.md#region) on one planet, each with its own people and accounts | In | [D-014](decision-ledger.md#d-014) |
| Founding a homeworld, a development queue, competitive public [tenders](glossary.md#tender) | In | [D-110](decision-ledger.md#d-110), [D-040](decision-ledger.md#d-040); the queue in the client too, in [a region's skill tree](client.md#the-skill-trees) |
| Simple corruption and abstract bribery | Planned, [L02](kanban/03-done/corporate-power/p1-ft-l02-corruption-and-bribery.md) | Only after clean tendering works ([D-040](decision-ledger.md#d-040)) |
| AI regional-control acquisition | Planned, [L03](kanban/03-done/corporate-power/p1-ft-l03-ai-regional-control-acquisition.md) | Player-governed regions stay protected ([D-015](decision-ledger.md#d-015)) |
| Private-port bookings and owner policy | In, [L04](kanban/03-done/corporate-power/p1-ft-l04-private-port-bookings.md), [D-158](decision-ledger.md#d-158) | Basic docking, trade and delivery stay open to all ([D-048](decision-ledger.md#d-048)) |
| Corporate port construction | Built, [L05](kanban/03-done/corporate-power/p1-ft-l05-corporate-port-construction.md) ([D-159](decision-ledger.md#d-159)), and a region's public port run under a tendered operating contract, [L85](kanban/03-done/corporate-power/p2-ft-l85-port-leverage-pilot.md) ([D-164](decision-ledger.md#d-164)) | One opportunity per eligible region ([D-016](decision-ledger.md#d-016)) |
| Resource exploitation, [concessions](glossary.md#concession) and company-controlled colonies | Built for concessions and extraction ([L06](kanban/03-done/corporate-power/p1-ft-l06-resource-concessions-and-colonies.md)); colonies planned, [L87](kanban/03-done/corporate-power/p2-ft-l87-company-colonies-and-puppet-governments.md) | Exclusivity runs on real server time ([D-030](decision-ledger.md#d-030), [D-160](decision-ledger.md#d-160)) |
| New regions generated as players join | In, [L42](kanban/03-done/corporate-power/p7-ft-l42-region-supply.md) | [Region supply](governance.md#region-supply), [D-076](decision-ledger.md#d-076) |
| Government and media influence | Built for lobbying a government the AI runs, [L14](kanban/03-done/corporate-power/p3-ft-l14-government-and-media-influence.md) ([D-173](decision-ledger.md#d-173)); the other channels planned | One bounded mechanic first, after L03 to L06 |
| Detailed politics; whole-civilisation sovereignty | Deferred | One region's control is not a planet's or a civilisation's |

## Space

How: [space](space.md), [travel and fuel](travel.md). Open plans: [space plans](space-plan.md).

| Item | Verdict | Why |
| --- | --- | --- |
| [Star systems](glossary.md#star-system), [lanes](glossary.md#lane), [gates](glossary.md#gate) and cruising | In | A map Manifest owns, on Jettison's transit and docks, grown at its edge as players crowd it ([D-167](decision-ledger.md#d-167)) |
| Stargates opening new systems | In, [L08](kanban/03-done/space/p2-ft-l08-multi-system-navigation.md) to [L12](kanban/03-done/space/p2-ft-l12-a-generated-frontier.md); a government sponsor planned, [L88](kanban/03-done/space/p2-ft-l88-expedition-sponsors-and-deadlines.md) | A funded, unmanned delivery over server time ([D-017](decision-ledger.md#d-017)) |
| Settlement and terraforming in the frontier | Planned, [L13](kanban/03-done/corporate-power/p3-ft-l13-settlement-and-terraforming.md) | |
| Moongates | In, [L35](kanban/03-done/space/p3-ft-l35-moongates.md) | Gates between the planets of one system, one hauled out to a planet with none ([D-132](decision-ledger.md#d-132), [D-169](decision-ledger.md#d-169)) |
| Gate refinements | Planned, [L38](kanban/01-to-do/space/p6-ft-l38-gate-refinements.md) | |
| Station traffic lanes | Deferred, [L36](kanban/01-to-do/space/p6-ft-l36-station-traffic-lanes.md) | Parked |

## Decisions

The product decisions are under [product and scope](decision-ledger.md#product-and-scope) in the
decision ledger; each area's are under its feature document's heading there.
