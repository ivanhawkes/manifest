---
title: 'Provisioning and cargo'
description: 'Retry-safe provisioning and atomic cargo'
date: '2026-11-19'
author: Ivan Hawkes
params:
    completionDate: '2026-11-19'
    due: null
    dependencies: null
    references:
        - p2-ep-s3-stage-3-authority-and-commands
---

Implement retry-safe provisioning and atomic cargo load/unload using validated docked bootstrap
state, real account ownership and capacity checks.

<!--more-->

**Done 2026-11-19**, history.

**Must complete first:** A03

## Record

The user selected a new company's starting credits, 25,000
([D-077](../../../decision-ledger.md#d-077)). The
new `company` module registers three commands on A03's admission path
([what was settled](../../../history/stage-3-authority-plan.md#provisioning-a04)): the administrator
provisions a
player (principal, company and account, a `Polity` governing the first free home, the starter docked
at the region's home venue), and a player loads and unloads goods between their company's stock at
that venue and the ship's hold. Each checks everything before it writes: a second provisioning of
one principal is `AlreadyProvisioned`, and none mints; wrong venue, undocked, reserved stock,
capacity, nonfinite, nonpositive and another's ship write nothing. The volume conversion,
`Core::OccupiedVolume`, sits beside `ItemNode`; the content set records each home's venue by C09's
check. A load refuses broken stock or cargo (`company`, 6 cases; `world`, 7; `content`). No Jettison
gap: the docked bootstrap is Manifest's `Ship::dockedAt`, the engine's docking waiting for W05's
physics.

Evidence, on Lythir: `./scripts/ci.sh --werror --asan --tidy` passed 36 of 36 in `clang-debug`,
`clang-release` and `clang-asan`, 35 of 35 in `clang-notui`, and tidy clean.
