---
title: 'The pin past J64 to J70'
description: 'Jettison c2dadc8 and its devenv'
date: '2026-11-29'
author: Ivan Hawkes
params:
    completionDate: '2026-11-29'
    due: null
    dependencies: null
    references: null
---

The engine pin moved past Jettison's J64, J56, J51, J65, J66, J67 and J70.

<!--more-->

**Done 2026-11-29**: the pin is Jettison `c2dadc8`, devenv's three files copied from it
(llvm-symbolizer added). `Sim::WorldService::Load` takes the save's time, `double simSeconds` (J69),
in `World::Identities`, `Command::Requests` and the command tests' `Forged`. Jettison's saves hold
no Jolt state (its `7e5b715`): every load makes the bodies again from their records, so a loaded
world keeps to the unsaved run, the same pairs touching, not to the bit (a lone body within a tenth
of a millimetre, crates pressed into a block millimetres off), and two loads of one save step alike.
The flight, gates and pulse-ship tests that loaded a save mid-run now check the unsaved run's
outcome (the same contacts and a ship 31 µm off it; the gate's holder, queue and toll; the cruise's
steps, fare and fuel) and a second load's bytes; the two contact tests that faked a save of another
Jolt lost the call, every load now taking that path. Seven pins moved by the physics save's layout
and its rebuild alone (fixture's two, fixture_alone, fixture_governance, fixture_development,
company and flight), proven by building the old pin's Manifest against Jettison `de530e8` with only
that change made to its `PhysicsWorld` save and load: every pin, and the three tests' failures, took
the new values. The [art standards](../../../art-standards.md) link the history's J64 to J67 and J70
rows, gain `base` in the roles table, and say a mesh's only colour set multiplies the base colour.
Met: all 69 Debug suites pass and check-env-parity.sh matches the pin; captured offscreen on
lavapipe, the client founds, opens the market and buys a tote. Manifest cooks no models yet, so no
model, library material or vertex colour of its own was there to check.
