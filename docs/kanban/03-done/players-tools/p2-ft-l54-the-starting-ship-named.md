---
title: 'The starting ship named'
description: 'Named as its player founds the company'
date: '2026-11-28'
author: Ivan Hawkes
params:
    completionDate: '2026-11-28'
    due: null
    dependencies: null
    references: null
---

A new player names their starting ship as they found their company (D-123).

<!--more-->

**Done 2026-11-28**: `Company::Provision` carries the ship's name; the ship saves it
(`World::Ship::displayName`) and `Query::ShipView` carries it, over the network too. The handler
trims both names of spaces and refuses each `NameEmpty`, `NameTooLong` (over `kMaxNameCodePoints`,
32 code points) or `NameNotPrintable` (not UTF-8, or a control character); the company's name had no
checks before. A ship no player names takes `DefaultShipName`'s, its company's name and numeral: NPC
traders' (`Nia Freight 1`), a claimed grant's, and the console's `provision` with no ship name. The
client's start screen gains the ship's field, `found <company name> <ship name>`, and the company,
flight and service screens show a ship by its name, in four languages. Exit criterion met:
`client_serve` founds "Ada Freight" and "Long Shot" with `found` and reads the ship's name on the
company screen before and after the server's restart; `client_screens` through the start screen;
`company` refuses an empty, too long and unprintable name of either, naming why. The refusal's bound
is the rule's (`kMaxNameCodePoints`), filled into the four tables' words. Five world hash pins
moved, bytes alone.
