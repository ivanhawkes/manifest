---
title: 'Policy scripts in Wasm'
description: 'A script ranks a policy''s trades'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references: null
---

Policy scripts in Wasm: a script ranks a standing policy's trade candidates by bounded facts through
one input, `manifest.trade.score`; native code enumerates the candidates, validates the choice and
settles it.

<!--more-->

Scripts gain no balances, registries or settlement ([D-004](../../../decision-ledger.md#d-004)).
**Done when** a script's score picks a trade, a trap or a bad score falls back to zero, ties are
deterministic, and a policy with no script runs natively.

## Must complete first

Settle the fact names and their normalisation. A script that reads the world waits on Jettison's
[J04](../../../../../jettison/docs/kanban/03-done/network-and-scripts/p2-ft-j04-scripts-for-mods-and-trees.md).

**Plan:** [Policy scripts plan](../../../policy-scripts-plan.md)
