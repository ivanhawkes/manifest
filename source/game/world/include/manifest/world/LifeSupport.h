#pragma once

#include <span>
#include <vector>

#include <manifest/content/Content.h>
#include <manifest/world/State.h>


// What a ship's fitted systems make of its hull's life support. The simulation, the policy's estimates
// and the readouts all read these, so that they cannot disagree (D-202).
namespace Manifest::World
{
// The capacities of the ship's oxygen tanks, in kilograms: its hull's bank, its endurance lengthened by
// the days its Life Support adds (Content::TanksOf); none for a hull with no bank.
std::vector<double> OxygenTanks(
    const Content::ContentSet &content, const Content::ShipClassSpec &hull,
    std::span<const Fitting> fitted);


// The share of its occupants' oxygen and scrubbing the ship takes from its own tanks and cartridges:
// 1, less what its algae recycler supplies (lifeSupport.recyclerShares).
double DrawShare(const Content::ContentSet &content, std::span<const Fitting> fitted);
} // namespace Manifest::World
