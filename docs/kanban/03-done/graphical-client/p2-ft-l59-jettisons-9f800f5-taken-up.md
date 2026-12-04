---
title: 'Jettison''s 9f800f5 taken up'
description: 'Numbers in each language''s form'
date: '2026-11-27'
author: Ivan Hawkes
params:
    completionDate: '2026-11-27'
    due: null
    dependencies: null
    references: null
---

Jettison's `9f800f5` taken up.

<!--more-->

**Done 2026-11-27**: the screens write prices (`decimal(2)`), the acceleration (`decimal(1)`),
credits and kilograms (`thousands`) and the time of day (`time`) in the language's form (J15,
[languages](../../../client.md#languages)); every program's session runs the mods' scripts, the
server gives them the world's events and a snapshot to read, and the journal's snapshots, now save
games, keep their keys under `Script.Store` (J62, [the server's
loop](../../../server.md#the-servers-loop)); the game names no script sender, since its scripts send
nothing ([D-004](../../../decision-ledger.md#d-004)). `client_screens` reads a price, the
acceleration and the clock in English and German; `host` starts a server's session over the `keeper`
overlay, whose Rust script keeps a number through a stop and a start. The client has no scene change
to hold on `Shell::SceneReady` (J13).

**Must complete first:**
[J15](../../../../../jettison/docs/kanban/01-to-do/ui-and-localisation/p3-ft-j15-right-to-left-scripts-steams-language.md),
[J62](../../../../../jettison/docs/kanban/03-done/network-and-scripts/p2-ft-j62-mods-scripts-run-in-the-session.md)
