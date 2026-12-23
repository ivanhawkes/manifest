---
title: 'Cargo insurance'
description: 'Claims that pay for cargo lost to piracy'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-23'
    due: null
    dependencies: null
    references: null
---

Cargo insurance: policies whose claims pay for cargo lost to piracy.

<!--more-->

**Done when** an insured loss is claimed and paid.

## Must complete first

A cargo-loss mechanic. Settle premiums, cover and claims.

**Plan:** [Economy plan](../../../economy-and-development-plan.md#l23-cargo-insurance)

## Built (2026-12-23)

- **The loss** the task waited on: raiders, simple and with no combat, as the user chose ([D-195](../../../decision-ledger.md#d-195),
  [travel](../../../travel.md#raiders)). On in the trading scenario, off in governance.
- **The insurance:** `World::Insurance` on a ship, set to never, its next journey or always; the premium taken as the
  journey starts; a claim for nine tenths of a loss, paid from the insurer's own account.
- The travel screen shows each route's risk and premium, the setting, the last raid and the claim; the console's
  `insure` does the same.

**Exit criterion met:** the `travel` suite raids an insured ship, claims the loss and has it paid; pays an always-insured
ship's as it docks; leaves the rest owed by a broke insurer, through a save; and sends a company that cannot pay the
premium out uninsured.

The five pinned world hashes moved (`fixture`, `fixture_alone`, `fixture_governance`, `fixture_development` and
`company`'s save-and-replay case). With raids off and the new component and fields unregistered every old pin held.

**Corrected 2026-12-23:** a raid took totes without raising `Consumed`, so the goods ledger and the activity log's
goods missed them. It raises it now, the event moved to `World` for `travel` to reach.
