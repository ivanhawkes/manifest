---
title: 'Shipyard and fleet screens'
description: 'The company''s ships'
date: '2026-12-05'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies:
        - p7-ft-l48-buying-and-selling-ships
    references: null
---

Ships are bought and sold in the Stations window, at a Dry Dock
([L48](../ships-and-drives/p7-ft-l48-buying-and-selling-ships.md)). What is left is the fleet.

<!--more-->

**A fleet screen** to list and attach to the
company's ships.

## Built (2026-12-24)

- One chosen ship. `ClientModel::ChooseShip` and `ChosenShip` replace the company's first ship [everywhere](../../../client.md#the-model): the helm and its
  prediction, the cameras, every screen of one ship, the galaxy panel and the ships' skill trees. It is kept by its ID in the
  player's settings.
- [The fleet screen](../../../client.md#the-fleet-screen), `fleet.rml` over `Fleet.h`, by O, the right stick pressed or the navigation: a card for each ship,
  what of it needs the player, *Rename* ([L117](p9-ft-l117-naming-and-renaming-ships.md)) and the way to its screens.
- The choice at the head of the market, travel, service, autopilot, freight, ports, frontier and expeditions screens and at the galaxy panel's side.
- The galaxy panel rings the company's other ships, at their stations or on their ways.
- In the snapshot, two things: the step a cruise or lane ends (`ShipView::legEnds`), and whose the trips are (`tripsOf`), since a
  viewer now names the ship it wants them for (`Burn::shipId`). Nothing of the world's own state changed.

## Decided

- [D-216](../../../decision-ledger.md#d-216). Choosing another ship at the helm lets go of the helm, with no question asked: the screen says so while it is held.
- One setting, not one a server. An ID of another world's names no ship here, and the first is taken.
- Fast-forward passes the chosen ship's journeys alone.
- Numbers, all best guesses: air under 5 days, a tank under a fifth, a hold nine tenths full.
- Fuel is not warned of on a journey, whose burn is already reckoned.

**Exit criterion met:** `client_model` acts with each of three ships in turn, leaves a helm held, asked for or given to the docks, and, over
a server, goes from one ship to another at the helm, is predicted on it, sells it from under its pilot and flies the first again while the third trades by
its policy; `client_screens` opens the screen, chooses by a press, the keys and a gamepad, finds every screen's choice and each card within its
place in four languages; `remote` refuses trips for a ship not the player's. Looked at on lavapipe at 1920 x 1080 and 2560 x 1440 in English, German and
Japanese. The gamepad was tested by its inputs alone, not by a real one.
