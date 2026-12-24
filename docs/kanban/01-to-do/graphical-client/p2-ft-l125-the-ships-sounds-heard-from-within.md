---
title: 'The ship''s sounds, heard from within'
description: 'What reaches the pilot, and a silent vacuum'
date: '2026-12-25'
author: Ivan Hawkes
params:
    completionDate: null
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
