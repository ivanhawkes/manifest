---
title: 'Average prices on the market screen'
description: 'Each price against the average of every market'
date: '2026-12-23'
author: Ivan Hawkes
params:
    completionDate: '2026-12-23'
    due: null
    dependencies: null
    references:
        - p3-ft-l111-market-tabs-and-routes
---

The market screen showing, for each good, whether its price here is above or below the average of all its markets.

<!--more-->

**Done when** each good's bid and ask stand beside their averages over every market that trades it, coloured by
which is the better for the player.

## Built (2026-12-23)

- Under each price, its average: the plain mean of the best bids, or the best asks, over every market reported to the
  player, this one included; a market with none on that side adds nothing. It is as old as those reports are, and
  moves as they come (the user's choice), so it needs nothing new from the server.
- Bid and ask are each held to their own average, as one row serves buying and selling: green is the better price
  for the player, a bid above or an ask below, and red the worse, with the difference in percent so that colour
  is not the only sign.
- The *Price reports* tab's market the same. The market's panel is 100 dp wider for it.

**Exit criterion met:** `client_model` works each average out again from the reports and finds goods both dearer and
cheaper; `client_screens` finds each row's percent and average. Seen at 1920×1080 in English and German.
