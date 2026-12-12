---
title: 'Freight contracts'
description: 'Cargo posted, and ship owners bid to carry it'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
    due: null
    dependencies: null
    references: null
---

Freight contracts: a trader posts cargo to carry between venues, and ship owners bid to carry it.

<!--more-->

**Done when** a posted load is carried by the winning bidder and paid on delivery.

## Built (2026-12-13)

`Manifest.Freight.Post`, `Cancel`, `Bid`, `Withdraw`, `Collect`, `Deliver` and `Abandon` (`procurement`,
`Freight.h`) and the `manifest.freight` system carry a company's goods from one venue's warehouse to another on a
tender's lifecycle with the shipper in the region's place: a `World::Freight` (`Kind::Freight`) with its fee in a
`TenderAccount` and its carrier's bond in a `BondAccount`, the tender's states, award reasons and `World::Bid`.
The goods take the ship's hold (`World::Chartered`, counted by `Load`, a policy's loading and a refit) and are never
in its `Cargo`. A save checks a contract's accounts, ship and bids. Console verbs, a query and a client screen are
[L92](../../01-to-do/economy/p4-ft-l92-freight-in-the-console-and-screens.md).

## Decided (best guesses, for the user's review: [D-173](../../../decision-ledger.md#d-173))

- Posting and bidding are a tender's: the shipper's goods and most fee are taken at the post, the lowest sealed fee
  wins, a bidder who cannot fund the bond is passed over, and the tender tuning's bounds, open limit and bid limit
  apply (no new number).
- The carrier needs the bond, not the goods' price: carriers without capital find work, the shipper's risk is its
  time and the bond's share.
- The goods keep their shipper in carriage; one ship carries a contract, collecting in trips as its hold allows.
- A late or abandoned contract forfeits the bond's share of what was undelivered to the shipper, returns the
  rest of the fee and every undelivered tote to the origin (what its warehouse has no room for is lost).

## Exit criterion

Met: a posted load is carried by the winning bidder and paid on delivery, proved in the `procurement` suite (the
lowest bid wins and locks its bond, only its ships collect, delivery into the shipper's warehouse pays the fee and
returns the bond; trips by hold room; a default at the delivery close and an abandon each returning goods, fee and
the bond's shares; no bid, unfunded bonds, cancel, refusals and saves). The new component moved the five
pinned world hashes of `fixture`, `fixture_alone`, `fixture_governance`, `fixture_development` and `company`
(and the `host` component list and the `travel` system order), proved to be its registration alone: with
`World::Freight` left unregistered every old pin held, the system and the new kind changing none.

**Plan:** [Economy plan](../../../economy-and-development-plan.md#l18-freight-contracts),
[D-074](../../../decision-ledger.md#d-074), [D-173](../../../decision-ledger.md#d-173)
