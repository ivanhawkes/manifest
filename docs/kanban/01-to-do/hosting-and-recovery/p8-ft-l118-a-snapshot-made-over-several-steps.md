---
title: 'A snapshot made over several steps'
description: 'Making the save holds no step past its budget'
date: '2026-12-24'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references: null
---

Making the save holds no step past its budget.

<!--more-->

A server's flushes, snapshots and backups are written off the step's thread
([L40](../../03-done/hosting-and-recovery/p7-ft-l40-saves-off-the-steps-thread.md)), but making a snapshot's
save, `SimWorld::Save`, still holds the step that takes it, once an hour, for longer as the world grows. It reads the
whole registry as one step left it, so it cannot be spread over steps, or given to another thread, without a copy of
the state or the changes since tracked. That is Jettison's to provide: Manifest only calls it.

**Done when** no step of a server is held past a bound [L01](p8-ft-l01-hardening-capacity-and-a-soak.md) sets by
making a snapshot, and the snapshot is the same to the byte as one made in one step.

## Must complete first

A measurement on a quiet machine, with a world of the size L01 hosts: the status line's `snapshot` figure is now
this alone. Below the bound, there is nothing to do. Sixty bots' snapshot was 325 ms with its writes, on a busy
machine (2026-12-07); how much of it was the save was not measured.

**Plan:** [Persistence: limits](../../../persistence.md#limits-and-open-work)
