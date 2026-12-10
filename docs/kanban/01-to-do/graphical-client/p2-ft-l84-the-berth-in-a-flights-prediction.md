---
title: 'The berth in a flight''s prediction'
description: 'The docks'' lift and clamp predicted on the client'
date: '2026-12-11'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references: null
---

The docks' lift and clamp predicted on the client.

<!--more-->

## What remains

A ship flown on a server is predicted in a client world of its station and itself
([client: flying on a server](../../../client.md#flying-on-a-server)), with no berth in it, so the docks'
lift off a pad and their clamp onto one are pulled back to the server's ship rather than predicted:
about a metre at worst, measured in L81's `client_model` flight at 150 ms each way.

- A `Flight` carries the ship's `Dock::Docking` (its berth by number, `fly`, `feature`) and the
  berth's state (`Dock::Berth`'s `state`, `lapses`, `nearest`); the protocol changes in place.
- `Prediction::Write` puts them on the predicted ship and berth, and takes them off for a `Flight`
  with none; a stage that differs is a correction.
- The clamp's hold on the ship comes back with `Predictor::Correct` as the rest of the state does.

**Done when** the `client_model` flight over the in-process server corrects nothing during the lift
and the clamp that the server's ship did not do differently.

## Why

L81's S7 left it, as not small (2026-12-11): flying in open space is predicted; only the moments the
docks hold the ship are pulled back.
