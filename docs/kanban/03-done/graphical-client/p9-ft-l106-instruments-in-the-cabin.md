---
title: 'Instruments in the cabin'
description: 'The HUD moved to screens in the cockpit'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references:
        - p0-ft-l105-a-flight-hud
        - p0-ft-l104-ship-models
        - p9-ft-l109-the-left-screen
---

The HUD's readings move, in time, to instruments modelled in the cabin: screens, dials and lamps on the dash, as *Elite*
and *Star Citizen* have them.

<!--more-->

The user's direction, 2026-12-13, for after the flight HUD.

## The starter's three screens

Asked for by the user on 2026-12-13: each of the three screens in the starter has a display material of its own, so that
three different RmlUi documents can be put on them. The same screens take a video feed once the engine plays one.

**Built 2026-12-13** with [L109](p9-ft-l109-the-left-screen.md):
the three faces and their materials, and the left screen's document ([the left screen](../../../client.md#the-cabins-screens)). The centre's and the right's contents
came on 2026-12-24 ([Built](#built)). The rest of this section is the plan as it was.

**Resized 2026-12-21** (the user): all three faces are 4:3 so that old video formats fit them, 0.25 x 0.1875 m each
(`SCREEN_WIDTH`, `scripts/make-ship-models.py`), the sides 0.42 m off the middle, and every document 640 x 480. Measured in
captures from the seat, a screen is about 320 x 240 pixels at 2560 x 1440 (the glass's middle row 317 to 329 wide, 236
high) and 240 x 177 at 1920 x 1080. The left screen's readings keep their size to the eye (labels 54, speeds 107, height
171, rate 90, warning 52, floor 31), each row a label above its reading; the table below is the size they were.

**Seat tilted 2026-12-21** (the user): the starter's seat looks down 2.5 degrees when centred (`seatPitch` in its cameras file,
the engine's `CockpitCamera` rest pitch), since at 0 the screens' frames touched the frame's foot (0.3% clear at 1440p); now
about 5% of its height is clear at 1080p and 1440p, and the windscreen still shows the view ahead. The user approved the
screens' size and the seat's tilt from captures at both sizes on 2026-12-22.

The dash has the three panels already (`scripts/make-ship-models.py`, "The cabin"), as plain boxes of the dark composite
in steel frames:

| Screen | Size | Shape | A document's size that fits it |
| --- | --- | --- | --- |
| Left and right, 0.45 m either side (0.42 now) | 0.325 x 0.150 m (0.25 x 0.1875 m now) | 2.17:1 (4:3 now) | 780 x 360 (640 x 480 now) |
| Centre | 0.425 x 0.150 m (0.25 x 0.1875 m now) | 2.83:1 (4:3 now) | 1020 x 360 (640 x 480 now) |

- **Small on the player's display:** from the seat, 1.1 m away, the centre one is about 420 x 145 pixels of a 1920 x 1080
  frame, measured by eye in a capture. A document is drawn at about 0.4 of its size there, so its text is 40 pixels or
  more, and a screen holds a few large readings, not a page. All three are at the frame's foot, where the helm's panel
  covers the right one.
- **The model:** one flat face for each screen (the script's `sheet`), just proud of the panel, in a mesh apart as the
  glass is. The ships have no texture coordinates today, so these faces need `TEXCOORD_0`, 0 to 1 across each, and the exporter
  must keep it.
- **The materials:** `ship-screen-left`, `ship-screen-centre` and `ship-screen-right`, in the script's `MATERIALS`: black,
  smooth, with the screen in the emissive slot. Until J122 gives them one they would be three more draws for nothing, so
  they come with it.
- **Other ships:** a material is shared by every starter in sight, so J122 must settle how one ship's screens differ from
  another's. Only the ship the player sits in needs live ones; the rest can be off.
- **What each shows** (the user, 2026-12-13):
  - Left: the flight readings a pilot needs most, built ([L109](p9-ft-l109-the-left-screen.md)).
  - Right: more of the readings now on the HUD, which ones to be chosen.
  - Centre: probably a map, of space, the solar system and the galaxy, which a video call can interrupt for role-play and
    story ([J123](../../../../../jettison/docs/kanban/03-done/rendering/p3-ft-j123-video-on-a-screen.md) plays the video).
- **Type:** the left screen's was large and clear to the user on a 32-inch monitor at 1440p. Less important information and
  design elements may be smaller than its 50 pixels: down to 24, which is smaller to the eye on a 24-inch monitor, and
  39 or more for what is read in flight.

**Done when** a pilot in the cockpit of the starter flies, docks and reads a warning by the cabin's instruments alone,
with the HUD off.

**Must complete first:** [L105](p0-ft-l105-a-flight-hud.md), whose readings these show, and
[L104](p0-ft-l104-ship-models.md), whose starter has the cockpit. A cabin's inside is to be modelled.

**What the engine lacks:** a UI document drawn to a texture on a model's surface, which is
Jettison's [J122](../../../../../jettison/docs/kanban/03-done/rendering/p3-ft-j122-a-screen-in-the-world.md), approved
2026-12-13 to follow the flight work; [J123](../../../../../jettison/docs/kanban/03-done/rendering/p3-ft-j123-video-on-a-screen.md)
adds video to it. Pressing a cabin's button by pointing at it
is a further step.

## Built

**Done 2026-12-24** as [the cabin's screens](../../../client.md#the-cabins-screens) describes: the right and the centre
screens' documents, live as the left one's is, in the ship flown alone. The exit criterion is a test in `client_screens`:
a pilot who sees only what the three documents show undocks, flies off, asks for the berth, comes back over it, is warned
of a landing too fast, slows and is docked, with nothing to pay.

Settled as best guesses, all open to the user's change:

- **Right:** what the ship makes for and how far off, the degrees to turn to it, the throttle and the stores; from 50 m of
  the berth (until 60 m again) the clamp's five limits instead; and one line at its foot, a landing too fast before damage,
  what is owed, repairs, the docks flying and the assist off. The closing speed is the left screen's.
- **Centre:** a scope of the space round the ship within 8 km of its station (from 7 km coming back), nose up, its reach
  10 m to 10 km; otherwise the galaxy panel's own map, drawn larger with less on it. No height on the scope.
- **The helm's panel** leaves its readings to the screens in this cabin's cockpit view, HUD on or off.
- **A video call** is to take the centre screen by hiding its document over a film; none is built.

Looked at from the seat in captures on lavapipe, 1920 x 1080 and 2560 x 1440, English and German, HUD on and off: docked,
near the station, on the approach, warned, landing, auto-docking and beyond the scope. With the HUD off everything can be
read at both sizes; smallest are the clamp's limits, the units and the throttle's label. Known short of it:

- With the HUD on, its berth limits, height and marks lie over the left screen's lower right and the centre's foot, the
  scope's reach among them; at 1080p the most.
- The journey's way is on the map, but a cruise is not seen from the seat, the helm being refused in one; on arrival the
  ship and its destination lie on one another.
- French and Japanese are checked to fit by `client_screens` and not looked at, nor is a store that is low.
