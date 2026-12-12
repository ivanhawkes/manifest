---
title: 'Freight in the console and screens'
description: 'Freight seen and posted in query and the client'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references: null
---

Freight contracts ([L18](../../03-done/economy/p3-ft-l18-freight-contracts.md)) seen and played by players: the
open ones at a venue in the query snapshot, console verbs and an owner's screen.

<!--more-->

**Done when** a player posts a load, bids to carry one, collects and delivers it from the console and the
client, and sees each contract's state.

## What remains

`Manifest.Freight.*` (`Post`, `Cancel`, `Bid`, `Withdraw`, `Collect`, `Deliver`, `Abandon`) have no console verb, no
`Query` view of the contracts at a venue and a company's own, and no client screen, so a player cannot yet learn a
contract's ID or see its state. NPC carriers do not bid on freight either; a standing policy that carries it is the
place for that (policy scripts, [L39](../../01-to-do/players-tools/p6-ft-l39-policy-scripts-in-wasm.md)).

**Plan:** [Economy plan](../../../economy-and-development-plan.md#l18-freight-contracts),
[D-173](../../../decision-ledger.md#d-173)
