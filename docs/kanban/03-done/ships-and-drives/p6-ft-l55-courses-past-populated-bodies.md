---
title: 'Courses past populated bodies'
description: 'Checked against every body under thrust'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: '2026-12-24'
    due: null
    dependencies: null
    references: null
---

Courses past populated bodies under thrust: a cruise's course checked against every populated body
it passes while its drive thrusts, not only the bodies about its two ends, kept outside each one's
sphere as the ends' are.

<!--more-->

**Done when** a course whose line passes a third populated body under thrust is kept outside its
sphere, or refused as the ends' are, tested in the `space` and `travel` suites.

**Plan:** [Ships plan](../../../ships-plan.md#the-radius-about-populated-bodies),
[travel](../../../travel.md#the-fuel-a-leg-burns)

**Built** ([cruising](../../../space.md#cruising)):

- A drive with a radius about populated bodies keeps the sphere above every one of the system
  (`Travel::ExclusionOf`), so admission, the clearing ship's preparation and a cruise started by hand
  all check the one list.
- `Space::SettleCruise` checks each where the body then is, as it checks the ends'. Where the drive
  would thrust in a planet's or a moon's that neither end lies in, the course is plotted round the sphere
  as it is round the solid bodies, within the same four rounds, and refused `InsideRadius` after them.
- Coasting through a sphere stays allowed, and leaves the course as it was.

**Decided** ([D-203](../../../decision-ledger.md#d-203)): an override lights within the spheres it is
fined for, those its ends lie in, and goes round any other populated body's, unfined. The planner
already widens each body by its motion between two samples, some hundreds of thousands of kilometres
mid-course, so what the check mostly catches is a populated moon of either end's planet.

**Left as it was:** a policy's estimate does not settle a course, as the ships plan had said it does: a
carrier's settlement takes some thousands of times an estimate's time. The spheres about the stations
of a third body are not kept.

**Exit criterion met:** in `space`, a pulse ship passing a populated moon of Phestos's under thrust came
to 22,954 km of it on the course round the moon alone, and to 110,418 km, outside its 101,700 km, on the
course kept from it; it is refused with no rounds, and coasts through on the course it had. In `travel`, a
hosted pulse ship's journey goes round the moon, overriding or not, and is fined for its ends alone.
