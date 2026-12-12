---
title: 'Strikes and a minimum wage'
description: 'Wages forced up, as they are'
date: '2026-12-13'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
    due: null
    dependencies: null
    references:
        - p1-ft-l91-a-poor-regions-income
---

Wages forced up, as they are: by a strike, or by a minimum wage a region's government sets.

<!--more-->

**Done when** a region's workers strike against an employer whose goods sell far above what it pays them and win a
rise, and a governor's minimum wage raises what every employer there pays.

## The user's (2026-12-13)

- **Wages stay fixed as prices rise.** Real companies don't share profits with their employees as their prices
  increase; wages have to be forced up, often by strikes or by a higher minimum wage set by law.
- **A region whose goods nobody buys** stagnates until a trader opens a route for them: gameplay, not a fault.

**Done 2026-12-13** ([D-178](../../../decision-ledger.md#d-178),
[wages forced up](../../../economy.md#wages-forced-up)). In the `trade` suite a region's unhappy workers strike against
an employer gaining more than its share over their wages, do no work and draw no wages for the strike, and come back
for a tenth more on every batch begun after, strike again to the most and then never, while happier ones and those of
a fairer employer do not; and a governor's minimum wage raises the next batch's bill, the workers' own winnings are
paid where they are more, and an employer a credit short begins nothing. `company` raises an extraction project's
wages by it. A strike saved, loaded and stepped ends on the hash a fast-forwarded one does.

Built: `Production::wageBps`, `strikeEndsStep`, `recentGains` and `recentWages`, `Region::minimumWageBps`,
`Trade::SetMinimumWage`, the console's `wage`, and the client's regions screen showing the wage paid, the strike and the
minimum, the governor's to move by five percent. Four pinned hashes and the company replay's moved by the saved bytes
alone: with the new fields left out of the save, every old pin held.

## What remains

Nothing: the governors no player directs set theirs, and strikes are logged, in [L96](p0-ft-l96-governors-minimum-wage-strikes-logged.md).

## Why

The game shows how greed hits lifestyle, income and happiness: an employer keeping its gains until its workers or
their government force a share of them is that lesson.
