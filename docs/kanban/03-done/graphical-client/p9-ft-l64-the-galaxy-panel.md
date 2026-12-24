---
title: 'The galaxy panel'
description: 'Systems, venues and lanes, to pick a journey'
date: '2026-12-05'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references: null
---

**The galaxy panel.** The systems, their venues and the lanes between them, to choose a journey on.

<!--more-->

The travel screen lists the venues the player has a report of.

**Done when** a player sees every star system, its stations and the lanes, chooses a station on the map, sees the journey the travel
screen quotes or why it cannot be made, and sets out from there.

## Built (2026-12-24)

- [The galaxy panel](../../../client.md#the-galaxy-panel), `galaxy.rml`, opened and closed by M, the left stick pressed or a button in
  the navigation, over any screen or the helm, which come back as they were. Its map is `GalaxyMap.h`, with no UI in it; `GalaxyPanel` draws it.
- The lanes: the scenario's, the open stargate pairs of expeditions and the moongates hauled out, those between the same two
  systems side by side.
- The journey: the travel screen's quote for the station chosen, its way over the lanes, its refusal, a warning where the
  ship's air would run out, the thrust and *Set out*. `Trip::gates` has the gates a quote goes by.
- A ship under way, ringed on its way by its leg.
- The mouse, the keyboard and a gamepad, each able to do all of it.

## Decided

- The panel is another view of the travel screen's rows, never a second estimator: [D-212](../../../decision-ledger.md#d-212).
- Seen from straight above; the systems to scale, their planets and stations not, since to scale each would be one point.
- A hauled moongate pair is known by its two gates' fares, which every player's snapshot has; nothing was added to the server's view.
- A ship under way is drawn by its journey's leg, half way over a system or a lane while it crosses it, not where it is: the
  snapshot has no share of the way done.
- The panel's keys are its own, not on the controls screen, since they are the arrows and buttons every menu uses.
- Its numbers are best guesses: lanes 7dp apart, a zoom to 16 times the whole map, 900dp a second for the right stick.

**Exit criterion met:** `client_model` makes the map of the stargates scenario, a hauled pair, an opened one and each leg of a journey;
`client_screens` opens the panel, chooses systems by a press, the keys and a gamepad and then stations, sees a journey refused, short of air and set out on, and
finds every mark named in four languages. Looked at on lavapipe at 1920 x 1080 and 2560 x 1440 in English, German and Japanese, and
worked by keys, wheel and drag in a window under Xvfb. The gamepad was tested by its inputs alone, not by a real one.

An expedition's target is still picked from lists, and only the company's first ship is shown.
