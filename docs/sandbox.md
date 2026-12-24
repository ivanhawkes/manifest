# The development sandbox

The development sandbox is a small, local economy that a developer plays from the console. It
generates a handful of worlds, moves goods between them a tick at a time, and lets the developer
buy tiers of the skill tree. It predates the [hosted world](glossary.md#hosted-world), and **the
hosted game does not run it**: no player shares it, nothing in it is saved, and nothing in it reaches the hosted world.

What still uses it: the console's sandbox commands (see [Using it](#using-it)), its own test
suites, and a few pure functions and records that the hosted modules borrow (see
[What the hosted game borrows](#what-the-hosted-game-borrows)). The [sandbox](glossary.md#sandbox)
is otherwise frozen: no open task works on it. It stays Manifest's own and is not retired: each
game builds the sandbox it needs, and Jettison provides none, only the common functions a sandbox
stands on (settled 2026-11-25).

## Concepts

| Term | Meaning |
| --- | --- |
| Civilisation | One generated world of the sandbox (`Core::Civilisation`, ids `Civ-01`, `Civ-02`, ...): a name, an [age](glossary.md#age), a population in world units, a treasury, and per-good production, demand and stockpile. Not a hosted [region](glossary.md#region). |
| Tick | One turn of the sandbox's economy (`Simulation::AdvanceTick`). It has no length in time; the hosted world runs [steps](glossary.md#step) instead. |
| [Skill node](glossary.md#skill-node) | One node of the skill tree (`Core::SkillNode`): a `Skill` bought a tier at a time, or a `Tech`, a gate that is open or shut. |
| Resource pool | The points tiers are bought with (`ProgressionManager::GetResources`). The console starts each load with 20. |
| Exclusive group | Nodes sharing an `exclusiveGroupId`: the first tier of one locks the others out for good. |
| [Effect](glossary.md#effect) | What a tier of a node is worth: a list of signed modifiers, one per stat (`Core::EffectDefinition`). A node names its effect by `targetEffectID`. |
| Domain | What an effect's stats belong to: `Ship`, `Yard`, `Route`, `Survey`, `Market` or `Body` (`Core::EffectDomain`). |

## What the hosted game borrows

The sandbox's modules sit low in the module graph, so the hosted modules can and do call into a
few of them. The table says which parts are live in the hosted game and which only the sandbox
runs.

| Part | In the hosted game? | Where |
| --- | --- | --- |
| `Simulation::Generate`, `AdvanceTick`, `PlanTrade` | No | Console and `sim` tests only |
| `MarketPrice`, which `Simulation::GetPrice` applies | Yes | In `types` (`Pricing.h`) with `BasePrice`: content refuses an item whose `basePrice` it does not read, and `trade` seeds each venue's starting prices with `MarketPrice` ([prices](pricing.md)) |
| `ProgressionManager` tiers and resources | No | Console and tests only |
| `ValidateSkillGraph`, `ProgressionManager::Build` (graph validation) | Yes | Content refuses a tree with an unknown prerequisite, a cycle, an unreachable tier or a skill that needs two rivals ([content](content.md)) |
| `EffectCatalogue::Default`, `Has`, `Find` | Yes | Content checks every `targetEffectID`, a hull's `fitableEffects` and an offer's skill against it |
| `ShipStat` | Yes | `company` computes a hosted ship's stats (its hold's `CargoVolume`, its `FuelCapacity`) from its hull and fitted systems ([companies](companies.md)) |
| The skill-tree records (`data/skill-tree`) | Yes, as content | Hosted regions know skills by id ([governance](governance.md)); hosted ships fit ship systems by skill id |

The sandbox's marketplace (`MarketplaceService`, the `market` module), its store (`EntityStore`,
Manifest's facade over EnTT, the `ecs` module) and the effect engines that landed bought tiers on
that store were deleted on 2026-12-10 ([D-152](decision-ledger.md#d-152)): only their own suites ran
them, the console never reached them, the hosted game trades through `trade`
([orders and brokers](trading.md)), and EnTT is used directly, never wrapped.

The module graph shows the same split: the sandbox modules below, and the three hosted modules
and the console that reach into them. An arrow points at what a module depends on.

```mermaid
flowchart BT
  sim --> types
  sim --> config
  progression --> config
  effects
  content["content (hosted)"] --> sim
  content --> progression
  content --> effects
  trade["trade (hosted)"] --> sim
  company["company (hosted)"] --> effects
  console["console (tools)"] --> sim
  console --> progression
```

## How it works

### The economy model

`Core::Simulation` (`source/game/sim`) is a deterministic supply-and-demand model, small enough
to reason about. `Generate` builds the worlds from the loaded content and a seed:

1. Each world takes a name from the shuffled deck of the universe's name pools, and a suffix
   (`Prime`, `Alpha`, ...) by its index; the pools themselves are [content](content.md). The pools
   share names, so a name an earlier world has, compared without case as `show` compares it, gains
   the world's id (`Julius Iota (Civ-60)`), and every name finds its own world.
2. It takes an age, and its population and treasury scale with that age.
3. Its production deck holds only goods whose `ageId` is at or before its own age, so a Stone Age
   world makes no antibiotics.
4. It demands the rest. Goods of the essential categories (water, consumables, medicine,
   pharmaceuticals, seeds, fuels, information, writing and the like) are demanded at every age,
   weighted 2.5 times, so a world that cannot make medicine has to buy it.

Prices follow scarcity. A good's market price is its base price times
`(demand / supply) ^ 0.5`, clamped between 0.2 and 5 times the base. A world's local price moves
that by its own balance against the average world, up to 90 per cent either way
(`Simulation::LocalPrice`). The gap between two worlds' local prices is the trade.

`PlanTrade` finds, for each good, the world with the largest surplus and the world with the
largest deficit. The route moves 80 per cent of the smaller of the two, capped by the seller's
stock. Freight is a flat 8 per cent of the market price per unit moved, never a mass, a volume or a
distance; a route that cannot pay its freight is dropped. The two local prices and the freight only
rank the routes: the buyer pays the seller for the whole shipment at the price midway between the
two, in whole credits rounded down, so the worlds' credits together never change. `AdvanceTick` adds
production to every stockpile, takes demand out of it (counting what went unmet), then trades the 25
best routes the buyers can afford. A run's production and demand are fixed, so each good's prices and
its two worlds are worked out once, as the run is generated. These constants are code, in `source/game/sim/src/Simulation.cpp`, not
balance data.

### The skill tree

[The tech tree](tech-tree.md) draws it. The tree is 103 nodes in eleven files under `data/skill-tree/`, 309 tiers in all. Both
[game modes](glossary.md#game-mode) select the whole tree ([D-061](decision-ledger.md#d-061)): the
items, not the tree, make Astralis small. Every file but `skills.yaml` opens with a comment saying
what its nodes are, what a tier buys and what its `requires` mean.

| File | Nodes | Shape |
| --- | --- | --- |
| `skills.yaml` | 17 crafts, `SkillMining` to `SkillFuelRefining` | `Skill`, 3 tiers, cost 1, all roots but Irrigation, which needs Agriculture, and Water Treatment, which needs Irrigation. No effect: `targetEffectID` is null. |
| `ages.yaml` | 14 age gates | `Tech`, 1 tier, chained in age order; cost rises 1 to 5, 31 for the ladder. No effect. |
| `spaceship.yaml` | 26 ship systems | `Skill`, 3 tiers, cost 1 to 3, no exclusive group. |
| `shipyards.yaml` | Outfitting lines, and on them the dry dock, refit docks and warehousing; modular hulls on the dry dock | Cost 2 to 3. Modular hulls also need the Information Age gate. |
| `lanes.yaml` | Convoy, escort wing, route ward, warden patrol | Cost 2 to 3. |
| `survey.yaml` | Deep survey, mining claim, claim refinery, exclusive claim | Cost 2 to 3. Claims also need the Mining and Smelting crafts. |
| `habitats.yaml` | Domes, closed loop, atmosphere, biosphere | Cost 3 to 4. Domes need the Space Colonisation gate; the biosphere needs Agriculture. |
| `piracy.yaml` | Raider hulls, boarding parties, ransom exchange, safe harbours | Cost 2. |
| `law.yaml` | Admiralty warrant, pirate pardon, tribunal, standing among the crews | Cost 2 to 3. |
| `trade.yaml` | Docking licence, cargo insurance, fencing network | Cost 1 to 2. |
| `services.yaml` | Public medicine, education | Cost 2. They need the Pharmaceuticals and Research crafts. |

A node's fields, as `Core::SkillNode` reads them:

| Field | Meaning |
| --- | --- |
| `skillId` | The id, prefixed `Skill`; a gate's id is its age's `ageId` (`AgeInformation`), so a world in an age finds its gate by the age. |
| `nodeType` | `Skill` or `Tech`. Content refuses a `Tech` whose id names no age. |
| `maxTiers` | At least 1. |
| `requires` | Prerequisites, each a `nodeId` and a `requiredTier`. |
| `resourceCostPerTier` | At least 1. |
| `targetEffectID` | The effect a tier buys; null for the crafts and the gates. |
| `exclusiveGroupId` | The rival group; `CleanStanding` is the only one in the data. |
| `gridX`, `gridY` | Layout for a tree screen: gates on row -1, crafts on 0, ship systems on 1, yards, lanes and survey on 2, habitats on 3, piracy, law, trade and services on -2. |

`ProgressionManager::TryUpgrade` buys one tier when the node exists, is below its last tier, is
not locked out, has every prerequisite at its required tier, and the pool can pay. It refuses
otherwise and leaves the state untouched; the outcome's `reason` says why in words. A node whose own
rival was chosen, or a rival of one it requires, however far back, is locked out for good, and both
`TryUpgrade` and `Describe` name the two.

The tree's value is in the links that cross its files. The diagram shows them, and the one
exclusive group: buying the warrant, the standing or the fence first locks the other two out,
because the three are one reputation spent three ways. `ValidateSkillGraph` refuses a skill whose
prerequisites, itself included, reach two members of one group, which is why the warrant and the
standing are roots and no skill hangs on two of the three.

```mermaid
flowchart LR
  Mining[SkillMining] --> Claim[SkillClaimMining]
  Survey[SkillSurveyDeepRange] --> Claim
  Claim --> Refinery[SkillClaimRefinery]
  Smelting[SkillSmelting] --> Refinery
  Info[AgeInformation] --> Modular[SkillYardModularHulls]
  Colony[AgeSpaceColonisation] --> Domes[SkillHabitatDomes]
  Agriculture[SkillAgriculture] --> Biosphere[SkillTerraformBiosphere]
  Tribunal[SkillLawTribunal] --> Insurance[SkillTradeInsurance]
  Harbours[SkillPirateSafeHarbours] --> Fence[SkillTradeFencingNetwork]
  subgraph CleanStanding
    Warrant[SkillLawAdmiraltyWarrant]
    Standing[SkillLawPirateStanding]
    Fence
  end
  Warrant --> Tribunal
```

The ship systems have nine roots: the forward screen, the forward guns, the navigation computer,
the drive, the long-range mast, the cargo holds, the fuel bunkers, the stealth coating and the
crew. The rest hang on one of them: the side and rear screens on the forward screen, the rear guns
and the forward lasers on the forward guns, the rear lasers on the forward lasers, the trader AI on
the navigation computer, the jets on the drive and attitude control on the jets, the fire-control
and commercial arrays and the countermeasures on the mast, the salvage rig on the holds,
emissions control on the coating, the algae recycler on life support, and damage control on the crew, with the
spares lockers on damage control.

### Effects

`Core::EffectCatalogue` (`source/game/effects`) holds the 55 effects the shipped tree names: 26
Ship, 4 Yard, 4 Route, 4 Survey, 11 Market and 6 Body. The tree says which effect a node buys; the
catalogue says what a tier of it is worth, beside the stat table and its units
(`source/game/effects/include/manifest/effects/EffectTypes.h`). Each modifier moves one
`EffectStat` by `Add` (per tier times tiers) or `Multiply` (by one plus per tier times tiers).
The catalogue is built once, on first use, and refuses at start-up, naming the effect, an
empty or duplicate id, an effect with no modifier, a modifier of zero, and a stat with no row in
the table or of another domain; content refuses a node whose `targetEffectID` the catalogue does
not define, and the `effects` suite checks the catalogue against the ids the staged tree names.

`Core::ShipStat` gives one of a hull's stats: its base, from the `Content::ShipClassSpec` of
`data/ships/hulls.yaml`, with each fitted effect at its tier applied in sorted effect-id order, so
the same systems give the same numbers on every platform; an effect the catalogue does not define buys nothing. The hosted
game computes a ship's hold, fuel tanks and life support with it ([companies](companies.md)). Nothing applies the
other five domains' effects: they are catalogued and checked only.

## Using it

The console's sandbox commands, in a session the console tests run
(`source/tools/console/tests/ManifestConsoleTests.cpp`):

```text
load                  loads the content, rebuilds the tree, sets the pool to 20, drops the worlds
generate 3 42         three worlds from seed 42 (default 8 worlds, seed 1)
list                  every civilisation: id, name, pool, age, population, goods, treasury
show Civ-01           one civilisation, by id or by name (quote names with spaces)
prices 3              the goods furthest above their base price
plan 3                the best routes, with freight and profit
tick 2                advances two ticks (at most 1000)
skills                every node's tier and cost
upgrade SkillMining   buys one tier: "Upgraded SkillMining to tier 1/3, 19 resources left."
status                content, the sandbox, its tree, the hosted world and the connection
```

The console keeps the two worlds apart: the sandbox commands never touch the world `host` starts
([console](console.md)). A failed `load` keeps the session; a successful one discards the
generated worlds and the bought tiers.

The same from C++, over the staged package (signatures from the headers named):

```cpp
#include "manifest/content/Content.h"
#include "manifest/progression/ProgressionManager.h"
#include "manifest/sim/Simulation.h"

const Jettison::Vfs::Mount package{"manifest", "build/clang-debug/mods/manifest"};
const Manifest::Content::ContentSet content =
    Manifest::Content::LoadContent({&package, 1}, "manifest");
std::string error;

Manifest::Core::GenerateOptions options;
options.civilisationCount = 8;
options.seed = 7;
Manifest::Core::Simulation simulation;
if (!simulation.Generate(
        content.ages, content.categories, content.gameMode.items, content.names, options, error))
    return;
for (const Manifest::Core::TradeRoute &route : simulation.PlanTrade(10))
{
    // route.itemId, route.sellerId, route.buyerId, route.quantity, route.payment, route.profit
}
simulation.AdvanceTick(error);

Manifest::Core::ProgressionManager progression;
progression.Build(content.gameMode.skills, error);
progression.SetResources(20);
progression.TryUpgrade("SkillTradeDockingLicence"); // .result, and .reason when refused
```

`source/test/EffectsIntegrationTests.cpp` has the catalogue's and `ShipStat`'s worked examples.

## Limits and open work

- No task schedules work on the sandbox; it is kept for the console and as the home of the shared
  functions above.
- A bought tier changes only the tree: nothing in the sandbox applies its effect, and the crafts and
  the age gates name none.
- Only `AgeSublimation` opens no good: every other age has at least one item.
- A run's credits pool in the worlds that sell and are no good's largest deficit, as they never buy:
  in the shipped pack's default run one world holds all but 0.4% of them by tick 60, and trade
  stops. Nothing taxes or spends them back.
- Freight is a share of value, and `AdvanceTick` reads only `basePrice` of an item's five
  physical fields ([content](content.md) defines them).
- The sandbox's tiers are a free pool of points. The hosted world buys ship systems with credits
  through offers ([companies](companies.md)) and teaches skills through public projects
  ([governance](governance.md)).
- The sandbox's world is not saved; only the hosted world is ([persistence](persistence.md)).

## Decisions

The decisions are in the ledger under
[The development sandbox](decision-ledger.md#the-development-sandbox). The ones that shape this
document: [D-001](decision-ledger.md#d-001) (prices are exact decimals, effect stats stay doubles),
[D-061](decision-ledger.md#d-061) (the two game modes, both on the whole tree) and
[D-152](decision-ledger.md#d-152) (the marketplace, the store and the engines deleted).

## Source

| Module | Key headers | Suites |
| --- | --- | --- |
| `source/game/sim` | `manifest/sim/Simulation.h` | `sim` |
| `source/game/progression` | `manifest/progression/ProgressionManager.h` | `progression` |
| `source/game/effects` | `EffectTypes.h` (stats, domains, operators), `EffectCatalogue.h`, `ShipStats.h` | `effects` (`source/test/EffectsIntegrationTests.cpp`) |
| `source/game/config` | `manifest/config/SimulationConfig.h` (`SkillNode`, `ItemNode`, ...) | through `content` |
| `data/skill-tree/` | eleven files | `data` (`source/test/DataTests.cpp`) |
| `source/tools/console` | `ManifestConsole.h` (the sandbox commands) | `console` |
