---
title: 'The engine moved past J49a to J131'
description: 'Temporal anti-aliasing and cut-outs by rays'
date: '2026-12-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-25'
    due: null
    dependencies: null
    references:
        - p0-ft-l123-the-video-settings-screen
---

The game on the engine with temporal anti-aliasing to choose and rays that go through what is cut out.

<!--more-->

**Built 2026-12-25.** The pin moved from Jettison `d066a9f5` to `10971237`. Nothing of the game's had to change to compile, no SDK target is new, and the three files of
the shell are the same. With it come a vehicle's own moving parts (J20), temporal anti-aliasing (J49a), rays through what is cut out,
opacity micromaps and hair in two qualities (J59c), and no rays on a CPU device by a setting (J131).

- **Anti-aliasing on [the video screen](../../../client.md#the-video-screen)**, under a heading of its own, with what MSAA and temporal each give, in
  the four languages. It waits for the next start and is on no trial.
- **A processor is known by the engine's reason** (`kWhyCpu`), in the engine's words. Taken out: the screen's guess, its own words, and
  the taking of *on* out of the player's file, all for want of J131. A file from a graphics card now keeps its choices there.
- **Cinematic hair is left off the screen** until a model has hair. Opacity micromaps are no player's setting in the engine: the picture
  is the same either way.

**The picture is the same.** With rays on, on an RTX 5070 Ti at 1920 x 1080, docked, 6 pixels of the pilot's seat and 4 of the view from behind
differ from the old pin's, by one step of 255. No material of the game's is cut out yet, so rays through cut-outs show nothing here.

**Tried** under Xvfb on lavapipe: temporal chosen by the arrows and Enter was kept, and the next start's log had it. A file with every part
of ray tracing on started with none traced and was left as it was. By a gamepad in `VideoPanelTests`, not with one in the hand.

**Suites:** 91 of the 125 Debug suites, all but `company_expeditions`, on a local engine at J131 (`2677cad3`), with no pinned hash moved;
the client's, `data`, `packaging` and `sdk_import` again on the pin as fetched, which differs in the engine's video alone.

**Seen:** at 1080p the list is now longer than the window in German, French and Japanese, and in English offscreen by one line, so its last rows scroll,
and follow the arrow keys; at 1440p all is in view.

**Cooking:** a build that has cooked with this engine cannot go back to the older one until its `cook-record.yaml` files are deleted.
