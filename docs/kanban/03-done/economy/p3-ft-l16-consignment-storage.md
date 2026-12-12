---
title: 'Consignment storage'
description: 'Goods listed in a market''s warehouse'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-12'
    due: null
    dependencies: null
    references: null
---

Consignment storage at a market's warehouse: goods unloaded and listed under their owner's title
until bought or withdrawn, within the market's and the ship's space caps, at a storage fee by the
space taken.

<!--more-->

**Done when** goods are consigned, sold where they lie and charged their fee.

## Built (2026-12-12)

`Manifest.Trade.Consign` (`trade`) lists goods a company holds at a venue's warehouse as a sell order marked
`World::Order::consigned`, with no expiry, through `Place`'s own checks and matching. It is refused
`CapacityExceeded`, whole, past `market.consignmentMarketTotes` listed in a market or
`market.consignmentCompanyTotes` of one company's. `Cancel` withdraws it, the totes back as available to load; a
buyer's fill transfers title. On each day's last step the economy system takes
`market.consignmentFeePerToteDay` for each tote still listed from its owner's account to the venue's, and
withdraws the listing of an owner who cannot pay (`Storage`). The tuning validates (fee not below 0, company share
within the market's, market within a warehouse); a save refuses a consignment that is not a company's sell with
no expiry. The console verb, a client screen and the warehouse owner's own fee are left.

## Decided (best guesses, for the user's review: [D-171](../../../decision-ledger.md#d-171))

- A listing is of goods already in the warehouse (a ship's go in by `Unload`), which keeps the code in one
  path with `Place`; repricing is cancel and list again.
- 20 credits a tote a day, the same at every market, taken on the day's last step; unpaid, the listing is
  withdrawn, not the goods, with no arrears (an auction is [L24](../../01-to-do/economy/p4-ft-l24-auctions-of-seized-goods.md)).
- 2,000 totes a market, 200 a company at one market, uniform tuning, counted apart from brokers' and
  facilities' stock; the "ship's cap" is the company share, a ship's hold bounding what it unloads.
- Withdrawing and loading cost nothing.

## Exit criterion

Met: goods are consigned, sold where they lie and charged their fee, proved in the `trade` suite (consigned
with no expiry across a day, sold to a buyer at the listed price, the fee charged each day for the totes left,
the caps refusing whole and freeing, an unpaid listing withdrawn, a save keeping one and refusing a bad one)
and the `host` suite (the tuning's validation). Adding a byte to every saved order moved four pinned world
hashes (`fixture`, `fixture_alone`, `fixture_governance`, `fixture_development`), proved to be that byte alone:
with the field left unsaved every old pin held.

**Plan:** [Economy plan](../../../economy-and-development-plan.md#l16-consignment-storage),
[D-072](../../../decision-ledger.md#d-072)
