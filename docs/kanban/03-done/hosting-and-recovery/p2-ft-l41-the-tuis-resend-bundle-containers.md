---
title: 'The TUI''s resend, bundle containers'
description: 'Stage 5''s loose ends, the last two'
date: '2026-11-28'
author: Ivan Hawkes
params:
    completionDate: '2026-11-28'
    due: null
    dependencies: null
    references: null
---

Stage 5's loose ends, the two parts left after L41c: the TUI's resend and the bundle's container
runs.

<!--more-->

**Done 2026-11-28**: the console and the TUI keep each request until heard complete or refused, dial
again after a lost connection (closed, timed out, shut down) with the same token, and send what they
kept under their first sequences; the server's ledger answers an admitted sequence as that request,
so nothing runs twice (D-125; no new deduplication, the ledger's was already there). CI smoke-tests
the bundle in `ubuntu:24.04` and `debian:13` containers, a step each after the host run. Met: the
`console` suite resends a buy whose completion was lost and it runs once (one order, credits held
once, the ledger at 5), resends a queued but unrun request once, sends one made while the connection
was lost after reconnecting, and does not resend a refused one; `test-bundle.sh` passed on host,
`ubuntu:24.04` and `debian:13` locally on a bundle staged from b98c8ba.
