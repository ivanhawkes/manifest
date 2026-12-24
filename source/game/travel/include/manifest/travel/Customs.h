#pragma once

#include <entt/entity/fwd.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/sim/SimWorld.h>

#include <manifest/command/Requests.h>
#include <manifest/content/Content.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Identities.h>
#include <manifest/world/State.h>

namespace Manifest::Travel
{
// Customs (L120, D-214; docs/travel.md, "Customs"): a station searches a ship that docks with
// contraband aboard, which is what a polity whose law holds there (World::LawsAt) bans, or licenses
// when the ship's company holds a licence of none of them.

// The contraband aboard for the venue, by item: the company's own cargo, but what it still owes a
// tender there, and the freight it carries for others. A ban counts from the step given or before it.
struct Contraband
{
	std::vector<World::Lot> cargo;
	std::vector<World::Lot> freight;

	bool Empty() const
	{
		return cargo.empty() && freight.empty();
	}
};

Contraband ContrabandAboard(
    const entt::registry &registry, const World::Identities &identities,
    const Content::ContentSet &content, entt::entity ship, std::string_view venueId,
    std::uint64_t step);

// The chance, in basis points, that a ship of a hull of that many cubic metres is searched with that
// many totes of contraband aboard: 0 with none, a step more for each doubling of either.
int SearchBps(const Content::CustomsTuning &tuning, double cubicMetres, std::uint64_t totes);

// What docking at the venue would risk of the ship setting out now.
CustomsRisk RiskAt(
    const Jettison::Sim::SimWorld &world, const World::Identities &identities, const Fleet &fleet,
    entt::entity ship, std::string_view venueId);

// The ship docked at its journey's venue: searched or waved through, drawn from the step and the ship,
// and either told on its journey (World::Journey::customs); nothing for a ship with no contraband. A
// search takes and destroys all of it, a shipper's goods among it, which the carrier's bond answers for
// as raiders' takings. Gives the fine now due, which the caller charges, 0 when none is.
std::int64_t Search(
    Jettison::Sim::SimWorld &world, const World::Identities &identities, const Fleet &fleet,
    entt::entity ship);

// The command by which the principal directing a polity bans a good there, or allows it again. A ban
// holds the ships that set out after it. Refused, writing nothing: an organisation the world
// or an item the game mode does not hold (UnknownTarget), one the sender does not direct
// (NotAuthorised), and a good no polity may ban (Content::Bannable: NotBannable). Banning a good banned
// already changes nothing.
struct SetBan
{
	std::string organisationId;
	std::string itemId;
	bool banned{false};
};

inline constexpr std::string_view kSetBan = "Manifest.Travel.SetBan";

void RegisterCustomsTypes();
void RegisterCustoms(
    Command::Requests &requests, World::Identities &identities, const Content::ContentSet &content);
} // namespace Manifest::Travel
