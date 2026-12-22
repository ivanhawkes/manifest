---
title: 'Forward contracts'
description: 'A promise to deliver at a price by a step'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-23'
    due: null
    dependencies:
        - p3-ft-l16-consignment-storage
    references: null
---

Forward contracts: a bilateral promise to deliver a quantity at a venue by a step, at a price.

<!--more-->

**Done when** a contract is delivered, and one defaulted on is settled by its collateral.

## Built (2026-12-23)

- **World.** `World::Forward` on its own entity, "Forward<n>" (`Kind::Forward`, issued): seller, buyer, venue, item,
  totes, price, margin and due step, its margins in a `BondAccount` of its ID; a load refuses one broken, between
  companies or at a venue the world does not hold, or whose account holds other than its margins.
- **Trade.** `Manifest.Trade.OfferForward`, `AcceptForward`, `WithdrawForward` and `DeliverForward` (see
  [trading: forward contracts](../../../trading.md#forward-contracts)); `manifest.economy` settles those due on each day's
  last step, after the storage fees. The activity log gets `forward` for a delivery and `forward-margin` for the margins.
- **Seen and played.** `Query::Snapshot::forwards` (those offered at the watched venue and the actor's), over the
  protocol; the console's `forward sell|buy|accept|withdraw|deliver|list` and `observe`'s `forward contracts:`; the market
  screen's form to offer one and its list to *Accept*, *Withdraw* or *Deliver*, in the four languages.

## Decided (best guesses, for the user's review: [D-192](../../../decision-ledger.md#d-192))

- **Collateral:** each side holds a fifth of the price (`market.forwardMarginBps`), the writer's from the offer. The
  seller need not hold the goods when it promises them, so a contract can be written on goods still to be bought.
- **Default:** whoever fails forfeits its margin to the other, and nothing more is owed: the seller by the due step, the
  buyer when the goods come and it cannot pay, the seller then keeping them.
- Delivery is one [warehouse receipt](p4-ft-l19-warehouse-receipts.md) for exactly the goods, any day up to the due
  step, each side paying the listing fee as on a receipt's sale. It passes even over the buyer's storage share, or a
  buyer could fill its share and take the seller's margin.
- Due 1 to 30 days ahead, on a day's last step. A company is a side of at most `procurement.maxOpenTenders` contracts,
  which bounds a save. A side cannot be sold on: that is [L17](../../01-to-do/economy/p5-ft-l17-options-and-futures.md)'s.

## Exit criterion

Met: a contract is delivered, and one defaulted on is settled by its collateral. In `trade`, Bea sells Ada three totes
forward without holding them, then delivers a receipt for them, credits conserved and both margins returned; a seller
who does not deliver and a buyer a credit short each lose theirs to the other; an offer lapses or is withdrawn with its
margin back; each bound is refused with nothing written; a save keeps one, goes on to the same default, and refuses
three broken ones. `console` plays a delivery between two players, `client_screens` offers, withdraws, accepts and
delivers from the market screen, its price shown in every language, `remote` carries the view and `host` pins the
inventory. Registering the component moved five pinned world hashes (`fixture`, `fixture_alone`,
`fixture_governance`, `fixture_development` and `company`'s save-and-replay case), proved bytes alone: with the
component unregistered every old pin held.

**Plan:** [Economy plan](../../../economy-and-development-plan.md#l21-forward-contracts)
