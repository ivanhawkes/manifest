---
title: 'The hosted book'
description: 'Orders settled on owner and venue accounts'
date: '2026-11-20'
author: Ivan Hawkes
params:
    completionDate: '2026-11-20'
    due: null
    dependencies: null
    references:
        - p2-ep-s4-the-network-and-stage-4-trading
---

Adapt marketplace reservations, matching, partial settlement, cancellation, expiry and fees to
owner/venue accounts with checked atomic writes.

<!--more-->

**Done 2026-11-20**, [delivered](../../../history/stage-4-trading-plan.md#delivered-w03-2026-11-20),
goods in totes ([D-087](../../../decision-ledger.md#d-087)).

**Must complete first:** W02

## Record

On pin `65846bb`, with no engine edit; the dock-before-lanes edge W05 needs is in Jettison's
`feature-base` (`bc5dc1a`), not yet pinned. A new `trade` module holds orders on their own entities,
reserving a seller's totes in their holding and a buyer's credits in escrow, matched at once on
placement and settled in one planned write, with a day's expiry and a broker at each venue quoting
around the development model's native price each turn ([what it chose and its
evidence](../../../history/stage-4-trading-plan.md#delivered-w03-2026-11-20)).

Mid-task the user asked to plan for eighth-size IBCs, 500 mm a side, so traders buy expensive goods
in smaller amounts, and then to name them: they are totes
([D-087](../../../decision-ledger.md#d-087)), for every good, and every count of goods is now in
totes, Stage 3's holdings, holds and limits included, since no save is durable before Stage 5; at
the user's word content authors a hull's `CargoVolume` and a venue's `stock` in totes as well, the
cargo-hold upgrade adding 2,400 a tier. Every quantity the code, the data and the current plans gave
in IBCs is now in totes; the IBC remains only as the cubic metre container the item fields are
defined against, and in the records of D-078 and D-083, which D-087 supersedes. The governance
fixture's stocks are restated from item units to totes. The `company` suite's pinned hash moved, the
world now holding brokers, venue accounts and the order and broker components. Left: the trade views
and console commands (W07, W15).
