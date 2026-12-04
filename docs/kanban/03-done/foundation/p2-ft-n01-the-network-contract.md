---
title: 'The network contract'
description: 'Transport, authentication and protocol'
date: '2026-11-20'
author: Ivan Hawkes
params:
    completionDate: '2026-11-20'
    due: null
    dependencies: null
    references:
        - p2-ep-s4-the-network-and-stage-4-trading
---

Select the bounded transport/authentication/protocol contract and map missing reusable SDK
facilities; keep principal identity, game authorisation and admin rights distinct.

<!--more-->

**Done 2026-11-20**, [network
contract](../../../history/gameplay-and-server-plan.md#network-contract-n01-2026-11-20).

**Must complete first:** A07

## Record

The user selected the transport, the credential and the encryption plan
([D-079](../../../decision-ledger.md#d-079) to [D-081](../../../decision-ledger.md#d-081)): ENet
over UDP rather than TCP, because Manifest will also have variants played as real-time space combat;
bearer tokens the server CLI issues; plaintext until libsodium encryption, which blocks hosting
outside a trusted network. The [network
contract](../../../history/gameplay-and-server-plan.md#network-contract-n01-2026-11-20) records the
handshake, encoding, sessions and snapshots, and maps each mechanic to Jettison's provision. Its
gaps are the `net` module on ENet, the handshake, bearer tokens, framing and limits, and snapshot
replication, all for N02. Request admission and unattended stepping need none. No code changed.
