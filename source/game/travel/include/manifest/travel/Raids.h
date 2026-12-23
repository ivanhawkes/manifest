#pragma once

#include <entt/entt.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

#include <jettison/sim/SimWorld.h>

#include <manifest/content/Definitions.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Identities.h>
#include <manifest/world/State.h>

namespace Manifest::Travel
{
// Raiders, and the insurance of cargo against them (L23, D-195; docs/travel.md, "Raiders"), in a
// scenario with raids: none in any other, where there is no insurer either.

// The chance, in basis points, that a cruise with cargo worth that many credits aboard is raided.
int RaidBps(const Content::RaidTuning &tuning, std::int64_t worth);

// The premium, in whole credits, for goods of that value over that many cruises at the chance of a raid
// on each, the insurer holding that much: the loss to be expected of what it would pay, loaded
// (Content::InsuranceTuning), at least 1; 0 for goods worth nothing.
std::int64_t PremiumOf(
    const Content::TuningDefinition &tuning, std::int64_t value, int raidBps, std::size_t cruises,
    std::int64_t held);

// A journey of that many cruises as raiders and the insurer see the ship now: the chance it is raided
// on the way, in basis points, by the cargo and freight aboard; and what a cover would hold and cost,
// the company's own cargo at its value where the ship is docked, none for a ship not docked, with no
// cargo or where there is no insurer. A shipper's goods are covered by their contract's bond, not by
// this.
struct Underwriting
{
	int raidBps{0};
	std::vector<World::CoveredLot> cover;
	std::int64_t premium{0};
};

Underwriting Underwrite(
    const Jettison::Sim::SimWorld &world, const World::Identities &identities, const Fleet &fleet,
    entt::entity ship, std::size_t cruises);

// A cruise ended: raiders met on it or not, drawn from the step and the ship. A raid takes a share of
// the totes aboard, one at least, from each lot and freight contract alike, records them on the
// journey, and adds what the ship's cover pays for them to its claim.
void Raid(Jettison::Sim::SimWorld &world, const Fleet &fleet, entt::entity ship);

// Pays the ship's claim to its company as far as the insurer's account goes, the rest still owed. Gives
// the credits paid.
std::int64_t PayClaim(
    Jettison::Sim::SimWorld &world, const World::Identities &identities, entt::entity ship);
} // namespace Manifest::Travel
