---
title: 'Stripped release binaries'
description: 'Stage 5''s loose ends, the third part'
date: '2026-11-28'
author: Ivan Hawkes
params:
    completionDate: '2026-11-28'
    due: null
    dependencies: null
    references: null
---

Stage 5's loose ends, the third part: stripped release binaries, their debug files kept.

<!--more-->

**Done 2026-11-28**: a served test's crash reports under its own state directory, never the real
home's; every distributed program links with a SHA-1 build ID (`manifest_distributed`);
`scripts/stage-bundle.sh` keeps each one's debug file as
`debug-<bundle>/.build-id/<xx>/<rest>.debug`, packed beside the bundle as `debug-<bundle>.tar.gz`,
and strips it (`objcopy --strip-all`); `manifest --serve` installs Jettison's crash handler, reports
in `$XDG_STATE_HOME/manifest/crashes`. Met: the staged programs have no `.debug_*` or `.symtab` and
keep their build IDs, equal to the debug files'; `test-bundle.sh host` passes on the stripped
bundle; bundle_smoke, packaging, bundle_fresh_home, cli_*, token_*, validate_*, distribution pass in
clang-debug (31) and clang-release (32); a SIGSEGV of the stripped server under `env -i` with no
addr2line wrote a report that symbolise-crash.sh named against the debug tarball as the unstripped
binary names it; restaging gave the same bytes for both tarballs.
