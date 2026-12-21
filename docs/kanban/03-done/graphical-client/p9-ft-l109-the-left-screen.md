---
title: 'The left screen'
description: 'The flight readings a pilot needs most'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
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

**Done when**, from the starter's seat at 1920 x 1080 and at 2560 x 1440, every reading on the left screen is right,
changes as the ship flies, and is read at a glance, in sun and in shadow and in all four languages.

**Must complete first:** Jettison's
[J122](../../../../../jettison/docs/kanban/03-done/rendering/p3-ft-j122-a-screen-in-the-world.md), and the left screen's
face and material from [L106](../../01-to-do/graphical-client/p9-ft-l106-instruments-in-the-cabin.md).

## Plan

- **Choose first, then draw.** Take the most important of [the HUD](../../../client.md#the-hud)'s readings and leave the rest
  to it. To start from: the speed, how fast the berth or the station nears, the height and its rate, and one warning at
  a time.
- **The room there is:** about 320 x 145 pixels of a 1920 x 1080 frame, worked out from the centre screen's
  ([L106](../../01-to-do/graphical-client/p9-ft-l106-instruments-in-the-cabin.md) has the sizes). That is three or four large readings, with short labels or
  icons, since German runs long. No small print, thin lines or scrolling.
- **The monitors to design for** (the user, 2026-12-13): 1080p or 1440p, 24 to 32 inches. The screen is 427 x 193 pixels
  at 1440p, but no larger to the eye: about 88 x 40 mm on a 24-inch monitor and 118 x 53 mm on a 32-inch one, at either
  resolution. Design for 1080p at 24 inches, the hardest. A first estimate, at 65 cm from the monitor: readings and their
  labels 16 pixels of the frame or larger (39 in a document of 780 x 360), and nothing under 12 (29). J122's test of small
  text corrects it.
- **What matters changes:** far off, the speed and the closing speed; in the last 30 m, the height and its rate, larger. A
  hard landing's warning takes the whole screen's edge. Nothing is told by colour alone.
- **The same numbers as the HUD:** a document of its own over `HelmReadout`, which `hud.rml` reads, so the two cannot differ.
- **Try it small:** look at each design in a capture from the seat, at 1920 x 1080 and at 2560 x 1440, before it is
  finished, and not at the document's full size.
- **Redrawn only as a shown figure changes,** so round them to what can be read.

**Not in it:** the centre and right screens, and pressing anything on the screen.

## Built

**Done 2026-12-13** as [the left screen](../../../client.md#the-left-screen) describes. Decided on the way:

- **Sizes** in the document's pixels (780 x 360 as built, resized to 640 x 480 on 2026-12-21, [L106](../../01-to-do/graphical-client/p9-ft-l106-instruments-in-the-cabin.md)): labels, units and the warning 50, the speeds 100, the height 160 and its rate 84. The
  floor is 29 until the user has looked at 24 on their own monitor.
- **Brightness:** the material's glow at 1, read in sun and in shadow in the captures, with no glare.
- **The warnings** are a hard landing, then oxygen, reaction mass and pellets, each in words.

Seen from the seat in captures on lavapipe, in English at 1920 x 1080 and 2560 x 1440 and in German at 1920 x 1080; French
and Japanese are checked to fit by `client_screens` and not looked at. At 1080p the HUD's berth limits cover the screen's right end
while a berth is held; with the HUD off it is clear.
