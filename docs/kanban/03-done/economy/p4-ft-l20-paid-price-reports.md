---
title: 'Paid price reports'
description: 'Fresher market information, for a price'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
    due: null
    dependencies: null
    references: null
---

Paid price reports: fresher market information sold over a player's stale observations.

<!--more-->

**Done when** a bought report replaces a stale one, at its price.

**Built.** `Manifest.Trade.BuyReport` ([D-182](../../../decision-ledger.md#d-182),
[bought reports](../../../trading.md#market-observations)): a company pays a venue `market.reportPrice` for its market as a
docked ship reads it, kept until the published reports catch up. The console's `report`, and the market screen's
*Read* and *Buy the report*, which list another market's goods, in the four languages.

**Decided** (best guesses, for the user's review). The venue sells its own report, live when bought, for 500 credits;
NPCs and standing policies buy none, though a policy reads what its player bought.

**Met.** The `trade` suite buys a report in place of a stale one, at its price paid to the venue, and reads the published
one again once it is as new; `world`, `query`, `remote`, `console`, `client_model` and `client_screens` cover the rest.

## What remains

A report of one good, for less; NPCs buying them.

**Plan:** [Economy plan](../../../economy-and-development-plan.md#l20-paid-price-reports)
