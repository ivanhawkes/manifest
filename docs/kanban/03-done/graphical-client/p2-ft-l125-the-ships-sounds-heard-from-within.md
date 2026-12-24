---
title: 'The ship''s sounds, heard from within'
description: 'What reaches the pilot, and a silent vacuum'
date: '2026-12-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-25'
    due: null
    dependencies: null
    references:
        - p0-ft-l124-a-diegetic-cockpit
---

The pilot hears their own ship through its hull and its air, and nothing at all of what is outside it.

<!--more-->

The user's rule, 2026-12-25: ship sounds are diegetic. The engines' rumble is heard inside the ship; another ship's engines,
guns or end are not, in combat or out of it. It is realistic, and rare in science fiction. The game plays no sound today, so
the rule holds from the first one.

## The rule

A sound is played only if it has a way to the pilot:

| Way | What is heard |
| --- | --- |
| The hull | The drive and the thrusters, low and felt more than heard; the clamps closing and letting go; the ship's gear; a knock, a scrape or a hit on **this** ship |
| The cabin's air | The screens' buttons, alarms and warnings, fans and pumps, a voice in the cabin |
| The radio | Traffic control, a call, another pilot |
| None | Other ships, stations, gates, weapons and explosions out in the vacuum: silent |

What is outside is told by the instruments, the light and what it does to the ship. A tug or a station is heard from the
moment it touches the hull, not before.

## What to build first

- The drive and the thrusters as the engine's driven sounds (Jettison's `docs/audio.md`), by how hard each works, dulled as
  by a hull and heavier at a hard burn.
- The clamps, contacts and landings, louder the harder they are; a warning's tone; the cabin's hum, which stops when the
  power does.
- A bus for what is within, and none for what is without: a sound with no way to the pilot cannot be asked for by mistake.

Needs the engine's J21, which comes with the move of Manifest's engine pin to 64c5e29f.

Best guesses, open to the user's change: seen from the camera outside, the player still hears what the pilot hears; within a
station's or a planet's air, sound carries as it does in air; the music and the interface's own sounds are the player's, not
the world's, and are apart from the rule.

**Done when** a flight from berth to berth is heard through the hull alone, another ship passing close by under full burn
makes no sound, a test shows both in the mix's samples, and each bus has its volume in the settings.

**Feature doc:** [the client](../../../client.md).

## Built

**Done 2026-12-25** as [the ship's sounds](../../../client.md#the-ships-sounds) describes. The exit criterion is met in tests on the
mix's samples: a flight from berth to berth is heard through the hull and the cabin alone, the same to the sample from outside as from
the seat; another ship passing 30 m off at full burn changes no sample; and each of the engine's five buses has its volume on the
controls screen, kept in the settings. Not yet heard by the owner, whose ears the levels are guesses for.

Settled on the way:

- **The guard is in the shape of the code:** what is played is made from the noise of the ship flown, which has no field for anything
  outside; and a test refuses a sound definition that names an event of the world, or a file of no way to the pilot.
- **The ship has the effects bus.** The engine's five buses are fixed, and nothing but a ship makes a sound there, so its volume is the
  ship's own. No bus was needed for what is outside, since there is nothing to put on it.
- **Placed at the camera,** so a view from outside hears the seat and no sound leans to a side. That does instead of a
  `minDistance` past the farthest camera.
- **What is felt, not what is fired:** the thrusters are heard by their pushes over 0.1 s, each way against the other.
- **Power** is the pellet magazine's, there being no other in the game.
- **A volume goes from silent to as loud as it was made.** At that, everything at once peaks under full scale.
- **Synthesised by `scripts/make-ship-sounds.py`** with numpy, which the devenv shell has.

**Not in it:** a scrape, a voice or a radio, the ship's gear, sound in a station's or a planet's air, and music. The last three
buses' volumes are there with nothing to play.

**For the engine:** under an auto-dock its steering (`Steering.cpp`, `Turn`) fires a ship's turning jets full one way and full the other on alternate
steps, seen in `Travel::Fired`. It turns the ship as it should, but the jets are drawn firing by it. The sounds are not misled by it.
