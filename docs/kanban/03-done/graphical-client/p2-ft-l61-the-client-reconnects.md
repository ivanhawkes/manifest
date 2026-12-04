---
title: 'The client reconnects'
description: 'Requests kept until heard complete'
date: '2026-11-28'
author: Ivan Hawkes
params:
    completionDate: '2026-11-28'
    due: null
    dependencies: null
    references: null
---

The graphical client reconnects.

<!--more-->

**Done 2026-11-28** (client-plan, after L52; D-126): the model keeps each request until heard
complete or refused, numbers them from the first welcome, dials a connection lost after a welcome
(closed, timed out, shut down; `Remote::Redials`, now shared with the console) again with the same
token at most once a second (`kRedialInterval`), shows `manifest.reconnecting` in the status line
(en, fr, de, ja), and once welcomed sends what it kept, oldest first, under the first sequences; the
ledger answers them, no second deduplication. A refused request is not resent; a refused connection,
or a dial that cannot be made, stops and says why. Met: `client_model` over an in-process server
restarted on its port resends a buy whose completion was lost and it runs once (held once, credits
once, the ledger at 4), sends a request made while reconnecting once back, drops a refused one, and
does not redial a server that no longer takes the token (`BadCredential`); client_serve, console,
remote, host pass; clang-debug ctest 69/69.
