# Review: progression

Reviewed at `40a81d22`, 2026-12-20, by Sol 6.2 at high effort.

The shipped graph validates and the purchase checks protect the tier and point balance. The most
worthwhile change is to tell the developer which branches an irrevocable rival choice has closed.

## Findings

### 4. [bug] [medium] A rival choice leaves its blocked branches looking reachable

**Fixed 2026-12-20.**

- **Where:** `source/game/progression/src/ProgressionManager.cpp:188` (`IsNodeLockedOut`), `:221`
  (`TryUpgrade`) and `:288` (`Describe`), called by `source/tools/console/ManifestConsole.cpp:1164`
  and `:1182` (`skills` and `upgrade`).
- **Now:** Buy Standing Among The Crews, then Docking Licence. Cargo Insurance still looks like an
  ordinary unbought skill. An upgrade asks for Trade Tribunal, which in turn asks for Admiralty
  Warrant. The warrant is already locked for the rest of the session. Only the warrant's line
  shows the lock, so working out why the branch is closed takes several lookups.
- **Better:** Use the prerequisite walk's required rival members to check a node against the chosen
  member of each group. Share that check between `Describe` and `TryUpgrade`. Name the required skill
  and the rival that closes the branch, while keeping an unmet but reachable prerequisite as a
  separate refusal. Test both outcomes on the shipped insurance branch.
- **Checked:** Traced the shipped links in `data/skill-tree/trade.yaml:39` and
  `data/skill-tree/law.yaml:59` and `:74` through both console handlers. The data test at
  `source/test/DataTests.cpp:822` buys the warrant and checks the direct rivals and the winning branch.
- **Effort:** medium, in the sandbox's graph, purchase and display paths, with a console or data test.

### 5. [resilience] [medium] Rival conflict errors omit the links that introduced the conflict

**Fixed 2026-12-20.**

- **Where:** `source/game/progression/src/ProgressionManager.cpp:33` and `:70` (`GraphWalk::rivals`
  and `Walk`), and `source/game/content/src/Content.cpp:286` (`CheckSkills`).
- **Now:** The walk retains only the rival reached for each group. Content can give layers for the
  skill where the paths join and the two rivals. For example, an overlay making Docking Licence
  require Standing Among The Crews would invalidate Cargo Insurance, whose other path needs the
  warrant via the tribunal. The error would name three untouched records and omit the licence's patch.
- **Better:** Keep the next prerequisite on each path to a rival. On conflict, follow both paths
  from the joining skill and return their records in path order, deduplicated for the list of
  layers. Add an overlay test where the changed link sits between the join and a rival.
- **Checked:** The locked validator refused the existing `indirect-rival` overlay and named fencing
  and the warrant, omitting the intervening insurance and tribunal. The current overlay test at
  `source/game/content/tests/ContentTests.cpp:688` changes the joining skill itself. The licence
  example was traced through `data/skill-tree/trade.yaml:25` and `:39`.
- **Effort:** medium, in the graph diagnostic and its content overlay test.

### 6. [dry] [medium] Content repeats prerequisite checks and builds a throwaway sandbox tree

**Fixed 2026-12-20.**

- **Where:** `source/game/content/src/Content.cpp:280` and `:1570` (`CheckSkills` and
  `CheckGameModes`), and `source/game/progression/src/ProgressionManager.cpp:111` and `:143`
  (`ValidateSkillGraph` and `Build`).
- **Now:** Content checks every prerequisite ID with the registry and then the graph validator checks
  it again. Both report the same field and missing ID. Mode validation also resolves the mode's goods
  and constructs a progression manager, although it only needs to check the selected skill graph.
- **Better:** Let the graph validator handle missing prerequisite IDs for the whole set and for mode
  selections. Use the same skill resolution for mode validation and load, and call the validator
  directly for the mode. Keep the registry's ID-to-filename rule and content's one-point minimum.
- **Checked:** `LoadDefinitions` at `source/game/content/src/Definitions.cpp:700` already enforces
  the filename rule for skills. Followed the two link checks and the temporary manager in
  `CheckGameModes`. The tests at `source/game/content/tests/ContentTests.cpp:659` and `:697` cover
  an unknown skill and a mode leaving out a known prerequisite. Searches in both trees found
  no other production caller that constructs a manager for validation alone.
- **Effort:** small, in content's skill resolution and mode error reporting.

## Looked at and sound

- The locked `clang-debug` build passed, including validation of all three scenarios from the staged
  directory and pack. CTest at `-j 24` passed `progression` (16 cases, 97 assertions), `content`,
  `console` and `data`.
- The locked validator refused both the existing indirect and joined rival overlays. It also
  named the layer on the record that closed the earlier habitat cycle.
- One purchase path checks the tier cap, prerequisites and resources before changing the state.
  The suite covers refusals leaving the balance alone and a chosen rival taking its next tier.
- Display order is stable. The console suite confirms a failed reload preserves a spent resource
  pool and the generated world.
