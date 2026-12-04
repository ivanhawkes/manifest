---
title: 'Stage 5 closed'
description: 'Restart, backup and relocation proved'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-11-25'
    due: null
    dependencies: null
    references:
        - p2-ep-s5-stage-5-recovery-and-distribution
---

Close Stage 5: consolidate fault/restart, backup, relocation, cross-build replay and final gate
evidence; record measured I/O, recovery and storage limits.

<!--more-->

**Done 2026-11-25**, [the
close](../../../history/stage-5-recovery-plan.md#stage-5-closed-r09-2026-11-25), on pin `dfb44d0`.

**Must complete first:** R05, R07, R08

## Record

[The close](../../../history/stage-5-recovery-plan.md#stage-5-closed-r09-2026-11-25), on pin
`dfb44d0`, whose one provision is `SimWorld::ComponentNames` and `ServiceNames`: a world named its
components only in its save's first bytes, and its services nowhere but inside the save, so the
inventory could not be pinned to them from outside.

What it found. A content manifest has no count of its types; it relies on the build that wrote it,
which a world shares by D-111, so `FirstDifference` reads `DefinitionTypes`' count, and a record is
named by its file (`item-copper`), not its ID. A manifest damaged in memory, as the identity test
makes one, does not read, and the refusal then stands on the fingerprints as before. No test held a
pruned sequence too old after a load; the `command` suite's pruning case now loads the world and
checks it. The trading scenario holds four players, its starter venue's life support having four
connections, so the larger worlds R04 guessed at could not be built and measured. The figures are
for zero, one and four players. A save is written on the server's thread, a snapshot holding it
about 60 ms; the user decided saves leave that thread in future (D-115).
