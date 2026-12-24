---
title: 'The video settings screen'
description: 'Ray tracing, vsync, frame limit and fullscreen'
date: '2026-12-24'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references:
        - p0-ft-l98-one-settings-file
---

A Video screen beside Controls, where a player sets how the picture is drawn.

<!--more-->

Asked for by the user on 2026-12-24.

**Must complete first:** Jettison's
[J127](../../../../../jettison/docs/kanban/01-to-do/rendering/p0-ft-j127-display-settings-a-game-can-offer.md), which has the
settings, their reasons and their keeping. This card is the screen alone, with no rule of its own.

- **Presets** first: a few levels of quality, then the switches each sets, one by one. One changed by hand reads "custom".
- **Ray tracing:** all of it, and shadows, ambient occlusion and reflections apart.
- **Vsync, the frame limit, fullscreen** and the memory for textures and geometry.
- **What this card cannot do** is shown greyed with the reason, and what takes a restart says so beside it.
- In English, French, German and Japanese, by mouse, keyboard and gamepad as the other screens are, and readable at 1080p
  and 1440p.

**Done when** a player changes each setting on the screen, sees it take effect or is told it takes a restart, finds it kept
the next time, and a machine without ray tracing shows why it is off.
