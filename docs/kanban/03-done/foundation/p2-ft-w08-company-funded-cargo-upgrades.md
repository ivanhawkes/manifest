---
title: 'Company-funded cargo upgrades'
description: 'Retry-safe payment and capacity'
date: '2026-11-20'
author: Ivan Hawkes
params:
    completionDate: '2026-11-20'
    due: null
    dependencies: null
    references:
        - p2-ep-s4-the-network-and-stage-4-trading
---

Implement company-funded cargo upgrades without sharing regional/civilisation funds; prove
retry-safe payment/capacity changes.

<!--more-->

**Done 2026-11-20**, [delivered](../../../history/stage-4-trading-plan.md#delivered-w08-2026-11-20),
on the user's choices ([D-096](../../../decision-ledger.md#d-096)).

**Must complete first:** W03, A04

## Record

On pin `54fb871`, with no engine edit. `Upgrade` buys a tier of an offer, a new versioned
`Manifest.Offer` record, for a company's docked ship with the company's own credits, and records it
in the ship's saved `Systems`; the ship's hold is its hull's with each system's effect, computed as
the effects engine computes a hull's stats, which `Recompute` now shares
([what it chose and its
evidence](../../../history/stage-4-trading-plan.md#delivered-w08-2026-11-20)). The starter had
no slot for any system and the only cargo effect is sized for the long-haul trader; the user gave
the
starter the slot with the effect unchanged, a price only a completed trade reaches, docked purchase
with no payee, and the hull's mass authored ([D-096](../../../decision-ledger.md#d-096)). The
console's
`upgrade` was taken by the development sandbox's skill tree, so the command is `fit`.
