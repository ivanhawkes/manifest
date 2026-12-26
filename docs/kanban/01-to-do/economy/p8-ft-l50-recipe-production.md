---
title: 'Recipe production'
description: 'A batch cancelled pays and releases its wages'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references: null
---

Recipe production: what is left of it is a batch cancelled, paying the wages earned so far and releasing
the rest. An unlocked [recipe](../../../glossary.md#recipe) worked by an employer's batches from inputs landed in
its store is built ([recipes](../../../economy.md#recipes)).

<!--more-->

**Done when** a batch that can no longer be worked is cancelled, and pays and releases as selected: the wages
earned so far, rounded up once to whole credits and capped at the reservation, less what was already paid, and the
rest of the reservation back to the employer; with no credit paid twice or lost at no, part and full progress, and
over a save and a replay.

## Must complete first

Something that stops a batch. None exists (checked in the code, 2026-12-26):

- **Facilities** are only added, always operational (`Build` in `Procurement.cpp`). Nothing closes, wrecks or
  switches one off.
- **Knowledge** is only added: a recipe stays unlocked, and an unpaid rank stagnates but is never lost
  ([D-139](../../../decision-ledger.md#d-139)).
- **Market rows** come from the content, and a world opens only with the content that made it
  ([D-111](../../../decision-ledger.md#d-111)); as it grows it only gains rows.
- **A strike** pauses a batch, as D-029 has interruption do. **A ban** lets it finish
  ([D-214](../../../decision-ledger.md#d-214)). **An employer gone broke** has its wages reserved already. **A change of
  governor** or a failed colony leaves the employer and its batches as they were.

So the card waits for the first rule that can take a facility from a region, such as damage, sabotage or a governor
closing it. That rule settles which batches it cancels and which it pauses, and what becomes of a cancelled batch's
inputs: they are used up as it starts, so by today's ledger they are gone.

**Plan:** [Economy plan](../../../economy-and-development-plan.md#recipe-production-no-task-yet)

## Built, 2026-12-26

- **A shipped row.** In `governance` Glaukos East makes 2 t of bronze a day by `RecipeBronze` once its project is
  done, ten totes a batch in some five days, and Cassiopea wants it. No other region there works it.
- **Tin priced for the use.** With tin's demand left at 0.05 t a day the new use drew Cassiopea's tin away, and the
  development fixture's homeworld waited over 60 days for the one tote its project needs. At 0.2 t it gets it.
- **The content check** refuses a good that waits on itself, across recipes, projects, facilities and skills
  (`CheckSupply`). It does not ask whether a ship can reach the supplier.

## Decided

Best guesses, in [D-226](../../../decision-ledger.md#d-226): the employer owns a batch's inputs and what it makes, a
batch's time is its row's rate, its wages are `production.recipeWageShare`, and no way to close a facility is
invented for the sake of cancelling.

## Exit criterion so far

- Met: Glaukos East makes nothing of the copper and tin at its station until it knows the recipe, nor until they have
  come down; then ten totes of bronze, and no second batch for want of tin; saved, loaded and replayed alike
  (`fixture_governance`).
- Not met: a cancelled batch, for the reason above.

## In play

Three bots on `governance`, one seed, 180 days: the project done and bronze made with no player's help, 31 totes of it
hauled to Cassiopea, and 129,889 credits a company on day 90 against 54,339 without the row. Nothing uses bronze up,
as nothing there does copper, so trade in it ends around day 72 with both stations' shelves full. Glaukos East's
employer then holds 0.61 to 0.63 million credits, against 0.87 without, the rest having gone on tin and wages for bronze it
cannot sell; what does not sell is not made ([D-144](../../../decision-ledger.md#d-144)) stops it there. A use for
bronze is for the balance pass.
