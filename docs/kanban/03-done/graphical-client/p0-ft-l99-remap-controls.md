---
title: 'Controls remapped on their screen'
description: 'Each control listed and remapped by a press'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
    due: null
    dependencies: null
    references:
        - p0-ft-l94-helm-controls-for-a-gamepad-and-throttle
        - p0-ft-l98-one-settings-file
---

The controls screen lists every control with the key, gamepad and joystick input it is on, and the player remaps each
there by pressing the new input.

<!--more-->

The user asked for it on 2026-12-13. Until then a control was rebound only by typing the console's `bind`.

**Done when** each of the helm's controls and the shell's save keys is listed in all four languages, pressing a cell
and then an input puts the control on it and saves it, and a conflict, a cancel and the defaults are handled.

**Done 2026-12-13.** Built, on Jettison's J119: `Bindings.h` and the screen's table
([the helm, Remapping](../../../client.md#the-model)). A trigger reads 0 to 1 now, so R2 and L2 are a plain pair.

Decided here:

- A stick is not taken for a button control, since the engine's button is pressed by either way of an axis.
- *Defaults* takes its inputs back from a control that has them since, as a press does, and the row names it.
- Only the table's controls are checked for a conflict. The shell's camera and developer keys (W, A, S, D, Q, E, C,
  F1 to F3 and the backtick) share theirs with the helm by design, whose context hides them.
- While pitch is inverted, the nose's two rows change names.

The criterion is met by `client_model` (`BindingsTests`), `client_screens`, which remaps on the laid-out screen in
each language, and `client_serve`, which reads a kept control back on the screen after a restart. With an input left
on the control that had it, the first two fail. No simulation code
changed, so no pinned hash should move.

## What remains

Nothing. The user tested it with a PS5 controller, 2026-12-13; no joystick has been tried.
