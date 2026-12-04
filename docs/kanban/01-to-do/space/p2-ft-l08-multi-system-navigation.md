---
title: 'Multi-system navigation'
description: 'Galaxy, lanes and gates in the hosted game'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references: null
---

Multi-system navigation in the hosted game.

<!--more-->

The `space` module already has the galaxy, jump lanes, gates with tolls and routes, tested on a
fixture galaxy; the hosted game gives the lanes no galaxy, attaches no gates, and its scenarios have
no jump points. Bring them in: a scenario of systems joined by lanes, a journey planned across them,
and a gate's toll charged to the owner's account. **Done when** a ship travels between two systems'
stations through a gate in the hosted world, and a journey under way survives a save and a restart.

**Plan:** [Space plan](../../../space-plan.md), [space](../../../space.md)
