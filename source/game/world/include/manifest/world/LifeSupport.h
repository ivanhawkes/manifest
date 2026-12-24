#pragma once

#include <algorithm>
#include <limits>
#include <span>
#include <vector>

#include <entt/entt.hpp>

#include <manifest/content/Content.h>
#include <manifest/effects/EffectTypes.h>
#include <manifest/world/State.h>


// What a ship's fitted systems make of its hull's life support, and what any fitted add to a stat. The
// simulation, the policy's estimates and the readouts all read these, so that they cannot disagree
// (D-202).
namespace Manifest::World
{
// What the fitted systems alone, a ship's or a station's upgrades, add to the stat, over any hull's
// own; a system of no skill the game mode has adds nothing (a purchase and a load refuse it).
double Added(
    const Content::ContentSet &content, std::span<const Fitting> fitted, Core::EffectStat stat);


// The capacities of the ship's oxygen tanks, in kilograms: its hull's bank, its endurance lengthened by
// the days its Life Support adds (Content::TanksOf); none for a hull with no bank.
std::vector<double> OxygenTanks(
    const Content::ContentSet &content, const Content::ShipClassSpec &hull,
    std::span<const Fitting> fitted);


// The share of its occupants' oxygen and scrubbing the ship takes from its own tanks and cartridges:
// 1, less what its algae recycler supplies (lifeSupport.recyclerShares).
double DrawShare(const Content::ContentSet &content, std::span<const Fitting> fitted);


// The days a ship's own oxygen, and its own cartridges, keep its occupants and its passengers: without
// end for a hull that carries no one or authors none of them, and 0 only once the last is drawn.
struct Air
{
	double oxygenDays{std::numeric_limits<double>::infinity()};
	double scrubbingDays{std::numeric_limits<double>::infinity()};

	double Days() const
	{
		return std::min(oxygenDays, scrubbingDays);
	}
};

Air AirOf(
    const Content::ContentSet &content, const Content::ShipClassSpec &hull,
    std::span<const Fitting> fitted, const LifeSupport &lifeSupport, std::uint32_t passengers);

// The people who breathe a ship's air: its hull's occupants and the passengers aboard (L121).
int PeopleAboard(const entt::registry &registry, const Content::ShipClassSpec &hull, entt::entity ship);

// The ship's (World::Ship), without end for one with no life support.
Air AirOf(const entt::registry &registry, const Content::ContentSet &content, entt::entity ship);
} // namespace Manifest::World
