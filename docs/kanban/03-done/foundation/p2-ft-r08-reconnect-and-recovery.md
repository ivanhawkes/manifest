---
title: 'Reconnect and recovery'
description: 'Zero-client recovery; clients reconnect'
date: '2026-11-24'
author: Ivan Hawkes
params:
    completionDate: '2026-11-24'
    due: null
    dependencies: null
    references:
        - p2-ep-s5-stage-5-recovery-and-distribution
---

Prove persistent multi-client reconnect/retry and zero-client recovery across trading, region
control, projects, observations and automation.

<!--more-->

**Done 2026-11-24**,
[delivered](../../../history/stage-5-recovery-plan.md#reconnect-and-recovery-r08-2026-11-24), on pin
`e9498c1` with no engine edit.

**Must complete first:** R04, N03, W14

## Record

[Reconnect and
recovery](../../../history/stage-5-recovery-plan.md#reconnect-and-recovery-r08-2026-11-24), on pin
`e9498c1` with no engine edit and no change outside the tests. The `remote` suite's `Served` now
serves a world through its journal when asked, crashing as it serves again, and the development
fixture steps through one.

What it found. Several sessions of one actor that retry after a restart must do so in her order: the
later sequence first is a `SequenceGap`, which consumes nothing, so the earlier then the later both
run. A `Completed` heard after the last flush is lost with the crash, and the welcome shows it, its
sequence at or below the one heard. `Served::Await` matched a reply by sequence alone, from any
client, which two actors' equal sequences confused; each client's replies are now kept apart. The
fixture's `ForwardTo` passed the journal by, so it now steps through one when given, as `Step` did.
A clean stop writes a snapshot that holds what a test set outside any request, which is how the
fixture's funds reach a recovery.
