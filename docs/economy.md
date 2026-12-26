# The regional economy

Every inhabited region of a [scenario](glossary.md#scenario) runs a small closed economy. Its
employer makes goods and pays wages; its households spend those wages on what they need to live;
the region's [health](glossary.md#health) and [happiness](glossary.md#happiness) follow how well
they are supplied, and in turn set how fast the employer works. All of it trades through the same
venue markets players trade in, so a shortage or a glut the economy makes is a price a player can
act on. This document covers that loop: households, needs, production, payroll and wage tax.

It is built and tested. What it leaves open is under [Limits and open work](#limits-and-open-work).

## Concepts

| Term | Meaning |
| --- | --- |
| [Region](glossary.md#region) | The one owner of a population (`World::Region`): its planet, its governor, its population, its health and happiness. Its money is in two [accounts](glossary.md#account): the public account (the treasury) and the household account. |
| <a id="employer"></a>Employer | A region's one native producer (`Kind::Employer`), with its own account (`EmployerAccount`), its goods and its `World::Production`. It makes every market row that names its region. |
| <a id="batch"></a>Batch | A run of the employer's production (`World::Batch`): whole [totes](glossary.md#tote) of one good at one venue, its duration of work, its progress, and its gross wage bill, reserved as it starts. At most one batch a row is under way. |
| [Household](glossary.md#household) | The region's population as one aggregate buyer and consumer (`Kind::Household`): its goods, its pantry, and the region's household account. No citizen or family is simulated. |
| <a id="pantry"></a>Pantry | The households' state beyond whole totes (`World::Pantry`): what is left in opened totes, each need's unmet total and pressure, the last interval's severity and the count of short intervals. |
| [Need](glossary.md#need) | An essential, from `needs` in `data/tuning/balance.yaml`: a weight, a rate per 1,000 people per simulation day in one unit, and the items that meet it, any of them 1:1 in that unit. |
| [Optional good](glossary.md#optional-good) | A good no need names, wanted by a market row that names the region. Households buy them every interval after the essentials, short or not, as far as each class will spend ([happiness](#happiness)). |
| <a id="severity"></a>Severity | The weighted share of the interval's needs that went unmet, 0 to 1 (`Trade::Severity`). |
| [Condition](glossary.md#condition) | A region's health and happiness, each 0 to 100. A shortage lowers both; a fully supplied interval lets both recover. |
| [Work rate](glossary.md#work-rate) | The share of its full rate the employer works at, from the condition (`Trade::WorkRate`). |
| [Payroll](glossary.md#payroll) | Paying, each turn, the wages a batch's work has earned so far. |
| [Withholding](glossary.md#withholding), [wage tax](glossary.md#wage-tax) | The share of each wage payment credited to the region's treasury instead of its households. |
| [Pressure](glossary.md#pressure) | A need's unmet share smoothed over an hour, 0 to 1. It raises what households bid for the need's goods, and past a quarter it calls a [relief](glossary.md#relief) tender. |
| [Economic turn](glossary.md#economic-turn) | The economy's [cadence](glossary.md#cadence), `economy.intervalSeconds`: 60 simulation seconds, 3,600 fixed steps of 1/60 s. Payroll, sales, household buying and the condition update run on each turn's last step. |

## How it works

The economy is the system `manifest.economy` (`Trade::kEconomy`), registered by `Trade::Register`.
It runs every step, after order expiry and before the brokers requote; its place among the other
systems is in [the step, in order](architecture.md#the-step-in-order).

The diagram shows one step of it, then the brokers' system that follows on a turn's last step.

```mermaid
flowchart TD
    A["Every employer works its batches at its region's work rate"] --> B{"Last step of the turn?"}
    B -- no --> Z["Done for this step"]
    B -- yes --> C["Payroll: each batch's earned wages paid, tax withheld"]
    C --> D["Each employer sells what it holds into its broker's bids"]
    D --> E["Households buy and consume each need, then optional goods"]
    E --> F["Health and happiness move with the interval's severity"]
    F --> G["manifest.brokers requotes every venue"]
```

Regions run one after another in the scenario's order, and needs in the tuning's order, so a run is
deterministic. No region's rules touch another's state: a shortage in one region lowers only its
own condition, though trade can carry the consequences elsewhere.

### Where the goods and money flow

Every exchange goes through a venue's book on the same terms as a player's
[order](glossary.md#order) ([orders and brokers](trading.md)), fees included, and every credit moves
between existing accounts. The economy creates no credits and refills no account.

```mermaid
flowchart LR
    E["Employer"] -- "net wages" --> H["Households"]
    E -- "withholding" --> T["Treasury (public account)"]
    E -- "made goods, at the bids" --> B["Venue's broker"]
    B -- "sale proceeds" --> E
    H -- "credits, at the asks" --> B
    B -- "essentials and optional goods" --> H
```

The diagram shows credits and goods between a region's three parties and the
[broker](glossary.md#broker) of its venue. Households consume what they buy, so those goods leave
the world; a `Trade::Consumed` event reports the totes opened.

### Which rows a region makes and wants

A scenario venue's market rows (`market:` under a venue; see [content](content.md)) tie goods to
regions:

- A row with `production` above 0 must name a `regionId` the venue serves. That region's employer
  makes it at that venue, `production` units a day at the full rate.
- A row naming a region, with `demand` above 0, for a good no need names, is one of that region's
  optional goods.
- A need's good's `demand` only sets its price; households buy it at the need's rate.
- The households keep their goods and buy at the first venue in the scenario that serves the region.
  Content validation refuses a venue serving a region that does not trade every need's items.

### Production

Each step, for each row it makes, the employer adds `fixedStep × work rate` seconds of work to the
row's batch (`Produce` in `source/game/trade/src/Trade.cpp`).

- **Starting a batch.** A batch is about `production.batchSeconds` (86,400 s, a day) of the row's
  rate, rounded to whole totes and at least one; its duration is what that many totes take at the
  full rate. Its gross wage bill is `production.wageShare` of the output's value at its base price,
  in whole credits, raised by what its workers or its governor have [forced](#wages-forced-up). The bill is reserved from the employer's account as the batch starts. An
  employer that cannot fund it starts none until sales refill its account.
- **What does not sell is not made** ([D-144](decision-ledger.md#d-144)). An employer starts no batch of a good while
  it has more than five batches of it unsold (`production.unsoldBatches`), about five days' output, at the station or
  waiting to go up; [its store](#an-employers-store) is not counted. So a few days without a ship send no one home; past that its makers earn
  nothing for it until some sells.
- **Finishing.** A finished batch's totes go onto the region's ground, to be [hauled up](#the-haul). The rest of its
  wages are paid, and the next batch starts with the
  work left over, in the same step. A finished batch whose totes would overfill either waits, finished, for room.
- **A reserve apart from its rate** ([D-220](decision-ledger.md#d-220)). Where the region's
  [deposits](#deposits) name a good its employer makes from the land, each batch is taken from the reserve as it
  starts, and the last is of what is left. With none left it makes no more of it. A good no deposit names has no
  end.
- **Staggered.** A new world's first batches start part done (`Trade::Stagger`), each row's by a different
  share of a batch, so goods come in through the day and not all at once. The first turn pays the wages
  of the work done.
- **The work rate** comes from the condition the last turn left. Each condition's factor runs from
  its floor at 0 to 1 at 100, and the two multiply. At the shipped `condition.healthWorkFloor` of 0.65 and
  `happinessWorkFloor` of 0.5, the worst health takes 35% of a region's production, the worst happiness
  half, and both together leave 32.5% ([D-137](decision-ledger.md#d-137)). A slower rate
  makes the same goods for the same wages, only later.

### Recipes

A market row that names a `recipeId` makes its good from others ([L50](kanban/01-to-do/economy/p8-ft-l50-recipe-production.md)):
the recipe makes that item alone, and its inputs are traded at the same venue. A row without one is made
from the land.

- **Who may work it.** A recipe some project unlocks waits until its region knows it and has that
  project's facility operational. One no project unlocks is known to all. One with a `facility` of its own also waits
  for that to stand in the region ([industry](#industry)), and one with a `skillId` for its region to know the skill.
- **A batch** is whole runs of the recipe, at least one, its inputs and what it makes the employer's. It
  starts only with its wages and the inputs of its runs landed in the [employer's store](#an-employers-store),
  which are used up as it starts: the batch planned, or as many whole runs of it as the inputs there cover. So a recipe short of an input the station holds
  waits for it to come down.
- **Wages** are `production.recipeWageShare` (0.25) of the value the batch adds: its output's base price less its
  inputs'.
- **Buying the inputs** (`Supply`). After the households, on the turn's last step, the employer buys what
  the batches it keeps inputs for lack, a row at a time and the next batch first, each batch's all at once or none. It walks the asks resting at the venue now,
  best first, as the matcher does, and the bids there at or over its sale floor for the batch's output.
  It buys only when the asks supply every input it lacks, and what they cost with their fees, in the
  whole credits settlement charges, the wages, and the [haul](#the-haul) of the inputs down and the output up are no
  more than the output would fetch from
  those bids now, net of fees. Output the bids cannot take is worth nothing to it. Runs it holds every
  input of already cost nothing more and have the best of the bids: buying for more of them is judged by
  what the added output would fetch after theirs and by the added wages. So no input waits on a deeper book, and no batch's inputs cost more than a sale
  it could make covers. Where the asks or bids are too thin for the batch planned, it buys for fewer of its
  runs, down to one: a broker's ladder shows half its target stock, so a batch bigger than that would
  otherwise never start. It keeps back the wages of the batches under way and the next one's, so a dear
  input never stops the food or the water.

### An employer's store

What an employer uses, it uses on the ground ([L128](kanban/03-done/economy/p8-ft-l128-industry-on-the-ground.md),
[D-223](decision-ledger.md#d-223)): its recipes' inputs, its ranks' [upkeep](#ranks), its plants' [fuel](#power) and
what its server farms [wear out](#compute) all come out of its store (`World::Production::store`), into which
[the haul](#the-haul) brings what it has bought at the station.

- **How much it keeps** (`Trade::DrawsKept`). A tote bought just after a round waits an hour for the next and
  another to land. So of each thing it keeps what it uses at once, a batch's inputs, a day's upkeep or a turn's fuel at
  its plants' full power, and as much again for each time it could need more within `haulage.pantryHours` (3): one
  batch's inputs where a batch takes over three hours, two where it takes two, three hours' and a turn's fuel. Validation
  holds `pantryHours` to 3 or more, over the two hours' wait, so nothing stops for the haul while its station has the
  goods.
- **Buying.** Each turn it buys what the store, the way down and its warehouse lack of that: upkeep, fuel and wear first,
  at up to `ranks.upkeepMarkup` (2) times the going ask, keeping back its batches' wages; then its recipes'
  [inputs](#recipes). None of it is sold.
- **What the region makes itself** is kept on the ground as far as the store lacks it, and pays no haul.
- **In a shortage** a good that both a recipe and a plant use goes to whichever draws it first.
- **A new world** starts with its plants' fuel and its farms' wear in store, as its people start with food. Its recipes
  wait two hours for their first inputs, but for the batches it starts part done.


### Ranks

A region's [ranks](glossary.md#rank) raise what it makes, and cost it goods to keep up
([D-139](decision-ledger.md#d-139)). `ranks` in `data/tuning/balance.yaml` holds the numbers.

- **What a rank gives.** Each rank of a skill raises the rate its `items` are made at by `outputPerRank`
  of the rate at rank 0, and what its `facilities` make likewise ([industry's skills](#industrys-skills)). A market row's `production` is its region's at the ranks the scenario starts it
  at. `happinessPerRank` raises its people's [happiness](#happiness).
- **Upkeep.** On each day's last step (`Upkeep`) a rank uses its own project's inputs, spread over
  `upkeepDays` (60), less what is recycled of the metals: 30% at the first rank of smelting to 90% at the
  fifth. They come from the [employer's store](#an-employers-store), and what is left of an opened tote waits for
  the next day.
- **Unpaid, a rank stagnates.** How well it is kept up, 0 to 1, moves a fifth of the way a day to the share
  of its upkeep it had. Its goods are made at 75% of their rate with none paid (`upkeepFloor`), and below
  one half (`climbKept`) the next rank cannot be built. The rank is never lost, and the rest comes back as
  the upkeep does.
- **The pace is the queue's.** A region works one project at a time, the lowest rank first, each a day of bids
  and two days' work once its goods are in, so six developments from rank 1 to 5, 24 projects, take some three
  months: 85 days in `fixture_climb` ([L79](kanban/03-done/economy/p1-ft-l79-development-by-ranks.md)).

### Payroll and wage tax

On the turn's last step each batch pays the wages its progress has earned, less what it has paid
already (`Trade::Earned`): its whole bill times progress over duration, rounded down to whole
credits. Its completion pays the rest. Paid wages never exceed the bill reserved.

Each payment is split by `Trade::Withhold` at the region's own rate, `Region::wageTaxBps` in basis
points of the wages: the whole credits of the gross times the rate go to the region's treasury, the
rest to its households. The part of a credit left is carried in `Production::taxCarry`, in
ten-thousandths of a credit, shared by the employer's batches and kept when the rate changes, so ten
payments of one credit withhold exactly what one payment of ten does, at any rate.

### A region's wage tax

Every region starts at `economy.wageTax.initialBps` (1,000, 10%), and its rate is saved on the
region ([D-098](decision-ledger.md#d-098), [D-120](decision-ledger.md#d-120)). Who sets it follows
its [governor](governance.md#who-governs-a-region):

- **A player's.** `Manifest.Trade.SetWageTax` (`Trade::SetWageTax{regionId, rateBps}`), sent by
  the principal directing the region's governor, posts a rate from `minBps` (0) to `maxBps`
  (5,000, half). It applies from the employer's next payment: a turn already paid is never
  revisited. Refused `UnknownTarget` for no such region, `NotAuthorised` for a sender who does not
  direct its governor (no one does for an ungoverned or AI-run region), `InvalidQuantity` below
  `minBps` and `RateTooHigh` above `maxBps`.
- **The AI's.** As each simulation day's last step ends, after that step's payroll, the economy
  steers each AI-run region's rate towards its budget: up `stepBps` (100, a point) while its
  treasury holds less than its commitments, `reservePerPerson` (20) credits for each of its
  people, and down a step while it holds more than `surplusBps` (50,000, five times) of them,
  within the bounds. In the trading scenario the poorest regions, 10 credits a head, raise theirs,
  the richest, over 100, lower theirs, and the rest hold.
- **No one's.** A region no one governs keeps the rate it has.

Every player sees every region's rate in their snapshot (`Query::RegionView::wageTaxBps`), as
posted, and the console's `tax` command sends the player's.

### The employer's sales

After payroll, each employer offers every tote it holds, but what it [keeps for its own use](#an-employers-store), into
the bids at its venue; what does not
fill at once stays in its warehouse, for no employer order rests. Its floor is its wages per unit, the base
price times `wageShare`, raised as [they are](#wages-forced-up). It never sells below what the goods cost it in wages, and keeps unsold
goods to offer again next turn. A glut fills the broker and lowers its bids, so the maker sells
less, later ([prices](pricing.md)).

### The haul

Whatever a region makes, and whatever its people, its industry and its public projects use, is carried between the
ground and the venue's warehouse by the station's shuttles (`Haul` in `Trade.cpp`;
[L49](kanban/03-done/economy/p7-ft-l49-the-physical-chain.md),
[L128](kanban/03-done/economy/p8-ft-l128-industry-on-the-ground.md), [D-220](decision-ledger.md#d-220),
[D-223](decision-ledger.md#d-223)). Once an hour,
on the hour's last step, after the payroll and before the sales, each venue has a round:

1. **Landing.** What set out the hour before lands: up, in its employer's holding; down, with its households, in its
   [employer's store](#an-employers-store) or at its project (`World::Project::store`). So a tote takes from one to
   two hours.
2. **Room.** The round has room for `haulage.headroom` times what the venue's market is laid out to make, to use in
   recipes and to eat in an hour, and at least `leastTotesPerHour`. The households' goods go first, then what the
   employers' stores lack, then what [public projects](governance.md#projects-and-the-queue) have been delivered, then
   what companies' [extraction projects](#extraction) have waiting, in ID order, then what the employers have made, whose
   batch is a
   day's goods at once and may take hours. Where there is not room for all, each load has a like share (`Rationed`).
   The rest waits where it is, its owner's still.
3. **Paying.** Each owner pays `haulBps` of the base worth of what sets out, once, as it sets out: the venue's
   [fee](stations.md#setting-fees-the-operators-command). Of it, `crewBps` are the crew's wages, paid to the region's
   people less the wage tax, whatever the operator charges. A region's people, its employer and, for its projects, its
   treasury pay as far as they can and are carried anyway; a company pays in full or its goods wait. An employer counts
   the haul before it buys a recipe's [inputs](#recipes), so an operator who charges too much idles the factories and
   loses their trade.

`World::Haulage`, on the venue's market, keeps the last round's figures: its room, the totes up and down, and the
totes left waiting. Goods on the ground and on their way are saved with their owner (`World::Hauled`).

### Households

Then each region's households take each need in turn (`Households` in `Trade.cpp`):

1. **The requirement** is fresh each interval: `perThousandPerDay × population / 1,000 × interval
   / 86,400`, in the need's unit, fractions kept. A missed interval adds no catch-up.
2. **Buying.** If what they hold of the need's goods, opened, on the ground, on its way down and waiting for a
   shuttle, is short of `haulage.pantryHours` of the requirement, they buy whole totes enough for the
   shortfall, within their funds and their warehouse's room. They take the asks resting on the book now, a broker's or a company's, the cheapest among all the need's
   goods first and then the oldest, as the matcher does; an empty broker posts none. Out of funds, they
   buy on [credit](#credit) where a company lends it. Their limit is `a × (1 + 3p)`: `a` is the ask the
   broker posts at its [target stock](glossary.md#target-stock), `p` the need's pressure. A fed
   region pays the going ask, a starving one up to four times it. No household bid rests.
3. **Consuming.** They consume exactly the requirement, from opened totes first and then by opening
   whole ones [brought down to them](#the-haul), in the need's item order. A new world's people start with
   `pantryHours` of each need. What is left of an opened tote stays in the pantry.
4. **Recording.** A shortfall adds to the need's unmet total, and the pressure moves a sixtieth of
   the way toward the interval's unmet share (an hour of 60 s turns). A need's entry appears at its
   first short interval and is updated every interval after, so its pressure falls once it is met.

Then, whether or not every need was met ([L80](kanban/03-done/economy/p1-ft-l80-happiness-of-its-own.md),
[D-142](decision-ledger.md#d-142)), they buy and consume each optional good, as far as each class will spend
([happiness](#happiness)): its row's demand times its
bucket's `demandShare`, at up to its bucket's `premium` over `a`. The buckets group item categories
(`optionalGoods`); a category in no bucket is bought at `a`, all of its demand.

### Banned goods

A good banned at a station ([customs](travel.md#customs)) is no longer made or sold there by its region's employer: a batch
under way is finished, and its goods lie in the warehouse until the ban is lifted. A station a scenario opens with a
ban has none in stock. Orders resting at the market, companies' goods in store and the broker's own dealing are left
as they are, since the broker is the only way people buy.

People still want it. With no lawful supply the broker's stock runs down and its price climbs its curve, and households
pay up to `customs.wantedMarkup` (3) times the going price for a banned good, not their bucket's premium. So a small load
that gets past customs sells at several times what it cost, and a large one drives its own price down.
An industry that uses a banned good may still buy it.

### Condition

The interval's [severity](#severity), which reports show, is each need's unmet share, capped at fully met so that a
surplus of one need cannot make up for another, weighted by `weight` and averaged. The weights set
importance, not quantities or prices. The shipped weights sum to 4.5, so one weight-1 need missing
entirely is a severity of 1/4.5.

`Trade::Updated` then moves health and happiness towards the level the region's supplies keep them at
([D-138](decision-ledger.md#d-138)), 100 with every need met:

- **Health** loses each need's `healthLost` times its unmet share (`Trade::HealthLost`,
  [D-141](decision-ledger.md#d-141)): 16 points for none of one, so a region with no water settles at 84, and
  one with nothing at all at 20. [Overwork](#overwork) takes up to 10 more, and what else may harm a region has the rest.
- **Happiness** has drivers of its own ([below](#happiness)), and no shortage of an essential lowers it.

Each moves its `condition.*PerHour` share of the way in an hour, happiness twice as
fast as health. The new condition sets the work rate from the next step.

A need's pressure past `Trade::kReliefPressure` (a quarter) makes `Trade::Pricer`'s `reliefs` call a relief
tender for a day's shortfall, which the AI issuer publishes ([governance](governance.md)).

### Happiness

Bread and circuses ([D-142](decision-ledger.md#d-142)), in points of 100 from `happiness` in
`data/tuning/balance.yaml`:

| Driver | Points | From |
| --- | --- | --- |
| Possessions | 50 | What each class owns of the [optional goods](glossary.md#optional-good) it would, wearing out over 14 days |
| Something new | 10 | What each class has bought of them these last 3 days |
| Variety | 20 | How many of the eight staples its venue's broker has on offer as the households come to shop |
| Public works | 20 | The ranks of buildings and roads, 4 each, as well as they are kept up ([ranks](#ranks)) |
| Overwork | -40 | The quota its governor sets ([below](#overwork)) |
| No power | -20 | For its people with none of what they draw, in a region with a plant ([below](#power)) |

A region's people are in six **classes** by income (`classes`), each with a part of the household account's
credits (`World::ClassHome`):

| Class | People | Income | Wealth |
| --- | --- | --- | --- |
| Destitute | 10% | 1% | 0% |
| Working poor | 20% | 5% | 0.6% |
| Working class | 30% | 17% | 8% |
| Middle class | 30% | 33% | 28% |
| Wealthy | 9% | 28% | 32.4% |
| Extremely wealthy | 1% | 16% | 31% |

Each turn what came into the account is shared by income (`Trade::Earn`). Each class then pays its people's share of
the essentials, and those who can pay for those who cannot (`Trade::PayTogether`), so no one goes hungry for being poor.
Last, each spends up to a tenth of its funds a day on its people's share of the optional goods (`Trade::Afforded`).
Its allowance comes a turn's share at a time, and what it does not spend it saves, up to `happiness.saveDays` (5) days
of it, starting the world with them saved: a whole tote dearer than they may spend together waits on the shelf until
their savings pay for it, so a poor region still buys its furs, only less often.
A poor class holds only what its wages leave, so low wages, the wage tax and dear food all reach its happiness
through the shops. The region's happiness goes by each class's numbers: the top 1% barely moves it
(`Trade::Contentment`).

In the `stargates` world every region wants cloth, media, radios and electronics, some 0.4 credits a head a day, where
the essentials cost as much, and people start with 5 credits each for every rank of their region (`householdGoods`
and `savingsPerRank` in `data/scenario-additions/stargates.yaml`). Each region's treasury is granted 750,000 credits for each rank
its developments start below the fifth (`climbGrant`, [D-172](decision-ledger.md#d-172)), so an undeveloped region,
whose 500,000 is half its governor's reserve, can pay for its climb.

### Wages forced up

Wages are a share of a good's base price, whatever it fetches, and no employer raises them of itself. Two things
force them up ([D-178](decision-ledger.md#d-178)), each in basis points of the normal wage, and an employer pays the
higher (`World::PaidBps`) for every batch it begins from then on; one under way keeps its bill. The least it
[sells](#the-employers-sales) for rises with them, so dear labour can price its goods out of its venue, and one short
of a batch's wages begins none.

- **A strike** (`Strike` in `Trade.cpp`, `economy.strikes`). As each day ends, a region's workers strike if their
  happiness is below 50 and their employer's gains of late are at least 3 times the wages it paid: its sales less the
  inputs it bought (`Production::recentGains`, `recentWages`, halved each night, as a day's sales are lumpy). For 2
  days no batch is worked, no wages are paid and none of its goods are made, while it sells what it holds. They come
  back for a tenth of the normal wage more, to 15,000 at most, and call no other strike for 14 days, nor in a world's
  first 14. What they win is never lost (`Production::wageBps`).
- **A minimum wage.** `Manifest.Trade.SetMinimumWage` (`Trade::SetMinimumWage{regionId, wageBps}`), sent by the
  principal directing the region's governor, sets it from 10,000, the normal wage, to `economy.minimumWage.mostBps`
  (20,000), refused as the wage tax is. A company's [extraction project](#frontier-concessions-and-extraction) there
  pays its workers by it too. A governor no player directs, the AI's or an NPC's, moves its own a point of the normal
  wage as each day ends (`Trade::SteeredMinimumWage`, [D-181](decision-ledger.md#d-181)): up while its people's
  happiness is below 50 and their employer's gains of late are at least twice the wages it paid, down while they are
  no more than the wages or it pays none. A region no one governs keeps the normal wage.

Each strike's start and end are in the [activity log](persistence.md#the-activity-log).

Every player sees what each region's employer pays, its minimum and the strike it is in (`Query::RegionView`). The
console's `wage` command and the client's regions screen set the player's.

### Overwork

A governor may drive a region's people past the normal rate of work. `Manifest.Trade.SetQuota`
(`Trade::SetQuota{regionId, quotaBps}`), sent by the principal directing its governor, sets its quota from 10,000
basis points, the normal rate, to `overwork.maxBps` (15,000), refused as the wage tax is. Its batches go that much
faster from the next step, and pay their wages as fast.

It costs people two ways:

- **Happiness, by how hard.** At its most the quota takes 40 points from the level it settles at, and a lower one its
  share (`Trade::Overworked`).
- **Health and work, by how long.** Driven people tire (`Region::fatigue`, `Trade::Wearied`), over ten days
  (`wearyDays`), to as worn as their quota wears them. Worn out, at the most, they lose 10 points of health, all that
  overwork can take, and a quarter of their work (`workLost`). Five days at the normal rate rests them (`restDays`).

So a short push pays and a long one costs. At the most, a region makes 1.5 times as much at first, about 1.3 after a
day and less than usual by the seventh, and settles at 0.87. A tenth over the normal rate, kept up, about breaks
even. An AI governor never sets one; a company's [lobby](governance.md#lobbying-a-government) may, for a
term. Every player sees each region's
(`Query::RegionView::quotaBps`) and its people's fatigue, and the console's `quota` command sends the player's.

### Power

A region with a power plant has a grid (`World::Grid`; [D-103](decision-ledger.md#d-103),
[D-196](decision-ledger.md#d-196)). On each economic turn, after the employers' sales (`Power` in
`source/game/trade/src/Trade.cpp`):

- **What it draws.** `power.householdWatts` (200) for each of its people, and `industryWattsPerCredit` (200) for each
  credit of a day's normal wages its batches under way pay, more where its ranks have it work faster and `drawTimes` as
  much for a [recipe](#recipes) that has it. A strike draws none.
- **What it makes.** Its operational plants run in `power.plants`' order until the draw is met. Their fuel comes from the
  region's [employer's store](#an-employers-store), and a plant short of it leaves the rest to the next.
- **Who has it.** Its people first, then its industry, then its [data centres](#compute) (`Trade::Shared`). Industry works at 1.25 times (`poweredWork`)
  the rate of a region without power when it has all it draws, and at 0.75 (`unpoweredWork`) with none. People with none
  of theirs lose 20 points of [happiness](#happiness).

| Plant | Megawatts | Fuel a megawatt a day |
| --- | --- | --- |
| Solar farm | 2 | None |
| Wind farm | 5 | None |
| Grid battery | 3, and no more than the solar and wind farms make | None |
| Fusion plant | 100 | 0.003 totes of `ItemFusionPellets` |
| Nuclear plant | 40 | 0.006 totes of `ItemReactorFuel` |
| Coal plant | 10 | 10 totes of `ItemCoal` |
| Gas plant | 15 | 2 totes of `ItemNaturalGas` |

A grid battery (`PowerPlant::stores`) makes nothing of its own: it keeps what the sun and wind make when no one wants it.

Building a plant needs `SkillElectrification`, which a public project teaches, and the later ones (L31e,
[D-200](decision-ledger.md#d-200)) more: a wind farm or a battery integrated circuits, a nuclear plant `SkillNuclearFission`, which takes
power generation at rank 2, and a fusion plant `SkillFusionPower`, which takes nuclear fission and three quarters of the
[AI capability](#compute). Each plant is a
[project](governance.md#projects-and-the-queue) too, and can be worked again for another. An AI governor queues one once
its region draws nine tenths (`buildAt`) of what its plants can make, or knows electrification and has none: of those
whose fuel its venue trades, the cheapest a megawatt, its goods and sixty days of its fuel (`fuelDays`) together, and a battery only where the sun
and wind make more than its batteries keep. At par, wind and sun cost a little more a megawatt than gas, and nuclear
and fusion plants the least. A region
learns electrification once its smelting and construction are at rank 4.

In `stargates` the six ruined advanced regions start with electrification, integrated circuits and three gas plants each (`electrified` in
`data/scenario-additions/stargates.yaml`), and turbines are made at Fensalir and Nidaros. Gas comes from the wells at
Gimle and Himinbjorg to every highport by ship. Coal, at some 15 credits a tote, is not worth hauling, so only Brokkr and
Jotunheimr, which dig it, sell it, and burn it. Reactor fuel is made at Jotunheimr of Brokkr's uranium, and every highport trades what
the later plants are built of. `trading` and `governance` have no power.

Every player sees each powered region's figures: `Query::RegionView::grid`, a line on the client's Regions screen, and the
console's regions.

### Industry

Some recipes are worked only in a facility of their own (`RecipeDefinition::facility`;
[D-197](decision-ledger.md#d-197)), and draw `drawTimes` the power of other industry paying the same wages:

| Facility | Its recipes | Draw |
| --- | --- | --- |
| Smelter | Copper wire; high-voltage cable | 2; 1 |
| Steel mill | Steel | 3 |
| Chemical plant | Photoresist; optical fibre, reactor fuel, neodymium | 1; 2 |
| Refinery | Diesel | 2 |
| Polysilicon plant | Polysilicon; silicon wafers | 5; 2 |
| Chip fab | Logic chips; high-bandwidth memory and processors, once it knows advanced lithography | 3 |
| Electronics factory | Electronics from tin or from chips, radios, lithography tools, circuit boards, rack servers, AI server racks, power electronics, solar panels; superconductor tape, once it knows superconductors | 1 |
| Battery factory | Batteries | 1 |
| Turbine works | Turbines, data-centre cooling, transformers, wind turbines, reactor components; fusion cores, once it knows fusion power | 1 |
| Robot factory | Robots | 1 |

Remediation, a ruined world's, is a facility too, but no recipe is worked in it
([kinds of world](#kinds-of-world)).

A region builds each as a [project](governance.md#projects-and-the-queue), once: another would make no more, since a
market row gives the rate. A smelter and a steel mill need smelting, a chip fab `SkillIntegratedCircuits`, which a
project teaches a region that knows electrification, and the rest electrification. An AI governor builds one where a
market has its region make what is worked in one, once its treasury holds what the goods would be tendered for
(`FacilityNeeded` in `source/game/procurement/src/Procurement.cpp`).

In `stargates` each region starts with what its industry is worked in (`industry` in
`data/scenario-additions/stargates.yaml`) but two: Straumfjordr builds a chip fab and Skalholt an electronics factory. The
quartz is dug and made into wafers at Jotunheimr, photoresist is made at Gimle's gas well and lithography tools at
Uppsalir; Straumfjordr's chips go to Skalholt, which makes electronics of them. No scenario works a refinery or a battery
factory yet.

### Kinds of world

Every region is on a kind of world ([L33](kanban/03-done/economy/p5-ft-l33-regions-by-kind-of-world.md),
[D-105](decision-ledger.md#d-105), [D-201](decision-ledger.md#d-201)), which decides how much of its people's staples it
grows (`Content::WorldKind`): a scenario's by its record's `kind`, `Developed` where it gives none, and a generated
one's drawn from the stream that generates its system, by the weights of `colony.worlds`, and saved in its
`World::Deposits`, as its market is made from it while a save loads.

| Kind | Its staples as it starts | How it grows |
| --- | --- | --- |
| Developed | Its need or more. Only a scenario has one: a generated world, on which no one lives, never is | By its [ranks](#ranks), as every region |
| Undeveloped | 72% of its need in the scenarios and 79% of a colony's founders' | Into sufficiency by its ranks of agriculture and irrigation: two and three for a colony, whose people have grown by then |
| Ruined | 50% to 60% in the scenarios, 46% of a colony's founders', and 90% of its drinking water | Short at the last rank of both skills; its remediation makes 15% more of its staples and water |
| Resource | None | It imports its food |

**Remediation** (`ProjectRemediation`, 30 totes of steel and 10 of machinery and five days' work) builds a facility of its
own kind, once a region, only on a ruined world whose market is open; anywhere else `Queue` refuses it `UnknownTarget`. While
it stands the region makes `remediation.output` more of `remediation.items` (`RankRate` in `Trade.cpp`), beside what its
ranks raise, at no upkeep. A player directing the region orders it as any project; an AI governor does as it does
its industry's facilities, once its treasury covers the goods, so the `stargates` scenario's
ruined regions order it: four on the first day, and Skalholt and Straumfjordr once they have the factory each lacks.

The `content` suite holds every shipped kind to its side of the line, the scenarios' and the frontier's; the
`company_expeditions` suite grows an undeveloped colony into sufficiency and restores a ruined one.

### Industry's skills

Eight skills belong to industry (L31f, L31e), [ranked](#ranks) to 5 as mining and smelting are, with the same upkeep, each rank
adding a tenth. Each is learned only at the facility it is for, so a region without a chip fab learns no chip fabrication:

| Skill | Learned at | Raises |
| --- | --- | --- |
| Power generation | A coal or gas plant, a solar or wind farm | What each of those makes at the most, for the same fuel a megawatt |
| Nuclear engineering, fusion engineering | Nuclear plant, fusion plant | What each makes, likewise |
| Electrical engineering | Turbine works | All that is made there |
| Chip fabrication | Chip fab | Logic chips, high-bandwidth memory, processors |
| Electronics assembly | Electronics factory | All that is made there |
| Data-centre operation | Server farm | What each farm makes, for the same power, servers and cooling |
| Robotics | Robot factory | Robots |

The last ranks of all but power generation, electrical engineering and nuclear engineering take some [AI capability](#compute): half, and three
quarters for fusion engineering's last two and data-centre operation's fifth, which is built of AI server racks. A region starts with none of these
skills. Its [price](governance.md#buying-a-region) counts its six best ranks, so that learning one never makes it cheaper.

### Compute

A region's server farms make compute and its AI lab turns it into AI capability (`World::Compute`;
[D-103](decision-ledger.md#d-103), [D-198](decision-ledger.md#d-198)), counted in exaflops and from 0 to 1. `compute` in
`data/tuning/balance.yaml` holds the numbers. On each economic turn, after its power (`DataCentres` in
`source/game/trade/src/Trade.cpp`):

- **What its lab wants** is `computePerThousand` (0.02) for each thousand of its people: two exaflops for a hundred
  thousand. A region with no lab wants none, and its farms stand idle.
- **What its farms make** is as much of that as they can, 1 each (`farmCompute`). One at full work draws 5 MW, the lab 1 MW,
  and they have their [power](#power) after the people and the industry: a region with no plant makes no compute. Working, a farm wears
  out the servers and the cooling it was built of over 120 days (`worn`, `wearDays`), which come from the region's
  [employer's store](#an-employers-store), and it makes no more than the share of each that is there.
- **Its AI capability** moves toward the share of what the lab wants that is made, most of the way in ten days
  (`capabilityDays`), and falls back as it came when the compute stops.

All of it has the region's industry work a quarter faster (`automation`) and adds half a day's work to each day of a project that
teaches a skill (`research`), as the day ends. A project of the AI Age takes some (`capability`): advanced
lithography half, without which it neither starts nor goes on.

An AI lab needs `SkillMachineLearning`, which a project teaches a region that knows integrated circuits, and a server
farm integrated circuits. An AI governor of a region with power builds the lab, then farms until they make what it wants, each
once its treasury holds what the goods would be tendered for (`DataCentreNeeded` in
`source/game/procurement/src/Procurement.cpp`). At a chip fab a region then learns `SkillAdvancedLithography`, and so works the
recipes that need it (`RecipeDefinition::skillId`): high-bandwidth memory and the processors made with it, which
go into AI server racks.

In `stargates` no region starts with a lab. Servers are made at Uppsalir of Straumfjordr's chips and Andvari's circuit boards,
cooling at Nidaros and optical fibre at Jotunheimr, of its quartz. Every player sees each region's figures
(`Query::RegionView::compute`), on the client's Regions screen and in the console's regions.

### Basic income

A region's treasury may pay its people a basic income ([D-145](decision-ledger.md#d-145)), everyone alike, so it
matters most to the poorest classes. `Manifest.Trade.SetBasicIncome`
(`Trade::SetBasicIncome{regionId, enabled, perThousand}`), sent by the principal directing its governor, turns it on
or off and sets its amount, in credits for each thousand people a day up to `economy.basicIncome.most` (2,000),
refused as the wage tax is. It is paid each turn before the households buy, as far as the treasury has it, an AI governor's only from what it
holds over its reserve.

An AI governor decides its own as each day ends, to keep its region productive (`Trade::SteeredIncome`): 100 more
while its people work at less than 95% of their full rate and more money would buy them something, a class of them
unable to afford all the optional goods it wants or all of them together holding less than a day of their essentials
at the asks; 100 less while at more than 98% or while neither is so; and never more than what its treasury holds over
the [reserve its wage tax steers to](#a-regions-wage-tax) could pay for 30 days ([D-172](decision-ledger.md#d-172),
[D-175](decision-ledger.md#d-175)). Raised while what held its people's work
down was something money cannot buy, variety or public works, it ran at the most until the treasury was spent. The regions screen of the [client](client.md) shows every region's, and the player
sets their own there or with the console's `income` command.

### Credit

A region short of funds is fed on credit ([L30](kanban/03-done/economy/p5-ft-l30-regional-debt-and-banking.md),
[D-204](decision-ledger.md#d-204)). Every loan moves a lender's credits, so none is minted.

**Lending.** A company offers a region credit with `Manifest.Trade.OfferCredit`
(`Trade::OfferCredit{regionId, limit, rateBps}`): the most it may be owed and a yearly rate up to the usury limit,
`charges.maxArrearsRateBps`. Sent again it changes the offer, though not to a higher rate while anything is owed, and a
limit of 0 withdraws it, what is owed staying owed. The region cannot refuse, whoever governs it. Each offer is a line of
its `World::Borrowing`, at most 16, public to all.

| Refusal | When |
| --- | --- |
| `UnknownTarget` | There is no such region, or none of the company's credit there to withdraw. |
| `NotAuthorised` | The sender directs no company. |
| `InvalidQuantity` | The limit or the rate is below 0. |
| `RateTooHigh` | The rate is past the usury limit. |
| `Closed` | The rate is above the one at which the company is owed already. |
| `LimitReached` | The region has 16 lines. |

**Borrowing.** Two things draw on the lines, the cheapest rate first and then the oldest offer, each as far as its limit and
its lender's account go: a need's tote the households cannot pay for, which they then buy as any other
([households](#households)), and a relief tender for food or water the treasury cannot fund
([the AI issuer](governance.md#the-ai-issuer)). Optional goods, projects and basic income never do. What the lines cannot
cover whole is not lent, and the region goes short.

**Repaying.** After each payroll `credit.repayShareBps` of the wage tax just withheld goes to the creditors, the oldest debt
first, but nothing while a need went short in the people's last interval: food and water come first. A project's works
come after: its tenders spend only what the treasury holds past its debts. Extraction's wage tax is not shared.

**Default.** As each day ends every debt gains a day's interest, compounding. A debt is judged every `credit.graceDays` from
the day it began. Smaller than at some day's end within them, it starts another period. No smaller, it is paid in full if
the people are fed and the treasury holds it and a day of their essentials besides, and is otherwise in default. So a region
that keeps up never defaults, and one that spirals does in its first month. While any debt is in default no company lends
the region more, and `credit.defaultShareBps` of its wage tax repays. The default ends when the debt is paid in full;
nothing is forgiven.

**What a debt gives.** What a region owes a company in default comes off [its price](governance.md#buying-a-region) to that
company, and buying it pays that much of the debt. A region a player governs is never sold. Once a region owes
`credit.claimPerPerson` for each of its people in all, its largest creditor (of equals the longest owed, then by ID) has
first claim on its [concession](#the-concession), unless that company's own player governs it:

- one not yet granted goes to that creditor as the port is built, not to the port's builder, but only if the debt
  began before the port was started;
- one granted passes to that creditor as the day ends, for the rest of its term, only if the company that holds it is
  the governor's own. No one else ever loses a concession to a region's debts.

The debt is not reduced by either.

**NPC lenders.** In a scenario with `lending: true` (the trading one), each NPC company keeps one line on offer as each day
ends, to the region it lends already or else the one of those with people and no NPC's line whose households hold the
least a head: `credit.npcShareBps` of its account past what it is owed, at `charges.arrearsRateBps`. No shipped scenario
authors [NPC traders](policies.md#npc-traders), so for now only a deleted player's company lends.

| Tuning (`balance.yaml`, `credit`; best guesses) | Value |
| --- | --- |
| `repayShareBps`, `defaultShareBps` | 25% and 50% of the wage tax |
| `graceDays` | 30 |
| `claimPerPerson` | 5 credits, some 12 days of a person's essentials |
| `npcShareBps` | 10% |

### Fast-forward

Between turns the economy only adds the same work to each batch every step, so it declares those
steps [quiet](glossary.md#quiet-step) to the engine; see
[Jettison: quiet steps and fast-forward](../../jettison/docs/simulation.md#quiet-steps-and-fast-forward).
Its `next` names the first step it must run: the turn's or the day's last, or sooner a batch
finishing, a batch that can start on what has landed, or a finished batch with room. Its `skip` adds the passed steps' work with
`Trade::Added`, which gives to the bit what adding it a step at a time gives. So a
[fast-forwarded](glossary.md#fast-forward) world saves the same bytes as a stepped one.

### State and saves

The economy's state is saved world state: `Region` (population, health, happiness, wage-tax rate, minimum wage), the employer's
`Production` and `Stock`, the household's `Pantry` and `Stock`, the three accounts, a powered region's `Grid`, one with a data centre's `Compute` and one's `Borrowing` that is offered credit. All but
the last three are made from the scenario's regions as the world is created (`source/game/world/src/World.cpp`). A
world is refused for a batch past its duration or paid past its wages, batches out of order, a tax
carry of a whole withheld credit or more, a wage-tax rate outside 0 to 10,000 basis points, a wage below the normal one, or a
pantry value out of range (`World::Broken`;
[saves](persistence.md)).

Players see every region's population, health, happiness, wage-tax rate and [credit](#credit) in their snapshot
(`Query::RegionView`), and the treasury only of a region they govern. The pantry and its shortages
are not in the snapshot.

## Using it

### Tuning

The needs, the optional-goods buckets, the condition and the production rules are in
`data/tuning/balance.yaml` (an excerpt):

```yaml
economy:
  intervalSeconds: 60
  wageTax:
    initialBps: 1000
    minBps: 0
    maxBps: 5000
    stepBps: 100
    reservePerPerson: 20
    surplusBps: 50000

needs:
  - needId: NeedStapleFood
    weight: 1
    healthLost: 16
    perThousandPerDay: 0.5
    unit: Tonne
    items:
      - {itemId: ItemRice}
      - {itemId: ItemWheat}
      # ... oats, barley, beans, lentils, chickpeas and peas
  - needId: NeedHygiene
    weight: 0.5
    healthLost: 16
    perThousandPerDay: 30
    unit: Unit
    items: [{itemId: ItemSoap}]

optionalGoods:
  - bucketId: BucketLuxury
    premium: 0.05
    demandShare: 0.5
    categories:
      - {categoryId: CategoryLuxuryGoods}

condition:
  healthPerHour: 0.0133
  happinessPerHour: 0.0266
  healthWorkFloor: 0.65
  happinessWorkFloor: 0.5

production:
  batchSeconds: 86400
  wageShare: 0.45
```

The five shipped needs, each per 1,000 people a day, are staple food (0.5 t), drinking water
(3 kL), basic medical supplies (5 kg), salt (0.05 t) and soap (30 units). A region of 25,000 people
needs 12.5 t of staples a day, about 8.7 kg each 60 s turn, met by any mix of the eight staples.

Content validation (`source/game/content/src/Content.cpp`) refuses: no needs, or one twice; a
weight or rate not above 0; a need's item that names nothing, appears twice or is not traded in the
need's unit; a category in two buckets; a `demandShare` outside (0, 1]; a `wageShare` outside
[0, 1); and a `wageTax` whose bounds are not 0 <= `minBps` <= `initialBps` <= `maxBps` <= 10,000,
a `stepBps` outside [0, 10,000], a `reservePerPerson` below 0 or a `surplusBps` outside [10,000,
1,000,000]; a `minimumWage.mostBps` below 10,000, or one that with `strikes.mostBps` takes wages past a good's
base price, a `stepBps` outside [0, 10,000], or a `lowerGainsBps` not below `raiseGainsBps`; and `strikes` of no days, no raise or a most below the normal wage.
It refuses too a scenario in which a good waits on itself (`CheckSupply`): made only by recipes whose inputs, or
the inputs of the projects that unlock the recipe, build its facility or teach its skill where its region starts
without them, cannot be made before it at any venue. A good only in stock counts as supplied. It does not ask
whether a ship can reach the venue that makes one.

### A region in a scenario

A region gives its population, its three accounts' starting credits and its starting condition;
its venue's market rows say what it makes and wants. From `data/scenarios/trading.yaml`:

```yaml
regions:
  - regionId: RegionPhestosHighlands
    planetId: PlanetPhestos
    civilisationId: CivilisationPhestos
    governorId: ""
    population: 25000
    householdFunds: 5000000
    publicFunds: 1000000
    employerFunds: 1000000
    health: 100
    happiness: 100

# under the venue serving RegionPhestosHighlands:
    market:
      - {itemId: ItemRice, regionId: RegionPhestosHighlands, production: 10, demand: 1.5625, stock: 552}
      - {itemId: ItemGlassware, regionId: RegionPhestosHighlands, production: 0, demand: 120, stock: 40}
      - {itemId: ItemBasicMedicalSupplies, production: 0, demand: 125, stock: 10}
```

Phestos Highlands' employer grows rice there, and glassware is one of its households' optional goods.
The medical supplies are a need's good: households buy them at the need's rate, and the row only
prices them.

### The rules in code

The pure rules are in `manifest/trade/Economy.h` and are tested directly. From
`source/game/trade/tests/EconomyTests.cpp`:

```cpp
CHECK(WorkRate(50.0, 50.0, tuning) == doctest::Approx(0.61875));
CHECK(WorkRate(0.0, 0.0, tuning) == doctest::Approx(0.325));

// Food and water met, no medical supplies: a third; a surplus of food makes up for none of it.
const NeedMet surplus[]{{1.0, 8.68, 100.0}, {1.0, 52.08, 52.08}, {1.0, 0.087, 0.0}};
CHECK(Severity(surplus) == doctest::Approx(1.0 / 3.0));

const Withholding hundred = Withhold(100, 0, 1000);
CHECK(hundred.households == 90);
CHECK(hundred.treasury == 10);

CHECK(Earned(100, 243.0, 600.0) == 40);
```

The same file's hosted cases follow one batch of medical supplies at Briseis Coast: 469 credits
reserved, 46 paid at the first turn (4 withheld, 0.6 carried), all 469 paid by 600 s (46 withheld),
and its tote sold to the broker that turn.

## Frontier concessions and extraction

A port built on a frontier region gives its company a time-limited exclusive right to the region's
remaining reserves, a [concession](glossary.md#concession), and an extraction project turns them into goods
to sell (L06, [D-160](decision-ledger.md#d-160)). The rules as chosen are the
[planetary plan's](planetary-development-plan.md#l06); this section is how they are built.

### Deposits

A region the scenario authors `frontier: true` or with `deposits` holds a `World::Deposits` from the start:
whether it is on the frontier, the term of running time its concession is granted for
(`concessions.termHours`, 72, in milliseconds, 0 off the frontier), and its reserves by item, separate from
what its employer produces. Past exploitation is authored as a depleted reserve. Nothing replenishes a
reserve, and a deposit is one region's. The governance scenario's Glaukos South is the frontier, 480 totes
of tin in its ground; Cassiopea's, most of it worked out, is 480 its employer digs.

### The running clock

Each world keeps one cumulative `World::RunningClock`, the milliseconds its host has observed it running,
on a `Kind::Clock` entity made at the first observation. It is real server-running time, not the step
clock, so fast stepping, `--speed` and a fixture's fast-forward never spend a term. Only the
administrator's `Manifest.Company.ObserveRunning` advances it: the server observes before each flush and
once as it stops ([saves: the running clock](persistence.md#the-running-clock)), so the clock never goes back
and a replay reads no machine's clock. Each observation spends as much of every exclusive concession's term,
in concession ID order.

### The concession

When `manifest.ports` builds a port on a frontier region that has none, it grants the port's company a
`World::Concession` on the region's entity: its ID (`Concession<n>`, issued with no entity of its own), the
planet and region, the company, its scope (the reserves' items), the term, the running clock at the grant,
the term left and a revision, which each change raises. The right is the company's, whoever later operates
the port, but for a region's debts: its largest creditor may take the grant, or take over the governor's own
([credit](#credit)). A region is granted once, and nothing renews or extends it. The diagram is the plan's: a site
reserved or open grants nothing; `Exclusive` while any term is left; reopened, for good, once it is spent.

| While | Who may start an extraction project there |
| --- | --- |
| No port built | No one (`Closed`): exploitation needs infrastructure |
| Exclusive | Its company alone; another is refused `NotAuthorised` |
| Spent | Any company |

A company whose concession a creditor took over still receives what its project had extracted. The project then stands
still, at no cost, until the term ends, and refuses deliveries (`NotAuthorised`).

### Extraction

`Manifest.Company.StartExtraction{regionId, companyId, venueId}` makes a `Kind::Extraction` project
(`Extraction<n>`), one a company a region, its haul received at `venueId`: a venue serving the region with
a station that takes the haul without leave, a public one or a port its company's own organisation
operates, since another's private port may refuse it (L04). Its equipment, `extraction.inputs` in
`balance.yaml`, is delivered from a docked ship by `DeliverExtraction{extractionId, shipId}` as a port's
goods are; all in, it is consumed and the project is `Working`.

`manifest.extraction`, after the ports and before the berths, works each project in ID order as each
simulation hour ends: the haul in transit goes into the company's `Stock` at its venue (as far as the
warehouse has room), what is on the surface goes into transit as far as the venue's [shuttles](#the-haul) have
room and its company pays them, and up to `extraction.totesPerHour` of the
region's reserves go to the surface. A tote so takes two hours from the ground to the warehouse, and what
left the surface, what is in transit and what was received are each saved (`World::Extraction`). Several
projects share a region's reserves after expiry, the lower ID first each hour. As each day ends a working
project pays `extraction.upkeep` for the day to come, or is idle through it; one whose reserves and haul are
gone is `Exhausted` and costs nothing more. Returns come only from selling the goods.

**Labour** (L87, [D-161](decision-ledger.md#d-161)). Taking from the reserves needs `extraction.workers` of
the region's people each hour, as an employer's batches need its people: hired from those no project before
it hired that hour, each paid `wagePerWorkerHour`, raised by the region's [minimum wage](#wages-forced-up), from its company's account, the region's
[wage tax](#a-regions-wage-tax) withheld for its treasury and the rest to its households. Robots stand in for
them: once a project works, `DeliverExtraction` installs totes of `robotItem` from a docked ship, each
replacing `workersPerRobot` workers, unpaid, up to all of them. Short of people or of the wages, a project
takes nothing from the reserves that hour, though its haul still moves; so an uninhabited region is worked
by robots alone.

| Tuning (`balance.yaml`) | Value |
| --- | --- |
| `concessions.termHours` | 72 running hours |
| `extraction.inputs` | 100 totes of steel, 40 of machinery and 20 of robots, some 0.21 million at base prices |
| `extraction.upkeep` | 10,000 credits a simulation day |
| `extraction.totesPerHour` | 1 |
| `extraction.workers`, `wagePerWorkerHour` | 100 people, 2 credits each an hour (4,800 a day) |
| `extraction.robotItem`, `workersPerRobot` | `ItemRobots`, a tote for 5 workers: 20 totes, some 62,500 at base prices, replace them all |

At the server's pace a concession's 72 running hours yield 72 totes, 70 of them received, worth some
2.52 million at tin's base price, against a port and project of some 2.98 million: about 85% back before
expiry (84% with L87's wages), the rest from extraction after it, shared with rivals
([L06's record](kanban/03-done/corporate-power/p1-ft-l06-resource-concessions-and-colonies.md)).

### A company's colony

A company may found a [colony](glossary.md#colony) on a frontier region no one governs (L87,
[D-161](decision-ledger.md#d-161)): its own people, governed by a [puppet government](glossary.md#puppet-government)
its company controls, apart from its concession. It may settle its player's homeworld so too, one founded on a
generated world where no one lives, whose government it keeps
([founding a homeworld](governance.md#founding-a-homeworld)).

- **Founding.** `Manifest.Company.StartColony{regionId, companyId, displayName}` makes a `Kind::Colony`
  (`Colony<n>`), one a region, refused `Closed` off the frontier and `Governed` where someone else governs or people already live
  under the sender's own government.
  `DeliverColony{colonyId, shipId}` delivers `colony.inputs`, its equipment, life support and settlers, from a
  docked ship at a venue serving the region, as an extraction's equipment is. All in, in that step, they are
  consumed, `colony.founders` people, the settlers carried, join the region's, and a new polity of its name, directed by the
  sender, governs it, with `World::Puppet{companyId}` on its organisation as its control link.
- **Its government.** The region's treasury, public money as every region's, is the puppet's budget, and its
  wage tax, minimum wage, quota, basic income and projects are set with the governor's commands
  ([governance](governance.md#who-governs-a-region)); the company pays nothing into it and cannot spend it. A
  puppet is no homeworld: its player may still found one, it adds nothing to the price of the regions they
  buy, and a region a player directs is not for sale.
- **Its people** grow by `colony.growthPerDay` at each day's end (`manifest.colonies`, after the
  extraction) that was not a short one (below), and not otherwise. The only other
  people who change are a core world's, as it makes settlers (below).
- **Settlers on sale** (L90, [D-177](decision-ledger.md#d-177)). The stargates world's populous regions, those of
  25 thousand people written or more (`colonyGoods`, `data/scenario-additions/stargates.yaml`), each make
  `colony.settlerItem` at their highport as their employer makes any good, from the land, its wages the usual
  share of the item's base price, and sell it to the broker, so a player buys settlers from its asks as any good.
  A batch's people leave the region as it is made, `World::Region::population` falling by its totes' people
  (`Trade::Produce`); a batch that would leave fewer than `colony.emigrationFloor` is not started, so a region
  never empties itself. The same highports make habitat modules and stock the rest of `colony.inputs`, so one
  market outfits a colony. The goods' starting stock is what the broker holds at the start, its people already
  among those waiting to leave, not taken from the written population.
- **One household rule.** What a colony's people eat of their stock is what an economy's households eat of theirs,
  `Trade::Eaten`: from the tote opened, then whole totes opened one at a time.
- **Out of every economy** (a generated region, L13, [D-170](decision-ledger.md#d-170)), till its port is built no
  market feeds its people: `DeliverColony` on the founded colony delivers every good a need names aboard into their stock at
  the venue serving the region, and at each day's end they consume a day of every need from it at the
  economy's rates, opening whole totes into their pantry; a need short counts the day short. Their company
  pays for what it delivers.
- **Terraforming** (L90, [D-183](decision-ledger.md#d-183)). A founded colony changes its generated world through the
  stages of `colony.terraforming`, one after another: the atmosphere, then the biosphere. `DeliverColony` brings what
  the stages left to do use with the provisions, and each day's end does a day's work if a day's goods are all in,
  and none otherwise (`Terraform` in `Concessions.cpp`). The world's environment is the days worked
  (`Colony::terraformedDays`), never lost. By the share of a stage done (`Content::StageDone`) the world meets
  that much of a need itself, water and then food, so less is delivered, and its people grow faster. A region in the
  scenario's economy is not terraformed; a generated one's goes on once its port has opened its market.
- **A colony's market** (L90, [D-188](decision-ledger.md#d-188)). As its company's port over it is built, the port's
  venue takes the rows of its [kind of world's](#kinds-of-world) `colony.worlds` market its scenario trades, each the colony's region's, and the region joins the
  scenario's regions ([the content a world grows](world.md#the-content-a-world-grows)), so its employer, households
  and broker work as any region's from the working capital its company put up
  ([D-184](decision-ledger.md#d-184)). `DeliverColony` then takes only what terraforming uses; the share of a need
  the world meets is a share its households buy less of (`Content::Relieved`). Its concession is extracted from
  the port, whose broker buys the copper hauled up.
- **Its development** (L33, [D-201](decision-ledger.md#d-201)). From then the player directing its government queues its
  projects and sets its development policy as any governor does, their goods tendered at its port. A thousand
  people's wage tax is some hundred credits a day, so on a world that farms its company puts up a treasury for
  them too, public money from then; an undeveloped or a ruined world's market prices what its farming's ranks and its
  remediation are built and kept up with, and a resource world's does not.
- **A claim that lapses** (L110, [D-189](decision-ledger.md#d-189)). `StartColony` holds `colony.deposit` from its
  company's account (refused `InsufficientFunds` short of it) and sets `Colony::deadline`, `colony.deadlineDays` of
  steps on. Founding returns the deposit whole. Unfounded at its deadline the claim lapses (`colony-lapsed`), or its
  company's principal abandons it first, `Manifest.Company.AbandonColony{colonyId}` (`colony-abandoned`; refused
  `Closed` once founded): the deposit comes back less `colony.chargeBps` of it, the goods delivered go to the
  company's stock where they were delivered, and the colony is kept as `ColonyPhase::Lapsed`, its region free to
  claim. Of two claims in one
  step the first accepted holds the region.
- **A colony that fails** (L110, [D-189](decision-ledger.md#d-189)). Each day's end counts a founded colony's short
  days in a row (`Colony::shortDays`), a day not short clearing them, only while it has a market to buy from: on a
  generated world, from its port's completion, none counted before, or once `colony.portGraceDays` of its founded
  days (`Colony::portlessDays`) have passed with no port, so a company cannot hold a world by never building one
  (the user's, 2026-12-22). A day is short that went without more than `colony.shortShare` of any one need of it, told
  from the households' unmet totals at the last day's end (`Colony::unmet`), so a minute the market ran dry is none (the
  user's, 2026-12-24); a day not short is one its people grow on too. At `colony.failDays` it fails (`colony-failed`,
  `ColonyPhase::Failed`): its own people leave, the founders as they grew (`Colony::people`), those who lived in the
  region before it staying, and its puppet government governs nothing, so the region is ungoverned, any company's to
  claim as a fresh frontier world. The failed colony is kept, saved, as its record; a colony founded there later keeps
  what it terraformed.
- **A planet's cooldown.** Founding, buying and a colony save `World::Acquired{companyId, step}` on the
  region; a company buys another region on that planet only once `company.expansionCooldownDays` have
  passed ([buying a region](governance.md#buying-a-region)).

| Tuning (`balance.yaml`) | Value |
| --- | --- |
| `colony.inputs` | 4 totes of habitat modules, 20 of machinery, 20 of oxygen, 10 of scrubber cartridges, 20 of drinking water and 20 of rice, some 0.31 million at base prices, and 4,000 of passengers, the settlers, a million |
| `colony.founders` | 1,000 people |
| `colony.settlerItem` | `ItemPassengers`, of which `colony.inputs` carry exactly the founders |
| `colony.growthPerDay` | 0.002, about 6% a month |
| `colony.emigrationFloor` | 50,000 people a region keeps as it makes settlers |
| `colony.capital` | 20,000 to the employer, 10,000 to the households and 600,000 to the broker, put up with a colony's port's cost, and its kind of world's `treasury` with them |
| `colony.deposit`, `colony.chargeBps` | 100,000 credits held by a claim, 2,000 basis points (20,000) of it kept if it lapses or is abandoned |
| `colony.deadlineDays` | 21 days to found a claimed colony |
| `colony.failDays` | 10 short days in a row, with a market to buy from, fail a founded colony |
| `colony.shortShare` | 0.01, the share of a need's day that may be missed before the day is short |
| `colony.portGraceDays` | 21 founded days with no port, after which short days count without a market too |
| `colony.worlds` | Each kind's weight, treasury and market, as a venue's rows. All make copper at 0.17 and want salt at 0.05, soap at 30 and medical supplies at 5; the broker's targets are 10 of copper, 120 of water, 24 of the staples made or wanted, 4 of salt and of medical supplies, and 2 of soap and of each other staple |
| — Undeveloped | Weight 2, treasury 100,000; wheat made at 0.23, chickpeas at 0.165 and drinking water at 3.5; rice wanted at 0.25; tools, iron, steel, machinery, copper wire, robots and electronics priced |
| — Ruined | Weight 1, treasury 100,000; rice made at 0.13, lentils at 0.1 and drinking water at 2.7; wheat wanted at 0.25; the same goods priced |
| — Resource | Weight 2, no treasury; drinking water made at 3.5; rice and wheat wanted at 0.25 |
| `remediation` | 15% more of the eight staples and of drinking water |
| `colony.terraforming` | Atmosphere, 30 days of 20 totes of nitrogen and 1 of machinery: 80% of the drinking water, and half as much growth again. Biosphere, 30 days of 10 of nitrogen and 2 of phosphorus: 80% of the staple food, and as much growth again. Some 1.25 million at base prices in all |
| `colonyGoods` (stargates) | settlers 0.5 a thousand people a day (0.05% of a region's people), 2,000 totes at the start; habitat modules 0.0001 a thousand a day, 20 totes; nitrogen 0.3 t a thousand a day, 40 totes, and phosphorus 0.05 t, 10 totes, for terraforming; 10 totes of each other input |
| `company.expansionCooldownDays` | 3 simulation days |

The governance world's frontier, Glaukos South, has 25,000 people already, so a colony's founders join them
there. A generated frontier's regions have none ([L12](kanban/03-done/space/p2-ft-l12-a-generated-frontier.md),
[D-167](decision-ledger.md#d-167)): with no port in their system till a colony's company builds one
([D-184](decision-ledger.md#d-184)), an open stargate pair's origin venue serves them, so a colony's goods are delivered there, and its founders, in no economy, live on its company's deliveries till its port is built and opens its market
([D-188](decision-ledger.md#d-188)).

### Seeing it

`Query::Snapshot` has the running clock (`running`), every region with deposits and its concession
(`deposits`), with its kind of world, so before anyone claims it, every extraction project (`extractions`) and every colony (`colonies`), to every player. The
console's `concession state|start|deliver|colony|supply` shows and queues them ([console](console.md)); the
activity log adds `concession-granted`, `concession-expired`, `concession-lost`, `concession-claimed`, the projects' and the colonies' lines
([saves](persistence.md#the-activity-log)).
The graphical client's `frontier` screen shows them and starts and equips an extraction project and a colony
([the graphical client](client.md#screens)).

Tested in `company` (`ConcessionTests.cpp`) and `host` (`JournalTests.cpp`, the running clock).

## Limits and open work

- A batch is paused by a strike and otherwise never stopped ([D-226](decision-ledger.md#d-226)). Nothing in the game
  takes away what it needs: a region's facilities, recipes and skills are only ever added to, a world opens only
  with the content that made it, and a ban lets what is under way finish. The selected settlement for cancellation
  (earned wages rounded up once, the rest of the reservation released) waits for a facility that can stop
  ([L50](kanban/01-to-do/economy/p8-ft-l50-recipe-production.md)).
- One employer and one household pool per region; work and residence in different regions have no
  rules yet. Population does not change but a company's colony's growth and a core world's settlers leaving
  ([a company's colony](#a-companys-colony)): no decline or other migration.
- `condition.initial` is loaded and validated, but no rule reads it; a region starts at its
  scenario's `health` and `happiness`.
- Money is fixed: only declared starting balances and each new company's `company.startingCredits`
  enter the world. Circulation is shown over the fixture's eight days (`fixture_prices`), not
  over months.
- What a company's own works use, a [port](companies.md)'s or an [extraction project](#extraction)'s equipment and a
  [colony](#a-companys-colony)'s goods, is taken at the venue's warehouse, not hauled down
  ([D-223](decision-ledger.md#d-223)).
- The shuttles' room does not count what projects are delivered, which waits its turn where a station is busy.
- Players can see a region's condition but not its shortages.
- Wages are the only base taxed; a sales or property tax would be a row of its own
  ([D-120](decision-ledger.md#d-120)). An AI governor's commitments are a reserve a head, not the
  projects and reliefs it plans.
- Wages are a share of the goods' base price whatever they fetch, the employer keeping the rest, and a region whose
  goods no one but its own people buys cannot live on them
  ([L91](kanban/03-done/economy/p1-ft-l91-a-poor-regions-income.md)).
- A region's debt is neither forgiven nor sold on, and its governor cannot refuse credit or repay early by hand
  ([credit](#credit)).
- A colony on a resource world cannot climb the ranks: its market prices none of their goods.

## Decisions

The economy's decisions are in [the decision ledger](decision-ledger.md#the-regional-economy). The
key ones: the haul between ground and warehouse ([D-220](decision-ledger.md#d-220),
[D-223](decision-ledger.md#d-223)); aggregate population, with rates per 1,000 people a day
([D-022](decision-ledger.md#d-022)); condition, severity, the work rate and the turn's order
([D-024](decision-ledger.md#d-024) to [D-027](decision-ledger.md#d-027)); the employer, its batches
and the households' buying ([D-092](decision-ledger.md#d-092)); drinking water at a credit a tote
([D-093](decision-ledger.md#d-093)); prices by need, pressure and optional goods
([D-102](decision-ledger.md#d-102)); the frontier's concessions and extraction
([D-160](decision-ledger.md#d-160)); and a company's colony, its growth and extraction's labour
([D-161](decision-ledger.md#d-161)). How the economy was built is recorded in
[W04](history/stage-4-trading-plan.md#delivered-w04-2026-11-20) and
[W19](history/stage-4-trading-plan.md#delivered-w19-2026-11-22).

## Source

| What | Where |
| --- | --- |
| The rules: `WorkRate`, `Severity`, `Updated`, `Withhold`, `Earned`, `Added` | `source/game/trade/include/manifest/trade/Economy.h`, `source/game/trade/src/Economy.cpp` |
| The system: production, payroll, sales, households, the AI governors' wage tax, fast-forward; `SetWageTax`; `Reliefs` | `source/game/trade/src/Trade.cpp` ("The regional economy"), `Trade.h` |
| [Credit](#credit): `OfferCredit`, `Borrow`, `RepayCredit`, `SettleCredit`; `Claimant`, `DebtCounted` | `source/game/trade/src/Credit.cpp`, `source/game/trade/include/manifest/trade/Credit.h`; `source/game/world/src/World.cpp` |
| State: `Region`, `Batch`, `Production`, `Unmet`, `Pantry`, `Borrowing` | `source/game/world/include/manifest/world/State.h` |
| Tuning records: `EconomyTuning`, `NeedDefinition`, `DemandBucket`, `ConditionTuning`, `ProductionTuning`, `RegionDefinition` | `source/game/content/include/manifest/content/Definitions.h` |
| Data | `data/tuning/balance.yaml`, `data/scenarios/trading.yaml`, `data/scenarios/governance.yaml` |
| Frontier concessions, extraction and colonies: `RegisterConcessions`, `GrantConcession`; `RunningTime` | `source/game/company/src/Concessions.cpp`, `source/game/host/src/RunningTime.cpp` |
| Tests | the `trade` suite (`EconomyTests.cpp`, 18 cases; `CreditTests.cpp`, 9); the `content` suite (the refusals); `fixture` (the goods ledger, saves and replays), `fixture_prices` and `fixture_climb` (a region's climb from its first rank to its last with no player, on the test overlay `source/test/overlays/climb`), and `fixture_power` (a region that outgrows its [power](#power), one that electrifies, one that builds a [chip fab](#industry), one whose way into the AI Age waits on its [compute](#compute), and one that ranks its [industry's skills](#industrys-skills)) (`source/test/FixtureTests.cpp`) |
