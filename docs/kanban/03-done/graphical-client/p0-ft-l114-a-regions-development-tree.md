---
title: 'A region''s development tree'
description: 'Its skills and works, queued by its governor'
date: '2026-12-24'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references: 
        - p0-ft-l113-the-shipyard-upgrades-screen
---

A region's tech tree, the planets' own: its skills' [ranks](../../../economy.md#ranks) and its facilities, in the skill
trees' windows, queued and cancelled by its governor.

<!--more-->

**Done when** a governor queues and cancels a project from the window, alone and on a server, and another player sees no more of the
region than they may today.

## Built (2026-12-24)

- The Regions side of [the skill trees' window](../../../client.md#the-skill-trees), on the tree view of
  [L113](p0-ft-l113-the-shipyard-upgrades-screen.md): 42 items, each skill, facility and other thing the tuning's projects give, placed
  by what they need; the next project's needs, goods and days, with *Add to the queue*; and the queue in order with its
  progress and *Cancel*. A ruined region in the economy has the [remediation](../economy/p5-ft-l33-regions-by-kind-of-world.md)
  too, a 43rd, by `Query::RegionView`'s `restorable`.
- `Query::RegionView` has a region's `knowledge` and `facilities`, on the wire and in the console's `observe`.
- `Content::WorkedAt` and `Content::Repeats`, one rule for the projects' own code and the window.
- The items' names and descriptions in the four string tables.
- Pictures for bronze metallurgy, an axe in its mould and then hafted, and the public port, a control tower and its ships, which
  [L116](p0-ft-l116-icons-for-the-tech-trees.md) had not: its `data` check now takes its items from the trees themselves.
- The region's [development policy](../../../governance.md#unattended-development), which buys the queue's goods, turned on and off
  over the queue with its spending limit, and what it waits for said there.

## Decided

- The spending limit is 500,000 credits until the governor sets one, moved by 50,000 a press and never under it, since a
  project's lots are about 45,000: best guesses.
- Why the policy waits is shown only while a project gathers its goods, as the world keeps the last reason until it tenders again.
- What a region knows and its facilities are shown to its governor and the Administrator alone, as its queue and treasury are
  ([D-205](../../../decision-ledger.md#d-205)). For another's region the window gives the lines every player has today.
- A project is offered only where all it needs is there or before it in the queue. The command takes one that is not, which would
  hold the queue up; the console still can.
- A rank below not kept up at `ranks.climbKept` refuses the next, as the project's own work would wait.
- A power plant or a server farm shows how many stand and is never complete, since another can be built.
- Goods are named by their IDs, as on every other screen.

**Exit criterion met:** `client_model` buys a region, queues a rank and a facility that needs it, takes one out and finds each
refusal, alone; and queues and cancels over an in-process server, where another player's model has none of it. `client_screens`
does so from the buttons, in four languages; `query` and `remote` hold what each actor is sent. Looked at on lavapipe at 1920 x 1080
and 2560 x 1440, in English and German.
