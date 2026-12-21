---
title: 'Warehouse receipts'
description: 'A tradable title to consigned goods'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-22'
    due: null
    dependencies:
        - p3-ft-l16-consignment-storage
    references: null
---

Warehouse receipts: consigned goods carry a tradable title, sold where they lie and collected later.

<!--more-->

**Done when** a receipt changes hands and its new holder collects the goods.

## Built (2026-12-22)

- **World.** `World::Warrant` on its own entity, "Warrant<n>" (`Kind::Warrant`, issued): holder, venue, item, totes and
  asking price, in the state inventory; a load refuses one broken, or held by a company or at a venue the world does not
  hold.
- **Trade.** `Manifest.Trade.IssueWarrant`, `OfferWarrant`, `BuyWarrant` and `CollectWarrant` (see
  [trading: warehouse receipts](../../../trading.md#warehouse-receipts)); the consignment caps count receipts' totes;
  `manifest.economy` charges their storage on each day's last step after the listings', a holder who cannot pay having
  them collected. A sale logs `receipt` for both sides, a day's fee `storage`.
- **Seen and played.** `Query::Snapshot::warrants` (those offered at the watched venue and the actor's), over the
  protocol; the console's `receipt issue|offer|buy|collect|list` and `observe`'s `receipts:`; the market screen's
  *Receipt* for a good held, and its receipts, the company's to *Offer* at the goods' value at the ask, *Withdraw* or
  *Collect*, another's to *Buy*, in the four languages.

## Decided (best guesses, for the user's review: [D-191](../../../decision-ledger.md#d-191))

- A receipt is a consignment's other form: its totes pay `market.consignmentFeePerToteDay` and count in both of its
  caps, so no new number. Whoever holds it on a day's last step pays that day; one who cannot has the goods collected
  into its holding, nothing owed (an auction is L24's).
- It is sold whole, at a price its holder names in whole credits, to any other company that quotes its totes and
  price as they stand; each side pays the listing fee on the price to the venue, as on the book. Not split, not on the
  order book: an identified lot L21 can deliver, L22 hold as collateral and L24 sell.
- Its holder collects it into its holding there, needing no ship, whole or in part; a licensed item gets none, as only
  its venue sells it.
- The code calls it `Warrant`, as a request's reply is already its `Receipt`; players read "warehouse receipt".

## Exit criterion

Met: a receipt changes hands and its new holder collects the goods. In `trade`, Bea issues a receipt for three totes,
offers it and Ada buys it at its price, each side paying the fee, credits conserved, then collects it in two parts;
receipts count in the caps, are charged daily and collected for a holder who cannot pay; a save keeps one and refuses a
broken one. `console` plays the same between two players, `client_model` issues, offers, withdraws and collects one,
`client_screens` buys another player's and collects it, its price shown in every language, `remote` carries the view,
and `host` pins the inventory. Registering the component moved five pinned world hashes (`fixture`, `fixture_alone`,
`fixture_governance`, `fixture_development` and `company`'s save-and-replay case), proved bytes alone: with the
component unregistered every old pin held.

**Plan:** [Economy plan](../../../economy-and-development-plan.md#l19-warehouse-receipts)
