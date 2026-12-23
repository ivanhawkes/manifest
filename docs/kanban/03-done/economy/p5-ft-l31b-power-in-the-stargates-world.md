---
title: 'Power in the stargates world'
description: 'Fuel and turbines sold, power on the screens'
date: '2026-12-23'
author: Ivan Hawkes
params:
    completionDate: '2026-12-23'
    due: null
    dependencies: null
    references:
        - p5-ep-l31-the-power-grid-and-the-ai-economy
---

Power in the world people play: fuel and turbines sold, regions that use them, and a region's power on the screens.

<!--more-->

The second step of [L31](../../00-epics/economy/p5-ep-l31-the-power-grid-and-the-ai-economy.md). **Done when** a region with no power electrifies with no
player, `stargates` traders haul the fuel, and a player sees each region's power.

## Built (2026-12-23)

- In `stargates`, the six ruined advanced regions start with electrification and three gas plants each. Turbines are made
  at Fensalir and Nidaros (`RecipeTurbines`), gas at Gimle and Himinbjorg, and coal at Brokkr and Jotunheimr.
- A governor choosing a plant counts sixty days of its fuel with its goods, and passes over one whose fuel its venue does
  not trade ([power](../../../economy.md#power)).
- Electrification needs smelting and construction at rank 4, so the undeveloped regions climb first.
- Each powered region's figures on the client's Regions screen, in all four languages, in the console and in
  `manifest-traders`' report.

## Decided (best guesses, for the user's review)

- **Coal stays where it is dug.** A tote is worth some 15 credits, too little for a ship to carry.
- **Gas burns at 2 totes a megawatt a day,** down from 6: 22 regions at 6 would need more ships than their food does.
- **`trading` has no power.** It stays the small world the suites measure.
- **The later plants and their goods** are a card of their own,
  [L31e](../../01-to-do/economy/p5-ft-l31e-the-later-power-plants.md).

**Exit criterion met:** `fixture_power`'s second case has a region with no power learn electrification, build its first
plant and run it within 21 days, served by the world's own traders. In `manifest-traders` on `stargates`, 15 established
ships over six days hauled gas from both wells to the powered regions, each of which had all the power it drew at every
day's end. To day four the world fared as it did without power: health 98.7 against 98.9 and happiness 87.4 against 87.3.

**Not seen there:** a `stargates` region finishing electrification. After six days the furthest had 10 of its 13 totes, its
tenders filling about as slowly as the ranks' do.
