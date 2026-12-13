---
title: 'The engine''s keys remapped'
description: 'Every shell key on the controls screen'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
    due: null
    dependencies: null
    references:
        - p0-ft-l99-remap-controls
---

The controls screen lists the engine's keys with Manifest's own, and the player remaps them the same way.

<!--more-->

The user asked for it on 2026-12-13. L99's table had only the shell's three save controls, and did not look at the rest
for a conflict, so a quick save put on C also changed the camera.

**Done when** every engine action a key or button can work is on the screen in all four languages, remapped and put back
with the rest, an input is on two controls only where they cannot act together, and no change needs a key to undo.

**Done 2026-12-13.** Built, on Jettison's J120 ([the helm, Remapping](../../../client.md#the-model)): twelve more rows,
under three headings, since one list of 34 was too long to read.

Decided here:

- A helm control and a free camera's may share an input, and no other two.
- The engine's defaults stand: Manifest wants none of them different.
- *Back* can be moved, but Escape can be put on nothing, as it cancels.
- The helm's HUD, the controls screen's introduction and the saves screen name no key, since any may be on another.

The criterion is met by `client_model` (`BindingsTests`: a vector's axes apart, the console's controls in both contexts and
in the settings, and who may share), `client_screens`, which moves *Back* and puts it back with the mouse, and
`client_strings`. With the vector's axis ignored, the console's context left out, or the sharing rule widened or dropped,
`BindingsTests` fails. No simulation code changed, so no pinned hash should move.

## What remains

Nothing. The user tested it with a PS5 controller, 2026-12-13; no joystick has been tried.
