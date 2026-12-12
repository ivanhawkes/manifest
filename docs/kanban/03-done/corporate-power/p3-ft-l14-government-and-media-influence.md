---
title: 'Government and media influence'
description: 'Political modelling, once leverage is proved'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-13'
    due: null
    dependencies:
        - p1-ft-l03-ai-regional-control-acquisition
        - p1-ft-l06-resource-concessions-and-colonies
    references: null
---

Broader government and media influence, and political modelling.

<!--more-->

**Done when** one bounded mechanic of influence is selected, built and tested.

## Must complete first

Leverage proved in [L03](p1-ft-l03-ai-regional-control-acquisition.md) to
[L06](p1-ft-l06-resource-concessions-and-colonies.md). Select the mechanic first.

**Plan:** [Planetary plan](../../../planetary-development-plan.md)

## Settled (best guesses, for the user's review, 2026-12-13)

Recorded as [D-173](../../../decision-ledger.md#d-173), which gives the reasons:

1. **The mechanic:** lobbying a government the AI runs to drive its region's people at a quota above the normal
   rate for a term: the one policy an AI governor never sets, so a new lever over a region, and public financing
   rather than a second bribery (paid to the treasury, its effect public, corruption no part of it). Chosen over
   media, exclusive supply contracts and regional debt.
2. **The price:** `company.lobby.perPersonDay` (0.1) a person a day of the term at the most push, its share for a
   lesser one, rounded up, into the region's treasury.
3. **The term:** `termDays` (3); one lobby a region, first come, none renewed while it stands.
4. **Resistance:** ended early at a day's end where the region's happiness is below `resistHappiness` (40).
5. **Protection:** a player's region, or one no one governs, is never lobbied; a lobbied region a player buys
   drops the lobby at the day's end, its quota left to them.
6. **Seen:** the quota by every player, who paid by the payer alone (its activity log); the console sends it, no
   client screen; NPC companies do not lobby.

## Built (2026-12-13)

**Done:** one bounded mechanic of influence is selected, built and tested. As settled
([governance: lobbying a government](../../../governance.md#lobbying-a-government)), with these choices of the
build's:

- `Manifest.Company.Lobby{regionId, companyId, quotaBps}` (`source/game/company/src/Lobbies.cpp`) checks
  everything before it writes; accepted, it pays the treasury, sets `World::Region::quotaBps` and saves a
  `World::Lobbied{companyId, quotaBps, endsStep}` on the region, which a load checks.
- `manifest.lobbies`, after the colonies and before the berths, ends lobbies at a day's last step, in region ID
  order, while any stands; the travel suite pins its place.
- The activity log's `lobby`, `lobby-ended` and `lobby-resisted`; the console's `lobby`.

Tested in `company` (each refusal, the price into the treasury, the quota through its term to its end,
resistance ending it early, a player's purchase ending it and protecting the region, a save and a broken one),
`travel` (the step's order), `host` (the state inventory) and `console`, beside `content`, `world`, `data`,
`query`, `remote`, `procurement`, `policy`, `trade` and every `fixture` suite. The state hash pins in
`company`, `fixture` (twice), `fixture_alone`, `fixture_governance` and `fixture_development` moved: with
`Lobbied` unregistered every one held, so the moves are its new empty storage alone.

Left open (in the [planetary plan](../../../planetary-development-plan.md#l14-influence-over-governments-and-media)):
NPC companies lobbying, a client screen, and the other channels of influence.
