---
title: 'Colony claims that lapse'
description: 'A claim held by a deposit and a deadline, saved'
date: '2026-12-21'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies:
        - p3-ft-l90-terraforming-and-a-colonys-market
    references: null
---

A colony's claim on a frontier world costs nothing and never lapses, so one company could claim every generated world
and hold the frontier without paying to settle it; and a colony that waits or fails has no state a save keeps for it.
The [planetary plan](../../../planetary-development-plan.md#l13-settlement-and-terraforming)'s "saved claim races and
waiting states", moved to [L90](../../03-done/corporate-power/p3-ft-l90-terraforming-and-a-colonys-market.md) and left
by it. Asked for by the user on 2026-12-21.

<!--more-->

**Done when** a claim on a frontier world holds a deposit and lapses unfounded at a deadline, a rival may then claim
it, a company may give up its claim, and a colony that goes too long without its needs fails in a state that is saved,
logged and shown; each through replay and a save and load mid-way.

## What exists

- **The race is settled already:** `StartColony` (`company`, `Concessions.cpp`, `ColonyStarted`) refuses a region
  that already has a colony with `AlreadyQueued`, and commands in a step run in their order, so of two claims in one step
  the first wins, the same in every replay. No test says so.
- **A claim is free and has no end:** a started colony is `ColonyPhase::Gathering` until its goods are delivered, then
  `Founded`; there is no deposit, deadline or abandoning. The plan's warning (2026-11-15) is this case: a cheap
  reservation renewed for ever lets an incumbent hold the whole expansion pool without paying for it.
- **Ports have the shape to reuse:** a port site's construction holds credits, ends at `deadlineSteps`, and is closed
  unbuilt by `AbandonPort` or its deadline, the credits less a charge returned (`Ports.cpp`, L86).
- **Failing is not modelled:** a founded colony short of a need counts short intervals (its household `Pantry`) and does
  not grow; nothing happens however long it goes short.

## Plan

- **A claim with a deposit and a deadline**, as a port site's construction has: the claim pays a deposit, held; founding
  returns it, a lapse or an abandoning returns it less a charge. The deadline counts steps as ports' does, not the
  concession's running clock ([D-160](../../../decision-ledger.md#d-160)), which is for exclusivity after a port is built.
- **`AbandonColony`**, by the claim's company, before founding; a lapse or an abandoning frees the region, logged as
  activities as ports' are.
- **A failing colony:** past a number of short days in a row its people leave or die off and it ends as a phase of its
  own (`ColonyPhase` gains it). Its world goes free (the user's, 2026-12-21): its puppet government is dissolved, its
  region ungoverned and empty again, so any company may claim it as a fresh frontier world.
- **Shown:** the client's `frontier` screen and the console's `concession state` show a claim's deposit and deadline and
  a colony's short days.
- **Tests:** two claims in one step (the first wins, every replay); a lapse at the deadline and a rival's claim after it;
  an abandoning's refund; a failing colony; a save and load with a claim gathering and with a colony failing, the
  hashes the same as a run straight through.
- **Numbers:** the deposit, the charge, the deadline and the short days to fail are best guesses, listed for the user.
