---
title: 'The left screen'
description: 'The flight readings a pilot needs most'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references:
        - p0-ft-l105-a-flight-hud
        - p9-ft-l106-instruments-in-the-cabin
---

The starter's left cockpit screen shows the few readings from the HUD that a pilot needs most, designed for how small that
screen is in the game. It is the first screen to show the ship's live data, and so the trial of the others.

<!--more-->

Asked for by the user on 2026-12-13, to start when the engine has its screens, and not before.

**Done when**, from the starter's seat at 1920 x 1080, every reading on the left screen is right, changes as the ship
flies, and is read at a glance, in sun and in shadow and in all four languages.

**Must complete first:** Jettison's
[J122](../../../../../jettison/docs/kanban/01-to-do/rendering/p3-ft-j122-a-screen-in-the-world.md), and the left screen's
face and material from [L106](p9-ft-l106-instruments-in-the-cabin.md).

## Plan

- **Choose first, then draw.** Take the most important of [the HUD](../../../client.md#the-hud)'s readings and leave the rest
  to it. To start from: the speed, how fast the berth or the station nears, the height and its rate, and one warning at
  a time.
- **The room there is:** about 320 x 145 pixels of a 1920 x 1080 frame, worked out from the centre screen's
  ([L106](p9-ft-l106-instruments-in-the-cabin.md) has the sizes). That is three or four large readings, with short labels or
  icons, since German runs long. No small print, thin lines or scrolling.
- **What matters changes:** far off, the speed and the closing speed; in the last 30 m, the height and its rate, larger. A
  hard landing's warning takes the whole screen's edge. Nothing is told by colour alone.
- **The same numbers as the HUD:** a document of its own over `HelmReadout`, which `hud.rml` reads, so the two cannot differ.
- **Try it small:** look at each design in a capture from the seat, at 1920 x 1080, before it is finished, and not at the
  document's full size.
- **Redrawn only as a shown figure changes,** so round them to what can be read.

**Not in it:** the centre and right screens, and pressing anything on the screen.
