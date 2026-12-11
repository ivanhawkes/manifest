# Review: progression

Reviewed at `875b53b`, 2026-12-11, by Sol at high effort.

The shipped tree is consistent, and the sandbox suite covers spending, tier limits and rival choices. The
most valuable change is to validate all the prerequisites of each skill together, so authors find impossible
branches before play.

## Findings

### 1. [bug] [medium] Validation accepts branches that require mutually exclusive skills

- **Where:** `source/game/progression/src/ProgressionManager.cpp:162` (`Validate`), `:249`
  (`IsNodeLockedOut`) and `:308` (`TryUpgrade`). The whole tree and each mode go through `Build` at
  `source/game/content/src/Content.cpp:292` and `:1324`.
- **Now:** `Validate` compares a node's exclusive group only with each immediate prerequisite's group.
  Add Cargo Insurance as a prerequisite of Fencing Network and the tree still loads. Insurance needs Trade
  Tribunal, which needs Admiralty Warrant. Buying the warrant permanently blocks Fencing Network. A skill
  outside the group is also impossible if two branches require different members of the same group.
  The shipped links are in `data/skill-tree/trade.yaml:39` and `:56` and `data/skill-tree/law.yaml:59`.
- **Better:** After checking links and cycles, walk each skill's prerequisite closure including the skill
  itself. Track one distinct skill per exclusive group and report the first conflict with the group and
  both skill IDs. Cover a rival reached through a chain and a skill that joins two rival paths. Allow
  two paths to share the same prerequisite and keep each rival on its own otherwise reachable branch.
- **Checked:** The locked `manifest-validate` accepted `indirect-rival` and `joined-rivals` under
  `build/reviews/modules/progression/` and refused the `direct-rival` control. Traced the purchase guard
  and checked that each shipped skill's prerequisite closure is consistent. The case at
  `source/game/progression/tests/ProgressionTests.cpp:115` covers a direct rival only.
- **Effort:** medium, in the graph validator, progression tests and a content overlay test.
- **Fixed 2026-12-11** (`ValidateSkillGraph` walks each skill's prerequisites depth first and refuses a skill whose closure, itself included, reaches two members of one exclusive group, at the skill that joins them, with tests for a chained rival, a joining skill, shared prerequisites and a content overlay).

### 2. [structure] [medium] Content rebuilds the skill graph to recover error locations

- **Where:** `source/game/progression/src/ProgressionManager.cpp:85`, `:140` and `:162` (`RegisterNode`,
  `Build`, `Validate`) and `source/game/content/src/Content.cpp:251` (`CheckSkills`). `Checker::Require`
  attaches a single record's path and layers at `source/game/content/src/Content.cpp:128`.
- **Now:** Content repeats the skill ID, tier cap, tier cost and prerequisite checks to attach the file
  and field. The cost rules already differ: `CheckSkills` requires one point, and `RegisterNode` accepts
  zero. For failures reported by `Build`, content computes prerequisite closures and builds them again
  to guess which file to blame. A cycle can be reported against a base file while the overlay that added
  the closing link is absent from the diagnostic.
- **Better:** Give progression one graph validator that returns the offending input record and field,
  with the participating records for cycles and conflicts. Let content map those records to paths and
  layers, keeping registry-name, age and effect checks at that boundary and preserving the authored
  minimum cost of one. Use the same validator to build the sandbox tree and validate mode selections.
  Make single-node registration private and exercise its checks through `Build`.
- **Checked:** The `cycle-origin` scratch overlay made Habitat Domes require Closed Life Support Loop.
  `manifest-validate` found the cycle and named only `skill-habitat-closed-loop.yaml` and its `manifest`
  layer. The existing content test at `source/game/content/tests/ContentTests.cpp:597` checks the first
  record named in a cycle. Searching `RegisterNode` in both trees found only `Build` and the unit tests.
- **Effort:** medium, across progression, content's error reporting and their suites.
- **Fixed 2026-12-11** (`ValidateSkillGraph` returns the offending record, field and every record behind it, `Build` uses it and `RegisterNode` and `Validate` are gone, and `CheckSkills` keeps only the age, registry-name, effect, grid and one-point cost checks and names each record of a cycle or conflict with its layers).

### 3. [dry] [medium] The sandbox checks every successful purchase twice

- **Where:** `source/game/progression/src/ProgressionManager.cpp:268`, `:308` and `:357`
  (`UpgradeBlockReason` and both `TryUpgrade` overloads). The live caller is `CommandUpgrade` at
  `source/tools/console/ManifestConsole.cpp:950`.
- **Now:** The two paths repeat the node, tier, rival, prerequisite and funds checks. The console invokes
  the text overload, which runs both copies every time a purchase succeeds. A change to one copy can
  alter which refusal the player sees or cause the two entry points to disagree.
- **Better:** Evaluate an upgrade once. Have `TryUpgrade` return the outcome and the detail needed to
  explain a refusal, such as the first missing prerequisite. Debit and raise the tier after the check
  succeeds. Use that outcome for the console message and the tests, and remove `UpgradeBlockReason`
  and the generic `DescribeUpgradeResult` fallback from the public API.
- **Checked:** Searched `TryUpgrade`, `UpgradeBlockReason` and `DescribeUpgradeResult` in Manifest and
  Jettison. The latter two have only local and test callers, and the enum overload's external callers
  are in `source/test/DataTests.cpp:818`. Neither kanban has work depending on the extra entry points.
- **Effort:** small, in progression, the console command and the progression and data suites.
- **Fixed 2026-12-11** (`TryUpgrade` checks once and returns an `UpgradeOutcome` of the result and the refusal's reason, which the console prints, and `UpgradeBlockReason`, the text overload and `DescribeUpgradeResult` are gone).

## Looked at and sound

- The locked `clang-debug` build and `progression` suite passed. The suite ran 13 cases and 90 assertions.
- Sorted skill IDs give stable display and cycle paths. Tests cover resource debits, unchanged state on a
  refused purchase and continued upgrades for the chosen rival.
- A console reload builds a fresh tree before replacing the session
  (`source/tools/console/ManifestConsole.cpp:698`). The console tests cover a failed reload with a
  purchased tier and spent resources.
- Cycle text uses the pinned SDK's `Core::Join`. `company` checks a ship's fitted set with its own hull
  and effect constraints at `source/game/company/src/Company.cpp:175`.
