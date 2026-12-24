---
title: 'A diegetic cockpit'
description: 'Screens that flip pages, and a bare windscreen'
date: '2026-12-24'
author: Ivan Hawkes
params:
    completionDate: null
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
- **Flipping:** an input for each screen, next page, on keyboard, gamepad and joystick, rebound as the others are; kept in
  the player's settings. The screen names its page for a moment as it turns.
- **By itself:** a screen left on automatic turns to docking near a berth, as the right one does today. One the player has
  turned stays as it is put.
- **A warning shows on every page,** so no choice of pages can hide one.

## The windscreen

- **Kept:** the waypoint and berth markers with their distance, where the ship is drifting, the aiming mark, and critical
  warnings, drawn as if on the glass: lines and small type, no panels.
- **Gone from the cockpit:** the stores, speed, thrust and docking panels, which repeat the screens and cover them.
- **Room for critical combat information** when there is combat; none is built here.
- The journey's box and the helm's buttons are the game's controls, not instruments: kept, as small as they can be, until a
  cabin's buttons can be pressed.
- The view from outside, and a ship whose cabin has no screens, keep the readings laid over the view.

Best guesses, open to the user's change: the pages, which input flips them, and that the HUD's key hides the windscreen's
marks in the cockpit rather than bringing the old panels back.

**Done when** a pilot in the starter's cockpit flies, docks, checks the engine's heat and follows a waypoint with nothing over
the view but the marks and warnings; each screen flips through every page by key and by gamepad and keeps its page the
next time; a warning is seen whatever pages are up; and each page reads at 1080p and 1440p in all four languages.

**Feature doc:** [the client](../../../client.md).
