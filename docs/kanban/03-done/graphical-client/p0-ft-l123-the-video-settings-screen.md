---
title: 'The video settings screen'
description: 'Ray tracing, vsync, frame limit and fullscreen'
date: '2026-12-24'
author: Ivan Hawkes
params:
    completionDate: '2026-12-25'
    due: null
    dependencies: null
    references:
        - p0-ft-l98-one-settings-file
---

A Video screen beside Controls, where a player sets how the picture is drawn.

<!--more-->

Asked for by the user on 2026-12-24.

**Must complete first:** Jettison's
[J127](../../../../../jettison/docs/kanban/03-done/rendering/p0-ft-j127-display-settings-a-game-can-offer.md), which has the
settings, their reasons and their keeping. This card is the screen alone, with no rule of its own.

- **Presets** first: a few levels of quality, then the switches each sets, one by one. One changed by hand reads "custom".
- **Ray tracing:** all of it, and shadows, ambient occlusion and reflections apart.
- **Vsync, the frame limit, fullscreen** and the memory for textures and geometry.
- **What this card cannot do** is shown greyed with the reason, and what takes a restart says so beside it.
- In English, French, German and Japanese, by mouse, keyboard and gamepad as the other screens are, and readable at 1080p
  and 1440p.

**Done when** a player changes each setting on the screen, sees it take effect or is told it takes a restart, finds it kept
the next time, and a machine without ray tracing shows why it is off.

**Feature doc:** [the client](../../../client.md#the-video-screen).

## Built

**Done 2026-12-25** as [the video screen](../../../client.md#the-video-screen) describes: a window beside the view, over any screen, the
server picker and the start screen, that lists what Jettison's J127 gives it, sets it there, and says what each gives and costs.

Settled on the way:

- **Fullscreen and vertical sync are on trial for 15 s**, since those alone decide whether a picture reaches the monitor. The rest leave a
  picture to change them back by; one that fails at the next start is put right by the command line's flags.
- **Double and triple buffering are said of vertical sync**, not offered apart: the driver decides how many images there are
  (J127). *On* and *Latest frame* are what other games call by those names.
- **What this machine cannot do is greyed with the reason**, not left out, so a player sees why.
- **On is never kept for a part of ray tracing.** The engine takes one kept so as asked for, on a CPU device too. On is a graphics card's
  default, so leaving it out changes nothing there.
- **A processor is inferred**, not told: see the document. What would do it properly is the engine's: a reason of its own for a
  CPU device among `kWhy…`, given by `DisplaySettings`; and `ChoosePaths` told a setting's *on* from a flag's, so that only the flag traces
  on a CPU device.
- **Three presets**, over ray tracing and texture memory alone. *High* is the defaults, so a new player is on it.
- **A pad opens the screen from the fleet screen**, since every button of the pad is taken.
- **Temporal anti-aliasing** is not at the pin. The list is the engine's, so it will show with the engine's words; a line on what it gives, and
  a place under a heading, are to be added then.

## Exit criterion, met

- Under Xvfb on lavapipe, by a real pointer and keys: fullscreen took the window from 1280 by 720 to 1920 by 1080 and, unanswered, back;
  vertical sync was kept by Enter and the log named each mode; the frame limit, *Low*, meshlets and geometry memory were kept, and a second
  start had them all, its log saying meshlets off and the budgets 512 and 1024 MiB. Vertical sync left on trial by Escape was not kept.
- On an RTX 5060 Ti offscreen, against the same frame of a run with nothing pressed: ray tracing, shadows, occlusion and reflections each
  changed the picture as it was pressed; 60 frames took 0.5 s with no limit and 2.0 s at 30.
- The file that run left, its shadows last set on by the console, started lavapipe with no rays.
- The gamepad is tested in `VideoPanelTests` through the input system, not with a pad in the hand.
- Read at 1080p and 1440p in the four languages.

Not seen: a Wayland compositor or a card's own present modes; a card without ray tracing, but in the tests; and occlusion by rays is faint in the
scenes looked at, one step of 256 at most.
