---
title: 'Helm controls for a gamepad and throttle'
description: 'Held throttle, invert, scales, auto-dock'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
    due: null
    dependencies: null
    references: null
---

Held throttle, invert, scales, auto-dock.

<!--more-->

The user flew with a PS5 controller and found the ship too hard to control (2026-12-13): the gamepad's
throttle was the left stick's Y, a spring-centred axis, so thrust fell to nothing on release. They
asked for controls the player sets in the client's GUI and keeps in their YAML settings:

- **Invert pitch:** some want an aeroplane's stick, others the other way.
- **A held throttle:** ramped up over time by a trigger or another analog input, held where it was
  left when the control is released, until changed; switchable to a real flight throttle.
- **Scales:** how much thrust and rotation the attitude controls apply.
- **Auto-dock:** an input that starts an automatic docking sequence.

**Done when** each is set in the client's controls screen, kept in the player's settings and read
back at the next start, and `client_model`'s suites fly the held throttle frame by frame, the
settings' round trip and an auto-dock started and handed back with no window; real hardware is the
user's manual check, since GLFW's null platform has no joysticks.

**Done 2026-12-13**: each control is set on the client's new `controls` screen (every screen's bar),
saved at the press under `helm.*` in `$XDG_CONFIG_HOME/manifest/settings.yaml` and read as the client
starts, and the exit criterion is met by `client_model` (`PilotInputTests`: the held throttle frame
by frame on a fake clock, the absolute throttle, invert, scales, dead zone and curve, the settings'
round trip and each bad value defaulted with a warning; `ClientModelTests`: an auto-dock refused,
started, taken back on the way in and flown to the pad by the docks, with no window) and
`client_screens` (the controls screen stepping a setting). `client_smoke`, `client_serve`,
`client_strings` and `host` pass too. No pin moved. The user flew it
with a PS5 controller, 2026-12-13, and the stick's feel is good; a flight throttle is not tried yet.

Built ([D-176](../../../decision-ledger.md#d-176)): `HelmSettings` with its file's read, write and the
screen's steps; `PilotInput` with the held throttle, the new gamepad layout, shaping and `TakesBack`;
`ClientModel::AutoDock` and `TakeBack`; the HUD's throttle percent, auto-dock line and buttons; the
words in English, French, German and Japanese ([client: the helm](../../../client.md#the-model)).

Decided on the way:

- **Settings in Manifest's own file**, not the shell's `settings.yaml`: `App::Shell` gives a game no
  way to its `Core::Config`, and a second writer of that file would lose the other's changes. The file
  is read and written with the same `Core::Config`. Moving the keys into the shell's file needs a
  Jettison capability (a game's settings section through `Shell`), not asked for here.
- **One ramp axis, not two actions:** `throttle_ramp` binds R2 against L2 at half scale, so a
  gamepad at rest, or none (GLFW reads both triggers as 0), moves nothing, and W/S share the action.
- **No new server command:** auto-dock is `Travel` then `Helm` leave, which the travel module
  already flies in by the docks. From beyond a station's reach that `Travel` is a journey as any
  other, with its fuel, rather than refused.
- **The thrust scale is strafe and lift's only:** the held throttle already sets the main drive to any
  share. The HOTAS throttle stays centred at 0 as before, its back half astern.
- **Numbers (guesses):** ramp 2 s (0.25 to 10), scales 0.1 to 2, dead zone 0.1 (to 0.5), curve 1 to 3,
  steps a quarter, take-back at 80% of a stick's travel, a frame's throttle time at most 0.1 s.

## Design

- **Held throttle** (the default): a setpoint, -1 (full astern) to 1 (full ahead), moved by a
  `throttle_ramp` axis at its depth: R2 up and L2 down (their -1 to 1 taken as 0 to 1), W and S at
  the full rate; the full range in `helm.rampSeconds` (2 s). It stays when released, stops at 0 when
  a ramp crosses it until the input is let go, steps a quarter with the d-pad's up and down and goes
  to 0 with its left (X on the keyboard). Reset to 0 as a helm is taken or left.
- **Absolute throttle:** the `throttle` axis, a HOTAS's throttle, sets the setpoint itself, with
  its own invert.
- **Shaping:** a stick dead zone (0.1), a response curve exponent (1 linear to 3), a rotation scale
  and a thrust scale for strafe and lift (0.1 to 2, 1 by default), in `PilotInput::Read` before
  `Quantise`.
- **Auto-dock:** `helm_dock` (Square, G) sends `Travel` to the reference venue and leaves the
  helm, which the travel module already flies in by the docks (D-155): no new command. Pressed again,
  or a stick pushed past 80%, takes the helm back, the berth kept.
- **Gamepad defaults:** left stick pitch and roll, right stick yaw and lift, L1/R1 strafe, R2/L2
  throttle, d-pad steps and zero, Triangle assist, Create (back) view, Square auto-dock.
- **Settings:** `helm.*` in the player's Manifest settings, kept with Jettison's `Core::Config`.

## What remains

Nothing of this card. A bindings screen (the console's `bind` changes them today) and the settings in
the shell's own file (a Jettison capability) are not asked for.

## Why

The user's own test flight; the helm must be flyable with the one controller they have.
