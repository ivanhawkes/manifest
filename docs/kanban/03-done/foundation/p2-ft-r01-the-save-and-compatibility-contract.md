---
title: 'The save and compatibility contract'
description: 'The versioned save and its inventory'
date: '2026-11-24'
author: Ivan Hawkes
params:
    completionDate: '2026-11-24'
    due: null
    dependencies: null
    references:
        - p2-ep-s5-stage-5-recovery-and-distribution
---

Define the final versioned Manifest save/compatibility section and exact content/state inventory;
cover request outcomes, observations, regional rights, cadence and all active jobs.

<!--more-->

**Done 2026-11-24**, [the
contract](../../../history/stage-5-recovery-plan.md#save-and-compatibility-contract-r01-2026-11-24),
[D-111](../../../decision-ledger.md#d-111).

**Must complete first:** W14

## Record

A planning task, no code and no engine edit: [the
contract](../../../history/stage-5-recovery-plan.md#save-and-compatibility-contract-r01-2026-11-24)
defines the `Manifest.Save` section, exact compatibility
([D-111](../../../decision-ledger.md#d-111)) and the inventory. The inventory was taken from a
hosted trading world's own save, whose first bytes name its storages: 50 components, 32 of them
Manifest's, and 3 services, 461,719 bytes at step 0. Three things the plans had assumed were not so.
No load compares content: Stage 4's handoff said a save was refused by its fingerprint, and only the
fixtures' own tests compare manifests. The world's save does not hold its step's length, so a save
made at 1/60 s loads into a world stepping at any other. And the executable knows neither its own
revision nor the SDK's. A hosted session refuses a writable mount, so a snapshot is written through
`Core::WriteFileDurably`, not the VFS's user mount, which is R02's to prove.
