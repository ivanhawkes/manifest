---
title: 'The engine moved past J41 to J47'
description: 'Rays, occlusion culling and driven sounds'
date: '2026-12-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-25'
    due: null
    dependencies: null
    references: null
---

The game on the engine that traces shadows, ambient occlusion and reflections by rays.

<!--more-->

**Built 2026-12-25.** The pin moved from Jettison `85fa9fdc` to `64c5e29f`, and then to `d066a9f5`, the three files of the shell copied with it
(`devenv.nix` had drifted since `3bd20a02`: it gains the engine's ffmpeg). Nothing of the game's had to change to compile. With
it come occlusion culling (J41), rays for the sun's and local shadows, ambient occlusion and reflections (J42, J44 to J47),
correctives driven by the pose (J78), RmlUi's closed documents left alone (J126), Doppler, driven loops, muffling and
occlusion of sounds (J21), and a window opened at the size asked for; and at the second, lamps in what is mirrored (J128) and
the display settings (J127) that [L123](../../01-to-do/graphical-client/p0-ft-l123-the-video-settings-screen.md) shows.

- **Taken out:** `ClientGame::ReleaseClosed`, the way round RmlUi filling a closed document's lists. `client_screens` closes
  the game's documents, grows a list and counts the elements made: 48 with the engine's patch taken out of RmlUi, none with it.
- **With the rays off the picture is the same.** The berth from the side and at the cockpit's window, the pilot's seat docked
  and in flight, and the station from over a kilometre off, at 1920 x 1080 on lavapipe: each the same to the byte on the old pin and on this one.
- **With them on**, on a GeForce RTX 5060 Ti: small parts cast crisp shadows on the hull and the deck where they had none or a
  blur. From the seat the windscreen mirrors the lit screens, and the sunlit part of the console as a hard-edged grey
  triangle. J128's lamps change at most a shade of these views: nothing smooth in them mirrors much a lamp lights.
- **The simulation is the same.** No pinned hash moved. On `d066a9f5`, before L39 was merged, 90 of the 124 Debug suites were
  run and passed, every hash the `sim`, `travel`, `space` and `fixture` suites pin among them; the other 34, mostly the
  expeditions, are the gate's.
- **Solved since (2026-12-25):** the canopy's glass traces no reflection, so the windscreen is bare, and `--ray-reflections`,
  which crashed lavapipe once a canopy mirrored a station's deck, runs there ([the client](../../../client.md)).
  The driver calls a texture with the sampler's handle missing for one of the pixels it draws together. The card draws it.

**Settled:** the floodlights and the landing light ask for no shadows by rays, as before, and no sound is played yet
([L125](../../01-to-do/graphical-client/p2-ft-l125-the-ships-sounds-heard-from-within.md)).
