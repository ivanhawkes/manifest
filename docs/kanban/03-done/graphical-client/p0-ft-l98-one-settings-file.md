---
title: 'One settings file for the client'
description: 'Rebound controls and settings under manifest'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
    due: null
    dependencies: null
    references:
        - p0-ft-l94-helm-controls-for-a-gamepad-and-throttle
        - p0-ft-l95-helm-views-and-typed-settings
---

Every control and setting the player changes kept in `~/.config/manifest/settings.yaml`.

<!--more-->

The user asked for the player's settings there with L94. The helm's settings went there, but a control
rebound with `bind` still went to the engine's `~/.config/jettison/settings.yaml`, shared with the engine's
test programs.

**Done when** a control rebound in the client and a helm setting are both in Manifest's settings file and read
from it again, and the client writes nothing under `jettison`.

**Done 2026-12-13.** Built:

- The client names its user directories `manifest` (Jettison's J118), so its bindings, language, saves, mods,
  log and crash reports are all [Manifest's](../../../host.md#the-default-places).
- The helm's settings are read from and saved through the shell's settings, in place of a second reader and
  writer of the same file, which could each have lost what the other wrote. `Host::PlayerSettings` is gone.
  They follow `--user-dir` now, so a smoke run no longer reads the player's own.

Nothing was moved from `jettison`: the user had rebound no control, and keeps no saves.

The criterion is met by `client_serve`, which runs the client in the default directories: the first run binds a
key and inverts pitch, and the second reads both and writes them again. `client_model` covers the helm's
settings beside a binding, and a bad value. No pinned hash moved.

## What remains

Nothing of this card. Controls are rebound with the console's `bind`; the controls screen does not list them.
