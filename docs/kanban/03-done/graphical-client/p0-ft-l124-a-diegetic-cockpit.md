---
title: 'A diegetic cockpit'
description: 'Screens, buttons to press, a bare windscreen'
date: '2026-12-24'
author: Ivan Hawkes
params:
    completionDate: '2026-12-25'
    due: null
    dependencies: null
    references:
        - p9-ft-l106-instruments-in-the-cabin
        - p9-ft-l109-the-left-screen
        - p0-ft-l105-a-flight-hud
---

What the pilot reads is on the ship's own screens, each of which flips between several pages, and the windscreen shows
only waypoints and what is critical.

<!--more-->

The user's direction, 2026-12-24: as much as possible is part of the ship, and nothing is to look like *Elite Dangerous* or
*Star Citizen*, whatever earlier cards say of them. Some critical features may show as if on the main forward windscreen,
critical combat information among them, but in general just the waypoint markers. Where there is more to show than three
screens hold, the player flips one or more of them to another output.

## The screens' pages

- Each of the three screens can show any page. Left, centre and right start on what they show today.
- **Pages to begin with:** flight; docking; thrust, engine heat and flight assist, now on the HUD alone; stores and air; the
  scope; the map and the journey. Cargo, passengers and contracts next if they read well at this size. A page is added
  without touching the others, since combat and video calls are to come.
- **Flipping:** by the screen's own buttons (below), or an input for each screen, next page, on keyboard, gamepad and
  joystick, rebound as the others are; kept in the player's settings.
- **By itself:** a screen left on automatic turns to docking near a berth, as the right one does today. One the player has
  turned stays as it is put.
- **A warning shows on every page,** so no choice of pages can hide one.

## The buttons

The user, 2026-12-24: the screens can have diegetic buttons to press that change what they show, as an aeroplane might have,
with a tactile feel, somewhat realistic, though rules may bend for the rule of cool.

- **Real parts of the cabin:** a row of buttons in each screen's frame, modelled, each naming its page on the screen's edge
  beside it, as an airliner's or a fighter's display does. The page up has its button lit.
- **Pressed by pointing:** the pointer over a button lights it, and a click presses it. A key or a gamepad's button presses
  the same button, so it is seen to move whichever way it is done.
- **The feel:** the button travels in and springs back, clicks as it goes down and as it comes up, and the page changes at
  the bottom of its travel, with a flicker as an old display's. A gamepad gives a short tick where it can.
- **Never in the way of flying:** pointing at buttons does not turn the ship or drop a control held.
- **The engine's part, to be settled first:** which button of a model in the scene is under the pointer, and a part of a
  model moved by the game. What Jettison lacks of these gets a card there, with nothing of a cabin in it.
- The dash's four knobs either side of the centre screen are plain shapes today: make them these buttons or take them out.

## The windscreen

- **Kept:** the waypoint and berth markers with their distance, where the ship is drifting, the aiming mark, and critical
  warnings, drawn as if on the glass: lines and small type, no panels.
- **Gone from the cockpit:** the stores, speed, thrust and docking panels, which repeat the screens and cover them.
- **Room for critical combat information** when there is combat; none is built here.
- The journey's box and the helm's buttons are the game's controls, not instruments: kept, as small as they can be, until a
  cabin's buttons can be pressed.
- The view from outside, and a ship whose cabin has no screens, keep the readings laid over the view.

Best guesses, open to the user's change: the pages, how many buttons a screen has, which input flips them, and that the HUD's key hides the windscreen's
marks in the cockpit rather than bringing the old panels back.

**Done when** a pilot in the starter's cockpit flies, docks, checks the engine's heat and follows a waypoint with nothing over
the view but the marks and warnings; each screen flips through every page by its buttons, by key and by gamepad, the button seen and heard to go in,
and keeps its page the next time; a warning is seen whatever pages are up; and each page reads at 1080p and 1440p in all four languages.

**Feature doc:** [the client](../../../client.md).

## Built

**Done 2026-12-25** as [the windscreen](../../../client.md#the-windscreen) and
[the cabin's screens](../../../client.md#the-cabins-screens) describe. The exit criterion is met in tests and in captures on
lavapipe, not yet in the owner's hands: a script flies the starter from its berth and docks by the screens alone
(`CabinScreensTests`); another turns to the waypoint and flies to it by the marks, reads the engines' heat on the thrust page and
flips pages by key, pad and a click on a button (`CockpitTests`); the pages are kept in the settings; a warning is on all three
screens over any page.

Settled on the way:

- **Six pages, and a button for each** on every screen, in the order of their names at the foot of the glass. Cargo, passengers and
  contracts are not built: a seventh name does not fit the foot at this size.
- **Pressing the page that is up** puts its screen back on automatic, and the next-page inputs come to automatic after the last page, so there is
  a way back without a seventh button.
- **The inputs:** 1, 2, 3; Cross, the d-pad's right, Circle; a stick's buttons 4, 5, 6. The HUD's key lost the d-pad's right and is H alone.
- **The button does its work at the bottom of its travel,** 0.06 s after the press, and the screen flickers there.
- **The warnings are shared out:** a landing too fast is on all three screens, and others one to each, the most pressing first. Of more
  than three, the last screen gives the rest in turn, 2.5 s each.
- **The dash's knobs are gone,** the buttons in their place.
- **The waypoint is the station** the ship flies by when it holds no berth. It is marked in the view from outside too.
- **No mark over the dash:** what is under the windscreen's sill is an arrow over it. Pads are below a ship that lands on
  them, so in the last metres the berth is an arrow pointing down, and the scope and the height have the rest.
- **The click is the cabin's:** dry, heard within 4 m and only in the ship flown.

**What the engine lacks:** a gamepad's tick. Wanted there, with no cabin in it: a short pulse of a strength and a length on the
gamepad last used, and nothing where it has none. Picking a part of a model and moving one were not needed: a button is an entity of its own.

**Open:** in French at a berth, the station's name over the map is missing as the centre screen is first drawn, and is there once the
page is turned away and back (captures at 1080p; English, German and Japanese show it). The name is read, so it is not drawn. A guess, not checked:
the letters' texture is made again for an accented letter on another screen. Next: draw a screen once more as its font changes, or find
in the engine's UI why it is not.

**Not in it:** lamps for the cabin, dark away from the sun, are
a card of their own; the ship's other sounds are another.
