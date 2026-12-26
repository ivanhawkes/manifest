---
title: 'Region supply'
description: 'Regions generated outward as players join'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-26'
    due: null
    dependencies: null
    references: null
---

Region supply: a server launches with a configurable number of generated regions, and as players
join it keeps the share open to founding within a configurable range by generating new ones,
outward, without moving established regions.

<!--more-->

So later joiners can still found a homeworld, and early players get the regions nearest the centre.
**Done when** a server generates regions as the open share falls below its range, and established
regions are unchanged.

**Plan:** [Planetary plan](../../../planetary-development-plan.md#room-for-players-who-join-later),
[D-076](../../../decision-ledger.md#d-076)

## Settled (2026-12-26)

Best guesses, open to the owner's change ([D-076](../../../decision-ledger.md#d-076)):

1. **Open to founding is what `Found` accepts,** a region no one governs. A generated region
   ([L12](../space/p2-ft-l12-a-generated-frontier.md)) was accepted already, but led nowhere: no one lives there, a
   colony was refused where anyone governs, and a port there needs its company's colony. So its founder paid for a
   region they could do nothing with.
2. **The smallest rule that makes it a homeworld:** its founder may settle it by the colony's own commands
   (`StartColony`, `DeliverColony`) while no one lives there, and then build its port. The homeworld keeps its
   government, so no puppet is made, and it stays its founder's if the colony fails. Reaching it still takes a stargate
   pair, its goods and its settlers, as any colony does. Regions generated with people, a station and a lane would be
   easier to found, and are a larger piece not built here.
3. **The range** is a scenario's `openShare`, the regions no one governs over all of them: `stargates`, which the
   servers run, from 0.1 to 0.5. `trading` and `governance` have none and grow by their crowding alone, as before.
   `stargates` starts with one of its 22 regions ungoverned, so it generates from its first interval.
4. **When and how many:** as each `frontier.intervalDays` (7) ends, by the frontier's system and generator, until the
   share is at least the least, `frontier.mostSystems` (2) at most in one interval, a crowded map's among them.
5. **The most bounds the launch alone.** A crowded map grows its system whatever the share, as the user's rule has it
   (L12, [D-167](../../../decision-ledger.md#d-167)).
6. **How far out:** `frontier.edgeLightYears` beyond the farthest system, as L12's.
7. **The launch number** is the server's setting `launchRegions` (0, at most 100), an administrator's request in a new
   world's first step, not part of how the world is first made: a world with no snapshot yet is made again from its
   scenario and journal, and the setting may have changed since.

## Built (2026-12-26)

- **`company`:** `manifest.frontier` measures the share and generates for it; `Manifest.Company.LaunchRegions`
  makes exactly the regions asked for, the last system of no more planets than are left; the homeworld's settling, and
  `Fail` leaving it governed (`Concessions.cpp`).
- **`content`:** `ScenarioDefinition::openShare` and `FrontierTuning::mostSystems`, checked.
- **The server:** `launchRegions` in its settings file ([server](../../../server.md#the-settings-file)), sent once for a
  world at step 0.
- **Nothing new is saved,** so no pin moved.

## Met

In `company_expeditions`: the stargates world generating as its first interval ends and not before, never past its
bound, against the same world with no range, stepped alike: every region, account and stock of that one the same, every
system where it was, what is new holding no money and no goods; the step replayed from the save before it and loaded from
the one after; nothing generated within the range; every open region then governed, more generated and the first system as
it was. The bound met exactly with a range out of reach, crowded and not, and past the most a crowded map growing its one system and no more. A
launch of seven regions exactly, refused a second time, the same from the same seed, stopping at the range's most. A
homeworld founded on a generated world, refused to another player, settled under its own government, kept as its colony
fails and settled again, and its port built and its market open. In `host`: a launched world recovered from its journal
alone. `remote` reads the setting, `content` refuses a range or a bound that breaks its rules, and `cli_serve` launches
a server's world by its settings file, killed and started again.

**Left out:** the client neither founds a homeworld nor offers to settle one; the console does. An abandoned homeworld is
never open again. The range is not measured in a run with players.
