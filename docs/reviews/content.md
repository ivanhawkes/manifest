# Review: content

Reviewed at `40a81d22`, 2026-12-20, by Sol 6.2 at high effort.

The shipped scenarios validate from both the directory and the pack, and the content suite covers
layering, record round trips and manifest comparison. The priority is to validate stations with
their generated light poles in place, so a layout that passes the build can open in the game.

## Findings

### 6. [bug] [high] The validator accepts station layouts whose light poles stop the host starting

**Fixed 2026-12-20.**

- **Where:** `source/game/content/src/Content.cpp:561` (`CheckDocks`),
  `source/game/content/src/PadPoles.cpp:66` (`WithPoles`),
  `source/game/travel/src/Travel.cpp:2327` (`AttachSpace`), and
  `../jettison/source/engine/dock/src/Docks.cpp:252` (`DefineLayout`, checked at the SDK pin).
- **Now:** Content checks the authored decks and berths. On start-up, Travel adds the generated
  pole boxes and the docks check that layout again. Two non-overlapping pads can pass the first
  check while one pad's poles block the other's approach. The host registers every loaded layout,
  so a single such edit can stop any scenario from opening after the pack has passed validation
  (`source/apps/manifest/CMakeLists.txt:59`, `docs/content.md:32`).
- **Better:** Prepare and check the layout with its pole boxes during content loading, where the
  error can name the layout and its layers. Give the docks the resulting layout through the same
  preparation path and keep the authored layout available to the drawing code. Cover a layout
  with overlapping pole and berth clearance and the same layout spaced far enough to start.
- **Checked:** With the `pole-spacing` overlay under `build/reviews/modules/content/`, the locked
  validator accepted `trading`. The locked `manifest --check-startup` exited 1 in the world phase:
  berth 21 had 0.1 m of headroom and needed 7.6 m. Moving the second pad 5 m farther away in
  `pole-spacing-clear` let the host start. The pole checks at
  `source/game/content/tests/ContentTests.cpp:1015` cover the shipped layouts.
- **Effort:** medium, in content preparation, Travel's layout registration and the content suite.

### 7. [bug] [medium] A scenario cannot seed a queue that teaches its own prerequisites

**Fixed 2026-12-20.**

- **Where:** `source/game/content/src/Content.cpp:1596` (`CheckProjects`),
  `source/game/world/src/World.cpp:146` (`CreateRegion`), and
  `source/game/procurement/src/Procurement.cpp:236` (`Work`). The two projects are defined at
  `data/tuning/balance.yaml:610` and `:620`.
- **Now:** Content checks every queued project's required ranks against the region's starting
  skills. The world runs those projects in list order and records each skill taught before
  advancing the queue. A governor can queue the Smelters' Guild followed by Bronze Metallurgy
  under D-110, but a scenario author has to give the region smelting in advance to seed that
  same sequence. The project then loses its purpose of teaching that region to smelt.
- **Better:** Walk the seed queue in order with a working copy of starting ranks. Check each
  project's prerequisites, facility and supply, then carry a successfully checked teaching
  project's rank forward. Share the prior-rank rule currently assembled in both `CheckProjects`
  and `Procurement::MakeRules` (`source/game/procurement/src/Procurement.cpp:1435`).
  Accept Guild then Bronze, refuse the reverse, and explain the queue rule at `docs/content.md:369`.
- **Checked:** The locked validator refused the `seeded-project-queue` overlay under
  `build/reviews/modules/content/` at Bronze's missing `SkillSmelting`. The procurement case at
  `source/game/procurement/tests/ProcurementTests.cpp:1680` queues both in play and checks the Guild
  teaching smelting before Bronze becomes the head. That case was read during this review.
- **Effort:** small, in seed validation, the shared prerequisite rule and the content suite.

## Looked at and sound

- The locked `clang-debug` build validated all three scenarios and matched their directory and
  pack manifests. The locked `content` CTest suite passed with `-j 24`, all 25 cases in 21.93 seconds.
- All five previous fixes are present. The loader checks starter and grant supplies in their mode,
  keys routes by system as well as body, checks every galaxy and uses the registry's recorded layers.
  The host validator and Trade registration use the same fixed-step market conversion.
- The content suite checks authored selection order, price text, round trips for all definition
  types and manifest comparisons when an unselected record changes.
