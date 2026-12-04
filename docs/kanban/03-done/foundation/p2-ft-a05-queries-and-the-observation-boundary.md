---
title: 'Queries and the observation boundary'
description: 'Actor-filtered queries and snapshots'
date: '2026-11-19'
author: Ivan Hawkes
params:
    completionDate: '2026-11-19'
    due: null
    dependencies: null
    references:
        - p2-ep-s3-stage-3-authority-and-commands
---

Add immutable actor-filtered queries and result snapshots; define the observation boundary before
exposing market views.

<!--more-->

**Done 2026-11-19**, history.

**Must complete first:** A04

## Record

The new `query` module copies what an actor may see into a value snapshot at the completed step
([what was settled](../../../history/stage-3-authority-plan.md#queries-a05)): a player's own
company, its credits,
stock, ships and cargo, sorted by ID; every company for the administrator; nothing of a market or
another company. Observing changes no state, and a snapshot is unchanged by later steps (`query`,
2 cases). The company tests still read the registry for their checks. No Jettison gap: a const
`SimWorld` gives the registry and the clock's step.

Evidence, on Lythir: `./scripts/ci.sh --werror --asan --tidy` passed 37 of 37 in `clang-debug`,
`clang-release` and `clang-asan`, 36 of 36 in `clang-notui`, and tidy clean.
