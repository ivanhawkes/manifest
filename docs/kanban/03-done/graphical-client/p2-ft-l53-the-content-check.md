---
title: 'The content check'
description: 'The client''s content checked against a server''s'
date: '2026-11-28'
author: Ivan Hawkes
params:
    completionDate: '2026-11-28'
    due: null
    dependencies: null
    references: null
---

The content check.

<!--more-->

**Done 2026-11-28**: Manifest's world moved under `defs/` (`defs/<kind>/`, `defs/scenarios/`,
D-124), so `Host::DescribeWorldContent` lists the package and `Host::WriteServerPack` keeps its defs
and `mod.yaml` alone (`host`); a server's overlays mount as `mod:<identifier>`, as the shell mounts
a mod; the welcome carries the server's world content (`Host::EncodeWorldContent`, no protocol
bump), and `Remote::Client` (`Hold`, `Refused`) refuses a server of other content naming the package
(`Host::ContentDifference`), in the graphical client's status line (`manifest.closed.content`, four
languages) and the console (`Disconnected from <endpoint>: <difference>.`); `remote`, `console`,
`client_model` refuse it, `client_serve` plays as before, sanitised too. No hash pin moved.
