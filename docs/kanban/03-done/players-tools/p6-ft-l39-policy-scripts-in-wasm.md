---
title: 'Policy scripts in Wasm'
description: 'A script ranks a policy''s trades'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-25'
    due: null
    dependencies: null
    references: null
---

Policy scripts in Wasm: a script ranks a standing policy's trade candidates by bounded facts through
one input, `manifest.trade.score`; native code enumerates the candidates, validates the choice and
settles it.

<!--more-->

## Built (2026-12-25)

**Done:** a script's score picks a policy's trade; a trap, a bad score or fuel run out counts as 0; ties go one way; and a policy
with no script runs natively as it did, every pinned hash the same but for the saved field's bytes.

- **Choosing** (`ChooseByScript` in `Policy.cpp`): the trades the job would draw one from are scored instead, and the best is made
  by the job as any other.
- **`Policy::TradeScripts`:** the content's scripts loaded in a script host of their own, told seven facts of a trade, whole
  numbers from 0 to 10,000, and answering in the same range.
- **Content:** `defs/policy-scripts/<name>.yaml` in a mod (`Content::ReadPolicyScripts`), a broken one refused at the start and by
  `manifest-validate`; definition and module in the content identity.
- **On a policy:** `World::Policy::script`, set by `Manifest.Policy.Set` and refused for a name the content has not; the blockage
  `ScriptFailed`.
- **The console:** `policy`'s last operand, seen in `observe`, and the content's scripts listed by `host`. **The client:** a row on the
  autopilot screen, there only when the content has a script, and what holds a ship whose script failed, in four languages.
- **The example,** `mods/steady`, in Rust; the suite's scripts, `source/game/policy/tests/scripts/ranks.c`, in C.

**Settled,** as [D-219](../../../decision-ledger.md#d-219), each a best guess:

- Whole numbers rather than the plan's fractions of 1, so that a rounding nobody sees decides nothing.
- Only the trades of the job's own draw are offered, not every one above the target: a script can then do no better than always take
  the best of them, which keeps a policy worse than its player, and the job has weighed them already. At most 32, to bound a step's work.
- Of equal scores the trade making the most an hour wins, rather than the plan's scenario order, which says nothing to a player.
- A definition directory apart from the engine's `defs/scripts`, since a script host lets one script alone answer an input and a ship's
  owner is to choose among several.
- The choice is a loop, not the engine's `Ai::Choose` as planned: one input and a highest score need no decision definition.
- A broken script stops the start, as any broken content of Manifest's does, rather than being left out as an engine script is.

**Evidence:** `policy` (`TradeScriptsTests.cpp`: the choice, the target, ties, seven ways to fail, a script that never ends among them,
every fact in range, one history on 1, 3 and 7 workers and over a save between two rankings, refusals, the identity), `content`,
`console`, `client_model`, `client_screens` and `client_strings`. Two pinned
hashes, `fixture_alone`'s and `fixture_development`'s, moved for the bytes of `Policy::script` and the command's field alone: with both
unregistered every fixture's old pin held.

**Open:** how much a script earns against the job's own choice and against a player was not measured
([L76](p1-ft-l76-auto-trading-worse-than-a-player.md)'s runs are how). Later hooks are in the
[policy scripts plan](../../../policy-scripts-plan.md).

## The task

Scripts gain no balances, registries or settlement ([D-004](../../../decision-ledger.md#d-004)).
**Done when** a script's score picks a trade, a trap or a bad score falls back to zero, ties are
deterministic, and a policy with no script runs natively.

## Must complete first

Settle the fact names and their normalisation. A script that reads the world waits on Jettison's
[J04](../../../../../jettison/docs/kanban/03-done/network-and-scripts/p2-ft-j04-scripts-for-mods-and-trees.md).

**Plan:** [Policy scripts plan](../../../policy-scripts-plan.md)
