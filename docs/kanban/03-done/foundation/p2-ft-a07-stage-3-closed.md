---
title: 'Stage 3 closed'
description: 'Authority, conservation and replay proved'
date: '2026-11-19'
author: Ivan Hawkes
params:
    completionDate: '2026-11-19'
    due: null
    dependencies: null
    references:
        - p2-ep-s3-stage-3-authority-and-commands
---

Close Stage 3: prove authorisation, conservation, rejection atomicity, sequencing/retries and
in-memory save/replay with TUI disabled; hand over full order/travel/upgrade contracts.

<!--more-->

**Done 2026-11-19**,
[delivered](../../../history/stage-3-authority-plan.md#delivered-a07-2026-11-19).

**Must complete first:** A06

## Record

**Stage 3 is closed**
([delivered](../../../history/stage-3-authority-plan.md#delivered-a07-2026-11-19)), each of its
checks held by a gated test. The company tests check what a player sees through `Query::Observe`,
reading the registry only for the principal, the polity and region and the identity counters. Four
cases are new: requests in one step run in admission order (two loads for one holding, two
provisionings for the one home left); a retried provisioning and load run once, and order, travel
and
upgrade commands are refused as unsupported until Stage 4 registers them; two regions of one planet
keep their own accounts; and a save with a request pending and a replay from the start reach the
hosted world's hash, views and outcomes, pinned to one hash in every gate build (`company`, 8
cases).
Stage 4 is handed its order, travel and upgrade contracts. No Jettison gap: Stage 3 built on pin
`30ea3f3` throughout.

Evidence, on Lythir: `./scripts/ci.sh --werror --asan --tidy` at 24 workers passed 37 of 37 in
`clang-debug`, `clang-release`, `clang-asan` and `clang-notui`, the pinned hash holding in each, and
tidy clean.
