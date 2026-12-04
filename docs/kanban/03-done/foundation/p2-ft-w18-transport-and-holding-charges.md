---
title: 'Transport and holding charges'
description: 'Charged at their real values'
date: '2026-11-21'
author: Ivan Hawkes
params:
    completionDate: '2026-11-21'
    due: null
    dependencies: null
    references:
        - p2-ep-s4-the-network-and-stage-4-trading
---

Transport and holding charges at their real values.

<!--more-->

W10 charges them nominally (a 10-credit docking fee as a `Travel` starts, a 2-credit berth fee each
simulation hour docked, [D-097](../../../decision-ledger.md#d-097)) and its jobs attribute them to a
lot through `Policy::Charges`. Add the operator's command that sets a venue's fees and its arrears'
interest rate, refused above the usury limit, and an AI operator's rule for them
([D-098](../../../decision-ledger.md#d-098)); select the berth fee's amount and basis (it includes
connected life support, D-047), the docking fee's, arrears' consequences, and the cost of life
support used in transit, attributed the same way; storage fees (L16) and tolls (L10, L16) join that
attribution when they land. Prove an estimate and a floor with each charge, and a changed fee
charged from the next charge, not one paid. [D-100](../../../decision-ledger.md#d-100). **Done
2026-11-21**, [delivered](../../../history/stage-4-trading-plan.md#delivered-w18-2026-11-21).

**Must complete first:** W10

## Record

On pin `264a933`, with no engine edit, as the plan expected. A ship pays by its hull's pad class and
its occupants, a venue's fees are set by the principal directing its operator or by an AI operator's
daily occupancy rule, the life support a lot's ship draws in transit is charged to it at the
company's last prices, and a ship held 7 days for its arrears has its cargo sold at the live bids
([what it chose and its
evidence](../../../history/stage-4-trading-plan.md#delivered-w18-2026-11-21)). The gate moved to a
second checkout during it, with tidy in it, after a local gate without tidy let a finding through.
Seizure pays the arrears from the company's account, the proceeds when it was empty; a station's
balance cannot show the payment in a test, since it also takes the NPC traders' fill fees.
