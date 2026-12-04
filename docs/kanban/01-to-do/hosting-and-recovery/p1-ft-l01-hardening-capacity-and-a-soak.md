---
title: 'Hardening, capacity and a soak'
description: 'A server ready to host for the public'
date: '2026-11-25'
author: Ivan Hawkes
params:
    completionDate: null
    due: null
    dependencies: null
    references: null
---

Deployment hardening, capacity profiling and an unattended soak, so a server can be hosted for the
public.

<!--more-->

**Done when** the supported persistent service is assessed: a measured capacity, a soak run
unattended, and the security a public host needs.

## Must complete first

Settle the operating platform, the security and the measured release limits. Encryption is in: every
connection sealed to the server's key, Jettison's
[J01](../../../../../jettison/docs/kanban/03-done/network-and-scripts/p2-ft-j01-encryption.md)
([D-081](../../../decision-ledger.md#d-081)).

**Plan:** [Server](../../../server.md)
