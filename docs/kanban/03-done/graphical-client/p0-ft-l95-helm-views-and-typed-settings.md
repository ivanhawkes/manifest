---
title: 'Helm views and typed settings'
description: 'Outside views, 1% steps, values typed'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
    due: null
    dependencies: null
    references:
        - p0-ft-l94-helm-controls-for-a-gamepad-and-throttle
---

The ship seen from outside and from fixed cinematic views while it is flown, and the controls screen's
numbers set exactly.

<!--more-->

The user's second test flight (2026-12-13) asked that the controls step by 1%, not 10%, and take a typed
value; and that the pilot's view toggle between outside the ship and the cockpit, with fixed views the
ship authors, framed as science-fiction shows frame theirs: pursuit, in at the cockpit's side, and mid and
long range from the side with a pan whose speed is controlled. The common ones go on the view button and
the rest on a console command.

**Done when** the view button goes round views in which the flown ship is seen, the console reaches every
view and sets a pan's speed, and a setting steps by a hundredth or is typed.

**Done 2026-12-13.** Built ([D-180](../../../decision-ledger.md#d-180), [client: the helm](../../../client.md#the-model)):

- **The flown ship is drawn.** It never had been: `HelmView` gave its model a mesh and no rig, and the
  renderer draws a model only once its rig poses it, so the follow view showed the station and no ship.
  The smoke run's piloting stage now waits for the ship to be posed, so it fails without it (tried).
- **Views** authored in `mods/manifest/cameras/<hull>.yaml`, or `default.yaml`, in shares of the ship's
  length: follow, cockpit, side and orbit on the button; pursuit, window, far and bow from
  `camera view <name>`; `camera pan <degrees a second>` sets the speed. The rig is Jettison's
  `MountedCamera` (its J116).
- **The open screen gives way to the view** as the helm is taken; it had covered most of the window. Escape,
  or the HUD's button, shows and hides it.
- **Settings** step by a hundredth, the ramp by a tenth of a second, and each number is a text box taking a
  point or a comma, bounded; one that is no number is put back. They stay in the player's
  `$XDG_CONFIG_HOME/manifest/settings.yaml`, where L94 put them.

The criterion is met by `client_model` (the steps, typed values, and camera files read and refused),
`client_screens` (typing, Enter, leaving the box, the screen put away and brought back), `client_smoke`
and `client_serve`, and by eye in an offscreen capture of each view. No pin moved. The user flew it
with a PS5 controller, 2026-12-13: the camera's positions are good.

## What remains

Nothing of this card. Every hull is drawn as the one hauler, so one camera file serves them all until
there are more models.
