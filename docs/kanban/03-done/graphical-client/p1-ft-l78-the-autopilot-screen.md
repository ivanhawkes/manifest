---
title: 'The autopilot screen'
description: 'Each ship''s automatic settings on one screen'
date: '2026-12-08'
author: Ivan Hawkes
params:
    completionDate: '2026-12-08'
    due: null
    dependencies: null
    references: null
---

Each ship's automatic settings on one screen of the graphical client: the least margin it trades for, its fuel
burn and the rest ([D-135](../../../decision-ledger.md#d-135), the user's, 2026-12-08).

<!--more-->

**Done when** a player sets any of their ships trading on its own from the graphical client, with its least
margin, profit target, loss allowance, thrust, refuelling and contracts, here and on a server, in every
language the client ships.

**Done 2026-12-08.** The client's `autopilot` screen lists each ship with its standing policy: trading on its own,
least margin, least profit, loss allowance, thrust and tenders, in English, French, German and Japanese. Changes
are kept on the screen until *Apply* sends them together (`ClientModel::AdjustAutopilot`, `ApplyAutopilot`), so
no press is lost while the last is unanswered over a connection. Refuelling is its own command, sent as its button
is pressed. The snapshot does not hold the refuelling switch, so the screen cannot show which it is.
`client_screens` presses the buttons and finds the policy in the world.
