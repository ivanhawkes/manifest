#include "Ports.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/ecs/Scheduler.h>
#include <jettison/sim/SimWorld.h>

#include <manifest/company/Company.h>
#include <manifest/types/Units.h>
#include <manifest/world/Periods.h>
#include <manifest/world/State.h>
#include <manifest/world/World.h>

namespace Manifest::Company
{
namespace
{
using Command::Actor;
using Command::Result;
using Jettison::Sim::SimWorld;
using World::Kind;

struct LobbyRules
{
	World::Identities &identities;
	const Content::ContentSet &content;
	World::Periods periods{};
};


// Whether the AI runs the region's government: it has a governor no player directs.
bool AiRun(
    const entt::registry &registry, const World::Identities &identities, const World::Region &region)
{
	return World::DirectorOf(registry, identities, region) == std::string_view{};
}


// What a lobby for the quota costs on a region of so many people, rounded up, and at most half what the
// ledger holds, so the price cannot overflow it.
std::int64_t PriceOf(const Content::TuningDefinition &tuning, double population, int quotaBps)
{
	const Content::LobbyTuning &lobby = tuning.company.lobby;
	const double share = static_cast<double>(quotaBps - Core::kWholeBps) /
	                     static_cast<double>(tuning.overwork.maxBps - Core::kWholeBps);
	const double price =
	    std::ceil(lobby.perPersonDay * population * static_cast<double>(lobby.termDays) * share);
	constexpr double kMost = static_cast<double>(std::numeric_limits<std::int64_t>::max()) / 2.0;
	return std::llround(std::min(price, kMost));
}


Result Lobbied(SimWorld &world, const LobbyRules &rules, const Actor &actor, const Lobby &lobby)
{
	entt::registry &registry = world.Registry();
	const Content::TuningDefinition &tuning = rules.content.tuning;
	const entt::entity region = rules.identities.Find(Kind::Region, lobby.regionId);
	const entt::entity company = rules.identities.Find(Kind::Company, lobby.companyId);
	if (region == entt::null || company == entt::null)
		return Result::UnknownTarget;
	World::Region &state = registry.get<World::Region>(region);
	if (registry.get<const World::Company>(company).principalId != actor.id ||
	    !AiRun(registry, rules.identities, state))
		return Result::NotAuthorised;
	if (registry.all_of<World::Lobbied>(region))
		return Result::LimitReached;
	if (lobby.quotaBps <= Core::kWholeBps)
		return Result::InvalidQuantity;
	if (lobby.quotaBps > tuning.overwork.maxBps)
		return Result::RateTooHigh;
	const std::int64_t price = PriceOf(tuning, state.population, lobby.quotaBps);
	World::Account &paying =
	    registry.get<World::Account>(rules.identities.Find(Kind::CompanyAccount, lobby.companyId));
	World::Account &treasury =
	    registry.get<World::Account>(rules.identities.Find(Kind::PublicAccount, lobby.regionId));
	if (paying.balance < price)
		return Result::InsufficientFunds;
	if (treasury.balance > Core::kMaxCredits - price)
		return Result::CapacityExceeded;

	paying.balance -= price;
	treasury.balance += price;
	state.quotaBps = lobby.quotaBps;
	registry.emplace<World::Lobbied>(
	    region, lobby.companyId, lobby.quotaBps,
	    world.Clock().Step() + std::uint64_t{tuning.company.lobby.termDays} * rules.periods.daySteps);
	world.Events().Emit(
	    World::Activity{
	        .what = "lobby",
	        .companyId = lobby.companyId,
	        .placeId = lobby.regionId,
	        .credits = -price});
	return Result::Succeeded;
}


// As each day ends, each lobby a player's governor, its term or its people's resistance ends.
void End(SimWorld &world, const LobbyRules &rules)
{
	const std::uint64_t now = world.Clock().Step();
	if (!World::EndsPeriod(now, rules.periods.daySteps))
		return;
	entt::registry &registry = world.Registry();
	std::vector<std::pair<std::string, entt::entity>> lobbied;
	for (const auto [entity, lobby, identity] :
	     registry.view<const World::Lobbied, const World::Identity>().each())
		lobbied.emplace_back(identity.id, entity);
	std::ranges::sort(lobbied);
	for (const auto &[regionId, entity] : lobbied)
	{
		const World::Lobbied &lobby = registry.get<const World::Lobbied>(entity);
		World::Region &region = registry.get<World::Region>(entity);
		const bool taken = !AiRun(registry, rules.identities, region);
		const bool resisted = region.happiness < rules.content.tuning.company.lobby.resistHappiness;
		if (!taken && !resisted && now < lobby.endsStep)
			continue;
		if (!taken)
			region.quotaBps = static_cast<int>(Core::kWholeBps);
		world.Events().Emit(
		    World::Activity{
		        .what = resisted && !taken ? "lobby-resisted" : "lobby-ended",
		        .companyId = lobby.companyId,
		        .placeId = regionId});
		registry.remove<World::Lobbied>(entity);
	}
}


// The day's last step, while any region is lobbied; never with none.
std::uint64_t EndNext(const SimWorld &world, const LobbyRules &rules)
{
	return world.Registry().view<const World::Lobbied>().empty()
	           ? std::numeric_limits<std::uint64_t>::max()
	           : World::LastStepOf(world.Clock().Step(), rules.periods.daySteps);
}
} // namespace


void RegisterLobbies(
    SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Content::ContentSet &content)
{
	auto rules = std::make_shared<LobbyRules>(identities, content);
	rules->periods = World::PeriodsOf(world.FixedStep(), content.tuning.economy.intervalSeconds);
	requests.Register<Lobby>(
	    std::string{kLobby}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &target, const Actor &actor, const Lobby &lobby)
	    { return Lobbied(target, *rules, actor, lobby); });

	using Jettison::Ecs::Access;
	world.RegisterSystem(
	    {.name = std::string{kLobbySystem},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access = Access::Of<World::Lobbied, World::Identity, World::Region, World::Organisation>()
	                   .Writing<World::Lobbied, World::Region, Jettison::Sim::EventQueue>(),
	     .after = {std::string{kColonySystem}},
	     .run = [rules, &world](entt::registry &, double) { End(world, *rules); },
	     .before = {std::string{kBerthSystem}}},
	    {.next = [rules](const SimWorld &target) { return EndNext(target, *rules); }});
}
} // namespace Manifest::Company
