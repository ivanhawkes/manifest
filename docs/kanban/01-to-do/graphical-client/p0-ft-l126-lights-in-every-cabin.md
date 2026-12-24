---
title: 'Lights in every cabin'
description: 'Lamps the pilot switches on and off'
date: '2026-12-25'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies:
        - p0-ft-l124-a-diegetic-cockpit
    references:
        - p2-ft-l125-the-ships-sounds-heard-from-within
---

Every ship's cabin has lights of its own, which its pilot switches on and off.

<!--more-->

The user's, 2026-12-25: a cockpit is very dark with no sun or other light from outside, and all of them should have some
form of lighting that can be switched.

## Why it is dark

No cabin has a light. Its screens and lit buttons glow, but what glows lights nothing around it (there is no global
illumination, [art standards](../../../art-standards.md)), so away from the sun the frames, the seat and the controls are black.

## What to build

- **Lamps in the cabin of every ship**, as part of the model: a fitting that glows where a light is placed, so the light has a
  source to be seen. Where they are is data beside the ship's look, and a ship with a cabin and no lamp fails validation,
  a mod's too.
- **A switch in the cabin**, a real one like the screens' buttons (L124): pressed by the pointer, a key or the pad, it moves
  and clicks. The key can be bound as any other.
- **Light from the screens** on what is about them, faint, so that a cabin with its lamps off is dark and not black.

Best guesses, open to the user's change:

- The lamps start switched on, and the choice is kept from one run to the next.
- They are warm and low, set so the controls are plain and the stars still show through the glass, with no glare on the
  windscreen or the screens. One brightness; a dimmer only if one level will not do for both.
- The light stays in the cabin: none reaches the hull outside or a pad through the walls.
- From outside, the windows of a ship with its lamps on are seen lit.
- It is the client's alone: no rule of the game reads it.

**Done when** every ship's cabin can be read by its lamps with no light from outside, on 1080p and 1440p; the switch works by
pointer, key and pad; off is dark but for the screens' glow; nothing outside is lit through a wall; and a test finds a lamp
and a switch in every ship that has a cabin.

**Feature doc:** [the client](../../../client.md).
