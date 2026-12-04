---
title: 'Admission and the request ledger'
description: 'Fixed-step order and command results'
date: '2026-11-19'
author: Ivan Hawkes
params:
    completionDate: '2026-11-19'
    due: null
    dependencies: null
    references:
        - p2-ep-s3-stage-3-authority-and-commands
---

Add trusted admission, fixed-step ordering, bounded retry/history state and structured command
results.

<!--more-->

**Done 2026-11-19**, history.

**Must complete first:** A02

## Record

The new `command` module is the one way a request reaches the hosted world ([what was
settled](../../../history/stage-3-authority-plan.md#admission-a03)). Admission checks the actor, the
command, its version and payload and the sequence before it assigns a global order and queues the
envelope on the world; a refusal consumes no sequence. Requests run at the next step in admission
order, the second of two conflicting ones seeing the first's effects. Identical retries answer from
the pending or completed record, a reused sequence with another payload is a conflict, and a pruned
one is too old, never run again. Save and load keep the pending work, progress and results, and a
replay of the recorded envelopes rebuilds the world and the ledger to the same hash without
admission (`command`, 9 cases). No command is registered yet; A04 adds provisioning and cargo. No
Jettison gap: the engine's queue is saved and its applied commands are recorded with their step.
