---
title: 'The texts name the bound keys'
description: 'Key names in texts follow the player''s remaps'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
    due: null
    dependencies: null
    references:
        - p0-ft-l100-the-engines-keys-remapped
---

The client's texts that ask for a control show the input it is on now, by [Jettison's `<key>`
element](../../../../../jettison/docs/ui.md#naming-an-input) (its J121).

<!--more-->

The user asked for it on 2026-12-13: L99 and L100 let a key be moved, and the texts that named keys had lost their names
to stay true.

**Done when** a text that asks for a control names what it is on, remapped or not, in all four languages, no text can name
a control there is not, and a player's remaps change no suite.

**Done 2026-12-13.** Built: the auto-dock's warning, the HUD's button for the screens and the controls screen's
introduction name their keys. The inputs' names moved to the engine, with no copy here.

The suites that start a server read the user's own `server.yaml` and made their `backups` directory; each has directories of
its own now (Jettison's [tests use the defaults](../../../../../jettison/docs/build-and-gates.md#tests-use-the-defaults)).

The criterion is met by `client_screens`, which remaps the throttle, the auto-dock and *Back*, and holds every key named in
each language's table to an action; a name misspelt in one table fails it. The `client_*`, `cli_*`, `bot_smoke`,
`bundle_smoke`, `discord_smoke` and `console` suites pass with the XDG directories at one that remaps those keys, and open
nothing in it. No simulation code changed, so no pinned hash should move.

## What remains

The user's check with a real controller: that the texts turn to the gamepad's names and back.
