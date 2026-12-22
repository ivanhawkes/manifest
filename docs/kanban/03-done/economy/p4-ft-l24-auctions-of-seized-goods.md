---
title: 'Auctions of seized goods'
description: 'Unpaid storage, seized cargo and salvage'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-23'
    due: null
    dependencies:
        - p3-ft-l16-consignment-storage
    references: null
---

Auctions of goods left with unpaid storage fees, seized cargo and salvage.

<!--more-->

**Done when** seized goods are auctioned and the proceeds settled.

## Built (2026-12-23)

- **World.** `World::Auction` on its own entity, "Auction<n>" (`Kind::Auction`, issued): debtor, ship seized from, venue,
  item, totes, storage owed, bidder, bid, least next bid and last step, its bid in a `BondAccount` of its ID; a load
  refuses one broken, naming a company or venue the world does not hold, or whose account holds other than its bid.
- **Trade.** `Manifest.Trade.BidAuction` (see [trading: auctions](../../../trading.md#auctions)). `manifest.economy` puts a
  consignment's or a receipt's unpaid totes to auction as it takes the day's storage, and closes those due after the
  forward contracts. The activity log gets `seized`, `auction-bid` and `auction`.
- **Seizure.** `manifest.seizure` still sells a held ship's cargo into the live bids first, then puts what is still
  needed to auction (`Trade::AuctionSeized`), counting what auctions under way promise (`AuctionPledged`).
- **Seen and played.** `Query::Snapshot::auctions`, over the protocol; the console's `auction bid|list` and `observe`'s
  `auctions:`; the market screen's list, shown while there is one, each with a *Bid* at the least it takes, in the four
  languages.

## Decided (best guesses, for the user's review: [D-193](../../../decision-ledger.md#d-193))

- **Form:** open and ascending, one bid held at a time, from half the goods' base price, each bid a twentieth past the
  last, closing at the end of the third day after it began. No late-bid extension.
- **What is sold:** goods in unpaid storage, which used to go back to their owner free, and seized cargo the live bids do
  not take. The bids go first, as they settle the debt the same day.
- **Proceeds:** the debt first, the rest the debtor's, no listing fee. A debtor may bid for its own goods. With no bid
  they go back to it by receipt, and unpaid storage puts them to auction again.
- **Left out:** NPC bidders, so a player alone in a world has no rival; and salvage, since the world loses no cargo yet
  ([L23](../../01-to-do/economy/p4-ft-l23-cargo-insurance.md)).

## Exit criterion

Met: seized goods are auctioned and the proceeds settled. In `trade`, Bea's three totes in unpaid storage are bid for by
Ada and by Bea herself, each bid passed returned, and close to Ada, the venue paid its fee, Bea the rest, credits
conserved; unbid they go back by receipt and are seized again; a save keeps one, closes it the same, and refuses three
broken ones. In `policy`, a ship owing more than the bids take has just enough furs auctioned, no more the next day, and
the arrears are paid as it closes. `console` and `client_screens` seize, list and bid between two players, the screen in
every language; `remote` carries the view and `host` pins the inventory. Registering the component moved five pinned
world hashes (`fixture`, `fixture_alone`, `fixture_governance`, `fixture_development` and `company`'s save-and-replay
case), proved bytes alone: with the component unregistered every old pin held.

**Plan:** [Economy plan](../../../economy-and-development-plan.md#l24-auctions)
