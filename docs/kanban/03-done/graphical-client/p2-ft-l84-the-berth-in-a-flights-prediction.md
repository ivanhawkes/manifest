---
title: 'The berth in a flight''s prediction'
description: 'The docks'' lift and clamp predicted on the client'
date: '2026-12-11'
author: Ivan Hawkes
params:
    completionDate: '2026-12-11'
    due: null
    dependencies: null
    references: null
---

The docks' lift and clamp predicted on the client.

<!--more-->

**Done 2026-12-11**: the docks' lift and clamp are predicted on the client. The exit criterion is met by
`client_model`'s flight over the in-process server at 150 ms each way, one message in twenty lost:
nothing is corrected once the Flights show the lift, flown hands off, nor once both ships are clamped,
and the predicted ship ends clamped on the server's berth; six runs alike.

Built (Manifest only; the engine needed nothing):

- `Remote::FlightDocking`: a `Flight`'s `docking` is the ship's `Dock::Docking` (its stage, its berth
  by number, 0 while queued, `fly`, `feature`) and its berth's `state`, `lapses` and `nearest`, in
  place at protocol 5.
- `Prediction::Write` takes the predicted ship off its berth (the berth freed, `Docking` and the clamp's
  rails gone, the body dynamic) and puts the Flight's on: clamped by `Dock::Docks::Park` and then put
  where the server's ship is, or the `Docking` and the berth's state written. The clamp's hold comes
  back with `Predictor::Correct` as the rest of the world does.
- A Flight at another stage than was predicted for its step is a correction, as a gap beyond the limits
  is.

Decided:

- A ship queued is kept out of the predicted platform's queue: the predicted world holds no other ship,
  so its docks would give it a berth at once, which the server gives only when one is free. It stays
  queued until a Flight gives it its berth.
- A berth the station does not have, by its number, is taken as none.
- What is still corrected near the berths is the server's ship doing otherwise: the undock and the
  request for a berth, which the client does not predict (one correction each, the motion within the
  limits); a pilot's controls in the lift, which act on the server's ship at the step they land, a step
  or two late (so the suite lifts hands off); and a landing by hand, whose late `Fly`s may clamp the two
  ships a few steps apart (one correction, up to about half a metre). The worst gap at a compared step is
  now that, or a late `Fly` in open flight (0.3 to 0.4 m), rather than the docks.

## Why

L81's S7 left it, as not small (2026-12-11): flying in open space is predicted; only the moments the
docks hold the ship are pulled back.
