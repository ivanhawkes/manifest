---
title: 'Governors'' minimum wage, strikes logged'
description: 'Minimum wages set by AI and NPC governors'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
    due: null
    dependencies: null
    references: null
---

The governors no player directs set their regions' minimum wages, and every strike's start and end is logged; the
user's request, 2026-12-13, on [L93](p2-ft-l93-strikes-and-a-minimum-wage.md).

<!--more-->

**Built.** `Trade::SteeredMinimumWage`, run as each day ends for the AI's governors and the NPCs', from
`economy.minimumWage` in `balance.yaml` ([D-181](../../../decision-ledger.md#d-181),
[wages forced up](../../../economy.md#wages-forced-up)); and the activities `strike` and `strike-ended`
([the activity log](../../../persistence.md#the-activity-log)).

**Decided.** The minimum follows what the employer can pay: it rises only while it gains twice its wages, and falls
where it loses money or employs no one.

**Met.** The `trade` suite steers it each way, for the AI and an NPC and never a player's governor, and reads four
strike lines, two starts and two ends, from a region's two strikes.

## What remains

Nothing of this card. A region no one governs, Phestos Highlands in the trading scenario, has no minimum wage.
