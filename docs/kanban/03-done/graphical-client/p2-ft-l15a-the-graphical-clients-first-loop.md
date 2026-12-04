---
title: 'The graphical client''s first loop'
description: 'The first loop played in the client'
date: '2026-11-27'
author: Ivan Hawkes
params:
    completionDate: '2026-11-27'
    due: null
    dependencies: null
    references: null
---

The graphical client, playing the first loop.

<!--more-->

**Done 2026-11-27**: `manifest_client` hands Manifest's `Host::Game` (`Host::MakeGame`) to
Jettison's shell, which starts it through its own session over the engine's assets; `ClientModel`
makes the screens from `Query::Observe` and sends the console's payloads through `Requests::Admit`;
RmlUi screens for the start (name and provisioning), the company, the market (buy, sell, load,
unload, cancel), travel (destinations, the thrust slider and the acceleration in g, D-107), the
flight panel and service (refill, replace, refuelling); a journey fast-forwarded 4 ms a frame; the
client's section in the shell's saves ([the graphical client](../../../client.md)). The
`client_model` suite plays the first loop, Ore to Brine, through the model; `client_screens` loads
every screen with no problem; `client_smoke` runs the engine's render test offscreen, provisioning
and buying through the screens. The galaxy panel, the shipyard and fleet screens, looks, server play
and the other three languages are open in the [roadmap](../../README.md#the-graphical-client).

**Must complete first:**
[J30](../../../../../jettison/docs/kanban/03-done/network-and-scripts/p2-ft-j30-the-shell-started-through-a-session.md)
