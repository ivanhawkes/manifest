# Kanban

Manifest's work as cards, one Markdown file each: the task queue, what is being delivered, and every
finished task with its record as it was when it closed. Decisions are in the
[decision ledger](../decision-ledger.md); records that are not tasks (the stage plans, the earlier
plans and assessments, the queue's running status) are listed in the [history](../history.md). Why
Manifest exists, and what is in and out of it, is [scope](../scope.md).

The cards follow Jettison's kanban, which follows the user's website: the same stage folders, file
names and front matter, checked against the same definition, copied here as
[card-front-matter.yaml](card-front-matter.yaml) ([Jettison's
kanban](../../../jettison/docs/kanban/README.md)).

## Stages

A card's stage is the folder that holds it; there is no status field, so moving the file is the
status change and git's history of the file is its audit trail.

| Folder | What it holds |
| --- | --- |
| `00-epics/` | Work built in parts: the five stages. Not a stage: an epic lists its cards under "Cards" and stays open, its `completionDate` null, until each is done |
| `01-to-do/` | The task queue |
| `02-in-progress/` | The task being delivered |
| `03-done/` | Finished tasks, as each was recorded when it closed |

Each stage holds one folder per [group](#groups).

## Cards

A card's file is `p<priority>-<kind>-<id>-<slug>.md`, for example
`p1-ft-l04-private-port-bookings.md`, and its name without `.md` is how other cards'
`dependencies` and `references` name it. The name without its priority is unique.

- **The ID** is the task's [ID](../glossary.md#task-id), lower case. An ID never changes and is never
  reused; a new task takes the next L number (`kanban.py new` finds it). The stages' epics
  are `s1` to `s5`.
- **The kind** is the website's: `ft` a feature, `ep` an epic, `is` an issue, `ts` a test, `dl`
  a deliverable.
- **The front matter:** `title` (40 characters at most), `description` (50), `date` (when the task
  was added), `author`, and `params`: `completionDate` (set when done), `due`, `dependencies`
  (cards to be done first) and `references` (its epic, and related cards); an unused one is
  `null`.
- **The body:** a short paragraph, `<!--more-->`, then the task and when it is done ("**Done
  when**"), what must complete first, and its plan. A finished task's card adds its record. A card
  done is a record, so it is not updated as the code changes.
- **Citing a card:** code and comments cite its ID (`L39`), never its path, which changes as it
  moves; documents link its file, and the link check finds a link a move missed.

| Prefix | Meaning |
| --- | --- |
| M | Maintenance before Stage 1 (finished) |
| H | Stage 1: the host (finished) |
| C | Stage 2: content (finished) |
| A | Stage 3: authority, one hosted world (finished) |
| N | The network: the server and remote clients (finished) |
| W | Stage 4: trading, travel and regional development |
| R | Stage 5: saves and recovery, the distribution (finished) |
| L | Later workstreams |
| S | A stage's epic |
| D-nnn | A decision in the [decision ledger](../decision-ledger.md) |
| J | A card of [Jettison's kanban](../../../jettison/docs/kanban/README.md) |

## How the order is set

A card's priority is its place in the queue, six tasks a step: p1 is the first six, p8 the last.
Work goes from p1 down; within a priority the cards are not ordered. p0 is a task the user has
placed ahead of the queue; p9 is work wanted but not yet queued. Finished tasks moved to cards
(2026-12-05) are p2, as the old order numbers were not priorities.

- **Work from p1.** The priority is the default order for one implementer. Rows whose
  prerequisites are independent may be worked at the same time
  ([D-051](../decision-ledger.md#d-051)); who implements is in the [agent workflow](../agent-workflow.md).
- **Dependencies.** "Must complete first" names the open tasks a row waits on, linked within this
  page, and the choices to settle before building. Finished prerequisites are left out. A
  dependency is complete when its checks and evidence are recorded, not when a patch or a stub
  exists; a useful stub is allowed under [D-056](../decision-ledger.md#d-056).
- **Provision in Jettison before consuming.** A reusable capability the engine lacks is built in
  Jettison first, committed and pinned, and only then used here, as
  [Jettison's game integration](../../../jettison/docs/game-integration.md#provisioning-a-capability)
  sets out. The pin is in [build and gates](../build-and-gates.md). Engine work is in
  [Jettison's kanban](../../../jettison/docs/kanban/README.md), its cards numbered J01 onwards.
- **Every new authoritative mechanic** adds its state to the saves' inventory and its recovery
  tests in its own delivery ([persistence](../persistence.md)).
- **Presentation** may progress once its own prerequisites are met; it must not block the native
  loop.
- **When a task is done**, `kanban.py move` takes its card to `03-done`, its body records
  what was built and the evidence, and the documents it changed are updated in the same commit.

## Groups

| Group | What |
| --- | --- |
| `ships-and-drives` | [Ships and drives](#ships-and-drives) |
| `hosting-and-recovery` | [Hosting and recovery](#hosting-and-recovery) |
| `space` | [Space](#space) |
| `corporate-power` | [Corporate power and planetary development](#corporate-power-and-planetary-development) |
| `economy` | [The economy](#the-economy) |
| `players-tools` | [Players' tools](#players-tools) |
| `graphical-client` | [The graphical client](#the-graphical-client) |
| `foundation` | Stages 1 to 5, the network, and the maintenance before them (M01 to M05) |
| `process` | The tools and checks the work runs through |

Where each area is going, as the roadmap had it:

### Ships and drives

A skiff to a corvette flies a clean fusion [torch](../glossary.md#torch), the medium freighter the
hauler's deuterium fusion and the pulse carrier the nuclear pulse drive, each with its own fuel and an
exclusion radius it may not thrust within, the pulse drive's about populated bodies too, licensed by
a polity and overridden at a fine ([W22b](03-done/ships-and-drives/p2-ft-w22b-drives-past-the-torch-the-rest.md), [D-108](../decision-ledger.md#d-108),
[D-117](../decision-ledger.md#d-117)). Life support grows with them: oxygen in a bank of separately
exchangeable tanks scaled to the hull ([L07](03-done/ships-and-drives/p2-ft-l07-modular-oxygen-banks-larger-hulls.md)), algae recycling that stretches
a ship's reach ([L34](03-done/ships-and-drives/p6-ft-l34-algae-oxygen-recycling.md)), and a rescue, at a price, for running out
([L45](03-done/ships-and-drives/p7-ft-l45-running-out-of-oxygen.md)). Ships are bought and sold at a venue's shipyard
([L48](03-done/ships-and-drives/p7-ft-l48-buying-and-selling-ships.md)), and the compact ship is a personal shuttle
([L119](03-done/ships-and-drives/p9-ft-l119-the-compact-ships-role-and-price.md)), which people pay for a ride in
([L121](03-done/ships-and-drives/p9-ft-l121-passengers-who-pay-a-fare.md)). The designs are in the
[ships plan](../ships-plan.md).

### Hosting and recovery

The dedicated server runs a world with no player connected, and recovers it after a crash. Before it
is hosted for the public, the service is hardened, profiled and soaked unattended
([L01](01-to-do/hosting-and-recovery/p8-ft-l01-hardening-capacity-and-a-soak.md)); its connections are already sealed to the server's key (Jettison's
[J01](../../../jettison/docs/kanban/03-done/network-and-scripts/p2-ft-j01-encryption.md), [D-081](../decision-ledger.md#d-081)). Saves are written off the
thread that steps the world, so a growing world's writes stall no step of a server's
([L40](03-done/hosting-and-recovery/p7-ft-l40-saves-off-the-steps-thread.md)). The built contracts are [the
server](../server.md), [persistence](../persistence.md) and [the host](../host.md).

### Space

The `space` module has the galaxy, jump lanes, gates and routes, but the hosted game crosses one
system by cruising. First they come into the game ([L08](03-done/space/p2-ft-l08-multi-system-navigation.md)). Then new systems
are opened by funded stargate expeditions, timed by distance over the server's running time: their
rules ([L09](03-done/space/p2-ft-l09-stargate-expedition-rules.md)), a first fixed gate pair ([L10](03-done/space/p2-ft-l10-a-fixed-gate-pair.md)), an expedition's
government sponsors and deadlines ([L88](03-done/space/p2-ft-l88-expedition-sponsors-and-deadlines.md)), rival
connections ([L11](03-done/space/p2-ft-l11-rival-connections.md)) and a generated frontier ([L12](03-done/space/p2-ft-l12-a-generated-frontier.md)).
Moongates join the planets of one system ([L35](03-done/space/p3-ft-l35-moongates.md)). Gates are
refined ([L38](01-to-do/space/p6-ft-l38-gate-refinements.md)), and station traffic lanes are
parked until traffic needs them ([L36](01-to-do/space/p6-ft-l36-station-traffic-lanes.md)). The design is the [space
plan](../space-plan.md); what is built is [space](../space.md).

### Corporate power and planetary development

The end goal is a trading company grown into a corporation with a stranglehold on trade, economies
and governments, with no win condition ([scope](../scope.md)). Its levers come in order: corruption in
public tenders ([L02](03-done/corporate-power/p1-ft-l02-corruption-and-bribery.md)), buying AI regions' control
([L03](03-done/corporate-power/p1-ft-l03-ai-regional-control-acquisition.md)), private-port bookings and access ([L04](03-done/corporate-power/p1-ft-l04-private-port-bookings.md)),
company-built ports ([L05](03-done/corporate-power/p1-ft-l05-corporate-port-construction.md), its leverage pilot
[L85](03-done/corporate-power/p2-ft-l85-port-leverage-pilot.md) and the hosted world's sites
[L86](03-done/corporate-power/p2-ft-l86-port-sites-in-the-hosted-world.md)), resource concessions
([L06](03-done/corporate-power/p1-ft-l06-resource-concessions-and-colonies.md)) and company-run colonies
([L87](03-done/corporate-power/p2-ft-l87-company-colonies-and-puppet-governments.md)). Frontier worlds are then settled
([L13](03-done/corporate-power/p3-ft-l13-settlement-and-terraforming.md)) and terraformed
([L90](03-done/corporate-power/p3-ft-l90-terraforming-and-a-colonys-market.md)), and government and media influence follow once that leverage is
proved ([L14](03-done/corporate-power/p3-ft-l14-government-and-media-influence.md)).

<a id="region-supply"></a>A server keeps enough regions open to founding as players join, by
generating new ones outward without moving established ones ([L42](03-done/corporate-power/p7-ft-l42-region-supply.md), done,
[D-076](../decision-ledger.md#d-076)). The design is the [planetary development
plan](../planetary-development-plan.md); what is built is [governance](../governance.md).

### The economy

The economy grows from markets into a physical chain: extraction, surface and orbital transport
jobs, and warehouse handling charges ([L49](03-done/economy/p7-ft-l49-the-physical-chain.md), done). Production follows its
recipes, so an unlocked recipe turns real inputs into its outputs
([L50](01-to-do/economy/p8-ft-l50-recipe-production.md)), carried to it and from it ([L128](03-done/economy/p8-ft-l128-industry-on-the-ground.md), done). Consignment storage ([L16](03-done/economy/p3-ft-l16-consignment-storage.md)) is the base for
warehouse receipts ([L19](03-done/economy/p4-ft-l19-warehouse-receipts.md), done), forward contracts
([L21](03-done/economy/p4-ft-l21-forward-contracts.md), done), loans against stored goods ([L22](03-done/economy/p4-ft-l22-loans-against-stored-goods.md), done) and
auctions of seized goods ([L24](03-done/economy/p4-ft-l24-auctions-of-seized-goods.md), done). Freight contracts
([L18](03-done/economy/p3-ft-l18-freight-contracts.md), done), paid price reports ([L20](03-done/economy/p4-ft-l20-paid-price-reports.md)), cargo
insurance ([L23](03-done/economy/p4-ft-l23-cargo-insurance.md), done) stand beside them, with options and futures as a stretch goal
([L17](01-to-do/economy/p5-ft-l17-options-and-futures.md)).

Regions' governors set their wage tax ([L29](03-done/economy/p2-ft-l29-tax-rates-set-by-a-governor.md), done) and borrow from lenders
([L30](03-done/economy/p5-ft-l30-regional-debt-and-banking.md), done); they gain a power grid and an AI economy ([L31](00-epics/economy/p5-ep-l31-the-power-grid-and-the-ai-economy.md)),
and staple balances by kind of world ([L33](03-done/economy/p5-ft-l33-regions-by-kind-of-world.md), done); gold and gems move in cases
([L32](03-done/economy/p5-ft-l32-cases-for-high-value-goods.md), done). The hosted prices reach 27.3 times their base at most, the
scarcity cap, a venue's want, the curve's ceiling and the spread multiplied
([prices](../pricing.md#base-prices)). The design is the
[economy plan](../economy-and-development-plan.md). The built rules (households and their needs,
health and happiness, grains and medical supplies) are [the regional economy](../economy.md), with
[trading](../trading.md) and [prices](../pricing.md).

### Players' tools

[Standing policies](../policies.md) trade unattended today, scout when they find no trade and fly routes their owners fix
([L46](03-done/players-tools/p7-ft-l46-scouting-and-standing-routes.md), done). A mod's Wasm script may rank their trades without touching settlement
([L39](03-done/players-tools/p6-ft-l39-policy-scripts-in-wasm.md), done; what may follow is in the [policy scripts plan](../policy-scripts-plan.md)). The console
reaches every command and shows the whole snapshot ([L44](03-done/players-tools/p2-ft-l44-the-consoles-missing-commands.md), done), and a client sees
a venue's fees before it pays ([L47](03-done/players-tools/p2-ft-l47-a-venues-fees-in-the-snapshot.md), done).

### The graphical client

The [graphical client](../client.md) is how most players will play: it sends the same
commands and reads the same queries as the [terminal UI](../console.md), on [the server](../server.md),
and must not block the native loop. Its text is in four languages, English, French,
German and Japanese ([languages](../client.md#languages)).

Its first loop, L15a, is done ([history](README.md#stages)): the composition, and the start, company,
market, travel, flight and service screens. The owners' screens, L15b and L15c, are done; what is still to come is its cards, L63 to L72; server play's tracer, reconnecting, a lost request resent and the server picker are done.

## Waiting on the user

What needs the user's answer or action is a `## Waiting on the user` section in the card it holds
up, taken out when it is settled; `rg -l '^## Waiting on the user' docs/kanban` lists them. What
holds up no card is here, each line going when it is settled:

- **Review the numbers.** The price bound, 52 times the base since [L51](03-done/economy/p2-ft-l51-price-inflation.md) so the
  widest spread content accepts fits, where the shipped spread reaches 27.3
  ([prices](../pricing.md#base-prices)); and the drive numbers of [D-108](../decision-ledger.md#d-108),
  proposed by an agent.
- **The packed totes' fallout.** `d7843df` priced every tote by its packed weight and was
  committed without the fixture suites (`ctest -R fixture`), and with the trade, company and
  procurement suites' new expectations unreviewed. Run the fixtures and settle what moved. The
  procurement suite's AI now opens more tenders (6 where it expected 2): find out why.
- **Delete `data/core-config/`?** A git-ignored leftover the build and the `packaging` suite skip
  ([content](../content.md#limits-and-open-work)).
- **Questions from the docs review:**
  - Companies: the long-haul trader (7,200 totes) is in no scenario. Keep it as the hull the skill
    tree balances against?
  - Policies: no shipped scenario has NPC traders, only a test overlay. Intended?
  - Host: [D-070](../decision-ledger.md#d-070)'s "nothing defaults" contradicts
    [D-114](../decision-ledger.md#d-114)'s defaults: amend or supersede? The world seed is fixed at 0:
    a queue row?
  - Space: the hosted game attaches lanes and cruising but no gates or galaxy. Is the scenario's
    list of connections [space](../space.md)'s, or content's and trading's? Is a zero-distance
    expedition right to be refused outright?
  - Economy: a condition's `initial` is never read; the trading fixture's regions grow 150% of
    their staple need, against [D-105](../decision-ledger.md#d-105)'s "about 100 to 110%". Which?
  - Planetary: should founding require a reachable public station? (A private venue's owner can deny
    companies at the dock since [L04](03-done/corporate-power/p1-ft-l04-private-port-bookings.md).)
  - Sandbox: `spaceship.yaml` says the bunkers feed the drive, but `SkillShipFuelBunkers` has no
    prerequisite. Is the data or the comment wrong?
  - Trading: observation rebuilds each docked venue's report every step (a shortcut), and ships
    cannot be transferred. Queue rows?
  - Glossary: split cadence into the economy's and the journal's?

## How to work the kanban

Every step below runs from the repository's root, in the devenv shell. `kanban.py` is Jettison's,
run from the engine the build uses as `"$(scripts/lib/jettison.sh)/scripts/kanban.py" --root .`
([Jettison's scripts](../build-and-gates.md#jettisons-scripts)); the steps write it `kanban.py`.

1. **Find work.** The open cards are `docs/kanban/01-to-do/<group>/`, the lowest priority digit
   first; `02-in-progress/` is what is being delivered. A card's `dependencies` name the cards to
   be done first, and an epic's "Cards" lists its parts.
2. **Add a card.** `kanban.py new <group> "<title>" "<description>" [--kind ft]
   [--priority N] [--stage to-do] [--epic <card>]` writes
   `docs/kanban/<stage>/<group>/p<N>-<kind>-<id>-<slug>.md` with the next free ID (an L number),
   today's date and the front matter filled, and lists it under the epic's "Cards" when `--epic`
   names one. The title is 40 characters at most and the description 50. Then write its body: a
   paragraph before `<!--more-->`, and after it the task, "**Done when**", what must complete first and its plan; add
   `dependencies` by the other cards' names. A group is a folder name; use one of the
   [groups](#groups), or add a row there for a new one.
3. **Build in steps.** Work in several parts gets an epic: `new <group> "<title>" "<description>"
   --kind ep --stage epics`, then a card a part with `--epic` naming it. Parts of one item keep its
   ID with a step's letter (`j81d`); rename a scaffolded card's ID by hand before it is committed.
4. **Start it.** `kanban.py move <card> in-progress` (a card by its name, with or without
   the priority and `.md`); `--priority 0` when the user places it ahead of the rest.
5. **Finish it.** `kanban.py move <card> done` sets `completionDate`, ticks its epic's
   box, and rewrites every link to it in this repository; it prints the other repository's files
   that link it, to be changed there. Then rewrite the body as a record: what was built, what was
   decided, and the exit criterion as met, with the commit's work, in the same commit. An epic
   whose cards are all done gets its `completionDate` by hand.
6. **Reorder.** `move <card> <same stage> --priority N` renames it, and every card naming it follows.
7. **Wait on the user.** A `## Waiting on the user` section in the card it holds up; take it out
   when settled.
8. **Check.** `kanban.py check` and the link check (`lychee --offline --include-fragments`
   over `git ls-files '*.md'`) run first in the gate; run them before a commit that touches cards.
   Stage cards by path (`git add docs/kanban/...`); a `move` is a `git mv`, staged already.

Never edit a card's file name by hand once it is linked: `move` renames and relinks together. A
done card is a record: it is not rewritten as the code changes, though a link that breaks is fixed.
