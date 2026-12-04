---
title: 'The console''s missing commands'
description: 'Policies, founding, fees and refuelling'
date: '2026-11-27'
author: Ivan Hawkes
params:
    completionDate: '2026-11-27'
    due: null
    dependencies: null
    references: null
---

The console's missing commands: standing policies (`Manifest.Policy.Set`), founding
(`Manifest.Company.Found`), station fees and refuelling (`SetFees`, `SetRefuel`), and tenders, bids
and projects (`Manifest.Procurement.*`); and `observe` printing the whole snapshot.

<!--more-->

**Done 2026-11-27**: `policy`, `refuel`, `fees`, `found`, `tender`, `project` and `development`
queue each command as `cargo` does, hosted and connected, and `observe` prints a ship's fuel, policy
and job, a company's sealed bids, the tenders and the regions with their queues and development
policies ([the console](../../../console.md#the-commands)). The `console` suite plays each as text,
a governor founding a region and tendering for its project, a company bidding, replacing and
withdrawing, and holds the view's every part.
