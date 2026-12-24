---
title: 'Regional debt and banking'
description: 'Households and treasuries borrow and lend'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references: null
---

Regional debt and the merchant and banking classes: a region's households and treasury buying
essentials on credit when their funds fall short, the debt compounding daily at the creditor's rate
up to the usury limit; lenders, players' and NPCs'; and what a creditor's debt gives it over a
region, and what default does.

<!--more-->

**Done when** a region is fed through a shortage on credit, and another spirals into debt it cannot
pay.

## Built (2026-12-24)

- **World.** `World::Borrowing` on a region: up to 16 `CreditLine`s (company, limit, rate, owed, the step its debt began,
  the most owed in its period, in default) and the part of a credit of tax carried. A load refuses broken lines and ones of
  companies the world does not hold.
- **Trade** (`Credit.cpp`). `Manifest.Trade.OfferCredit`; a household need its people cannot pay for draws on the lines;
  each payroll repays them from the wage tax; `manifest.economy` charges interest and judges the debts on each day's last
  step. The activity log gets `region-credit`, `region-repaid` and `region-default`.
- **Procurement.** A relief tender the treasury cannot fund is called on credit; a project's tenders spend only what it holds
  past its debts.
- **Company.** A purchase counts what the region owes the buyer in default. The largest creditor's claim on a concession: at
  its grant, and at each day's end from the governor's own company (`concession-lost`, `concession-claimed`), whose
  extraction then stands still at no cost until the term ends.
- **Policy.** In a scenario with `lending`, the trading one, each NPC company keeps one region a tenth of what it holds.
- **Seen and played.** `RegionView::credit`, over the protocol; the console's `credit` and `observe`; the regions screen's
  lines and its form to offer and withdraw, in the four languages.

How it works: [economy: credit](../../../economy.md#credit).

## Decided ([D-204](../../../decision-ledger.md#d-204))

- **The user's, 2026-12-24.** A debt is repaid from the region's tax ahead of public works, never ahead of food and water;
  past a threshold its largest creditor has first claim on the region's concessions, an existing one included where the
  player who holds it governs the region; in default a fixed share of the tax repays and new credit stops; an AI-run region's
  buyer counts the debt towards the price; a region a player governs is never taken.
- **When a debt defaults.** No smaller after 30 days than at its highest day's end within them. Measured against what it was
  as the period began, a debt that begins with a single tote's loan would always default at its first month's end, even one
  that had been shrinking for weeks.
- **A late lender claims no grant:** only a debt begun before the port was started, so no one lends to take a port's
  concession from its builder on its last day.
- **Not built:** refusing, forgiving or selling on a debt, a governor's repayment by hand, and the seller's own credit. Only
  a payroll's wage tax is shared, not extraction's.
- **Best guesses, for the user's review** (`balance.yaml`, `credit`): 25% and 50% of the tax, 30 days, 5 credits a head for
  the claim, a tenth of an NPC's credits at the arrears' rate; and 16 lines a region.

## Exit criterion

Met, in `trade`'s `CreditTests.cpp`: a region whose households have nothing is fed through a shortage on Ada's credit and
repays it, and one that spirals is in default at its first month's end, lent no more and repaying half its tax. There too:
credits conserved throughout, nothing repaid while people are short, a shrinking debt never in default, a stepped world and a
fast-forwarded one alike to the bit, and a save mid-debt carrying on alike. `company` has the claims, no third party's
concession taken, and the purchase, a player's region refused; `procurement` the relief on credit and the works held back;
`policy` the NPC lenders; `query`, `remote`, `console` and `client_screens` what is seen. Registering the component moved
five pinned world hashes (`fixture`, `fixture_alone`, `fixture_governance`, `fixture_development` and `company`'s
save-and-replay case), proved bytes alone: with it unregistered every old pin held.

Not checked: how lending changes a long run. No shipped scenario authors NPC traders, so only a deleted player's company
lends by itself.

**Plan:** [Economy
plan](../../../economy-and-development-plan.md#l30-regional-debt-and-the-merchant-and-banking-classes),
[D-099](../../../decision-ledger.md#d-099)
