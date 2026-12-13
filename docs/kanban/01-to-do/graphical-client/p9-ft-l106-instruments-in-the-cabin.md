---
title: 'Instruments in the cabin'
description: 'The HUD moved to screens in the cockpit'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references:
        - p0-ft-l105-a-flight-hud
        - p0-ft-l104-ship-models
---

The HUD's readings move, in time, to instruments modelled in the cabin: screens, dials and lamps on the dash, as *Elite*
and *Star Citizen* have them.

<!--more-->

The user's direction, 2026-12-13, for after the flight HUD. Not yet planned in detail.

**Done when** a pilot in the cockpit of the starter flies, docks and reads a warning by the cabin's instruments alone,
with the HUD off.

**Must complete first:** [L105](../../03-done/graphical-client/p0-ft-l105-a-flight-hud.md), whose readings these show, and
[L104](../../02-in-progress/graphical-client/p0-ft-l104-ship-models.md), whose starter has the cockpit. A cabin's inside is to be modelled.

**What the engine lacks:** a UI document drawn to a texture on a model's surface, which is
Jettison's [J122](../../../../../jettison/docs/kanban/01-to-do/rendering/p3-ft-j122-a-screen-in-the-world.md), approved
2026-12-13 to follow the flight work; [J123](../../../../../jettison/docs/kanban/01-to-do/rendering/p3-ft-j123-video-on-a-screen.md)
adds video to it. Pressing a cabin's button by pointing at it
is a further step.
