#include <manifest/procurement/Procurement.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <jettison/core/Assert.h>
#include <jettison/math/Integer.h>
#include <jettison/profile/Profile.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/time/FixedStep.h>

#include <manifest/config/SimulationConfig.h>
#include <manifest/procurement/Freight.h>
#include <manifest/trade/Economy.h>
#include <manifest/trade/Trade.h>
#include <manifest/types/Units.h>
#include <manifest/world/Periods.h>
#include <manifest/world/World.h>

namespace Manifest::Procurement
{
namespace
{
using Command::Actor;
using Command::Result;
using Jettison::Sim::SimWorld;
using World::Kind;
using World::ProjectPhase;
using World::TenderState;


// What a project needs: its inputs' totes, by item, and the steps of its work.
struct ProjectNeeds
{
	std::map<std::string, std::uint64_t, std::less<>> inputs;
	std::uint64_t workSteps{0};
};

// A project as its definition gives it, by project ID: its inputs in its order.
struct Plan
{
	ProjectNeeds needs;
	std::vector<Content::ItemTotes> inputs;

	// The ranks it requires, the one below its own among them.
	std::vector<Content::SkillRank> skills;
	std::optional<Content::FacilityKind> facility;

	// What it gives its region once done: a recipe, a skill at its rank, or its public port (L85).
	std::string recipeId;
	std::string skillId;
	int rank{1};
	bool port{false};

	// How well its region must keep up the rank below.
	double climbKept{0.0};
	double priorityPremium{0.0};
	std::int64_t lotCredits{0};

	// Whether some venue makes each of its inputs.
	bool supplied{false};
};

// A region as the scenario gives it: the venues serving it, in the scenario's order, and its port site,
// if it has one (L05).
struct Area
{
	std::string regionId;
	std::vector<std::string> venues;
	std::string site;
};

struct Rules
{
	World::Identities *pIdentities{nullptr};
	const Command::Requests *pRequests{nullptr};

	// The bond's rate, in basis points of a winning total, and the most of a bid's total its influence
	// can take off its score.
	std::int64_t bondBps{0};
	std::int64_t influenceShareBps{0};
	Trade::Pricer pricer;
	Content::ProcurementTuning tuning;
	std::map<std::string, Plan, std::less<>> plans;

	// The tuning's project that builds a region's public port, if it has one, and the step from which
	// an AI-run region may start it (L85).
	std::string portProjectId;
	std::uint64_t publicFrom{0};

	// In the scenario's order.
	std::vector<Area> areas;
	std::map<std::string, double, std::less<>> unitsPerTote;
	Content::ExpeditionTuning expeditions;
	std::uint64_t stepsPerDay{0};
	std::uint64_t turnSteps{0};


	// Null for a generated region (L12), which the scenario does not give.
	const Area *AreaOf(std::string_view regionId) const
	{
		const auto area = std::ranges::find(areas, regionId, &Area::regionId);
		return area == areas.end() ? nullptr : &*area;
	}
};


// ─── Projects ───


bool Operational(const Plan &plan, const World::Facilities &facilities)
{
	return !plan.facility || World::Operational(facilities, *plan.facility);
}


std::uint64_t Held(const World::Stock &stock, std::string_view itemId)
{
	std::uint64_t held = 0;
	for (const World::Holding &holding : stock.holdings)
		if (holding.itemId == itemId)
			held += holding.available;
	return held;
}


bool Known(const Plan &plan, const World::Knowledge &knowledge)
{
	const World::SkillRank *pBelow = World::Find(knowledge, plan.skillId);
	return (pBelow == nullptr || pBelow->kept >= plan.climbKept) &&
	       std::ranges::all_of(
	           plan.skills, [&](const Content::SkillRank &skill)
	           { return World::RankOf(knowledge, skill.skillId) >= skill.rank; });
}


// Whether the region already knows the skill the plan teaches, at its rank or past it.
bool Taught(const Plan &plan, const World::Knowledge &knowledge)
{
	return !plan.skillId.empty() && World::RankOf(knowledge, plan.skillId) >= plan.rank;
}


bool Startable(const Plan &plan, const World::Stock &stock, const World::Knowledge &knowledge)
{
	return Known(plan, knowledge) && std::ranges::all_of(
	                                     plan.needs.inputs, [&](const auto &input)
	                                     { return Held(stock, input.first) >= input.second; });
}


// What a project's region is, for its rules.
struct Region
{
	entt::entity entity{entt::null};
	bool operational{false};
};


Region RegionOf(const entt::registry &registry, const Rules &rules, const World::Project &project)
{
	const entt::entity region = rules.pIdentities->Require(Kind::Region, project.regionId);
	return {
	    region,
	    Operational(rules.plans.at(project.projectId), registry.get<const World::Facilities>(region))};
}


// Adds what the plan gives to what its region knows, once, a skill raised to the plan's rank.
void Learn(World::Knowledge &knowledge, const Plan &plan)
{
	if (!plan.recipeId.empty())
	{
		const auto at = std::ranges::lower_bound(knowledge.recipes, plan.recipeId);
		if (at == knowledge.recipes.end() || *at != plan.recipeId)
			knowledge.recipes.insert(at, plan.recipeId);
	}
	if (plan.skillId.empty() || Taught(plan, knowledge))
		return;
	const auto at =
	    std::ranges::lower_bound(knowledge.skills, plan.skillId, {}, &World::SkillRank::skillId);
	if (at == knowledge.skills.end() || at->skillId != plan.skillId)
		knowledge.skills.insert(at, {plan.skillId, plan.rank});
	else
		*at = {plan.skillId, plan.rank};
}


bool UnderWay(ProjectPhase phase)
{
	return phase == ProjectPhase::Tendering || phase == ProjectPhase::Working ||
	       phase == ProjectPhase::Paused;
}


// The region's head project, none when it has none under way.
const World::Project *Head(const entt::registry &registry, std::string_view regionId)
{
	for (const auto [entity, project] : registry.view<const World::Project>().each())
		if (project.regionId == regionId && UnderWay(project.phase))
			return &project;
	return nullptr;
}


// With none of the region's projects under way, its lowest queued one is its head, Tendering.
void Advance(entt::registry &registry, std::string_view regionId)
{
	World::Project *pNext = nullptr;
	for (const auto [entity, project] : registry.view<World::Project>().each())
	{
		if (project.regionId != regionId)
			continue;
		if (UnderWay(project.phase))
			return;
		if (project.phase == ProjectPhase::Queued &&
		    (pNext == nullptr || project.queued < pNext->queued))
			pNext = &project;
	}
	if (pNext != nullptr)
		pNext->phase = ProjectPhase::Tendering;
}


void Work(SimWorld &world, const Rules &rules)
{
	ZoneScopedN("Manifest.Procurement.Work");
	entt::registry &registry = world.Registry();
	for (const auto [entity, project, stock] : registry.view<World::Project, World::Stock>().each())
	{
		if (!UnderWay(project.phase))
			continue;
		const Plan &plan = rules.plans.at(project.projectId);
		const Region region = RegionOf(registry, rules, project);
		if (project.phase == ProjectPhase::Tendering)
		{
			if (!region.operational ||
			    !Startable(plan, stock, registry.get<const World::Knowledge>(region.entity)))
				continue;

			// A project holds no more than its inputs (Unplanned, and delivery owes no more).
			for (const World::Holding &holding : stock.holdings)
				world.Events().Emit(
				    Trade::Consumed{
				        holding.itemId, holding.available + holding.reserved, holding.venueId});
			stock.holdings.clear();
		}
		if (!region.operational)
		{
			project.phase = ProjectPhase::Paused;
			continue;
		}
		project.phase = ProjectPhase::Working;
		if (++project.worked < plan.needs.workSteps)
			continue;
		project.phase = ProjectPhase::Done;
		Learn(registry.get<World::Knowledge>(region.entity), plan);
		Advance(registry, project.regionId);
	}
}


// The first step the projects have to run in (Jettison::Sim::Quiet): now for one that starts, pauses
// or resumes, the last of a Working one's work, and none while the rest wait.
std::uint64_t WorkNext(const SimWorld &world, const Rules &rules)
{
	const entt::registry &registry = world.Registry();
	const std::uint64_t now = world.Clock().Step();
	std::uint64_t next = std::numeric_limits<std::uint64_t>::max();
	for (const auto [entity, project, stock] :
	     registry.view<const World::Project, const World::Stock>().each())
	{
		// Most of a long world's projects are done or queued, and only those under way read a region.
		if (!UnderWay(project.phase))
			continue;
		const Region region = RegionOf(registry, rules, project);
		switch (project.phase)
		{
			case ProjectPhase::Tendering:
				if (region.operational && Startable(
				                              rules.plans.at(project.projectId), stock,
				                              registry.get<const World::Knowledge>(region.entity)))
					return now;
				break;
			case ProjectPhase::Paused:
				if (region.operational)
					return now;
				break;
			case ProjectPhase::Working:
				if (!region.operational)
					return now;

				// Run at now, the step's work is worked + 1; the last is workSteps.
				next = std::min(
				    next,
				    now + (rules.plans.at(project.projectId).needs.workSteps - project.worked - 1));
				break;
			case ProjectPhase::Done:
			case ProjectPhase::Queued:
			case ProjectPhase::Cancelled: break;
		}
	}
	return next;
}


// The work of the steps passed over, one a step, each Working project's, none of them its last.
void WorkSkip(SimWorld &world, std::uint64_t passed)
{
	for (const auto [entity, project] : world.Registry().view<World::Project>().each())
		if (project.phase == ProjectPhase::Working)
			project.worked += passed;
}


// ─── Tenders ───


// Open or awarded: calling for its goods.
bool Live(const World::Tender &tender)
{
	return tender.state == TenderState::Open || tender.state == TenderState::Awarded;
}


template <typename Match> bool AnyLive(const entt::registry &registry, Match match)
{
	for (const auto [entity, tender] : registry.view<const World::Tender>().each())
		if (Live(tender) && match(tender))
			return true;
	return false;
}


// A tender's terms as its issuer gives them.
struct Terms
{
	std::string regionId;
	std::string projectId;
	std::string needId;
	std::string itemId;
	std::string venueId;
	std::uint64_t totes{0};
	std::int64_t budget{0};
	std::uint32_t bidDays{0};
	std::uint32_t deliveryDays{0};
};


// The totes of the item the region's project still needs: its input, less what it holds and what its
// live tenders call for; none for a project past tendering.
// The expedition its region sponsors (L88) that a tender's project names, or null.
entt::entity ExpeditionOf(
    const entt::registry &registry, const Rules &rules, const std::string &regionId,
    const std::string &projectId)
{
	const entt::entity entity = rules.pIdentities->Find(Kind::Expedition, projectId);
	return entity != entt::null && registry.get<const World::Expedition>(entity).regionId == regionId
	           ? entity
	           : entt::null;
}


// The totes of the item an expedition its region sponsors takes by tender (L88): its equipment while
// it prepares, and as an open pair its crossing supplies, as many as a warehouse holds.
std::uint64_t ExpeditionNeeds(
    const Rules &rules, const World::Expedition &expedition, std::string_view itemId)
{
	if (expedition.phase == World::ExpeditionPhase::Open)
		return itemId == rules.expeditions.crossing.itemId ? Core::kMaxWarehouseTotes : 0;
	const auto input = std::ranges::find(rules.expeditions.inputs, itemId, &Content::ItemTotes::itemId);
	return expedition.phase == World::ExpeditionPhase::Preparing &&
	               input != rules.expeditions.inputs.end()
	           ? input->totes
	           : 0;
}


// Where a tender's budget comes from and returns to: the credits its expedition holds while it
// prepares (L88), and its region's public account otherwise.
template <typename Registry>
auto &FundsOf(
    Registry &registry, const Rules &rules, const std::string &regionId, const std::string &projectId)
{
	if (const entt::entity expedition = ExpeditionOf(registry, rules, regionId, projectId);
	    expedition != entt::null)
		if (auto &record = registry.template get<World::Expedition>(expedition);
		    record.phase == World::ExpeditionPhase::Preparing ||
		    record.phase == World::ExpeditionPhase::Building)
			return record.reserved;
	return registry
	    .template get<World::Account>(rules.pIdentities->Require(Kind::PublicAccount, regionId))
	    .balance;
}


std::uint64_t StillNeeded(
    const entt::registry &registry, const Rules &rules, const std::string &regionId,
    const std::string &projectId, const std::string &itemId)
{
	std::uint64_t needed = 0;
	std::uint64_t called = 0;
	if (const entt::entity expedition = ExpeditionOf(registry, rules, regionId, projectId);
	    expedition != entt::null)
	{
		needed = ExpeditionNeeds(rules, registry.get<const World::Expedition>(expedition), itemId);
		if (const auto *pStock = registry.try_get<const World::Stock>(expedition))
			called = Held(*pStock, itemId);
	}
	else
	{
		const entt::entity entity =
		    rules.pIdentities->Require(Kind::Project, World::ProjectId(regionId, projectId));
		if (registry.get<const World::Project>(entity).phase != ProjectPhase::Tendering)
			return 0;
		const auto input = rules.plans.at(projectId).needs.inputs.find(itemId);
		if (input == rules.plans.at(projectId).needs.inputs.end())
			return 0;
		needed = input->second;
		called = Held(registry.get<const World::Stock>(entity), itemId);
	}

	// What a contract has delivered is held already.
	for (const auto [other, tender] : registry.view<const World::Tender>().each())
		if (Live(tender) && tender.regionId == regionId && tender.projectId == projectId &&
		    tender.itemId == itemId)
			called += tender.totes - tender.delivered;
	return needed > called ? needed - called : 0;
}


// What a tender's issuer may not publish, whoever it is: Succeeded for one it may.
Result Check(const entt::registry &registry, const Rules &rules, const Terms &terms)
{
	if (terms.totes == 0 || terms.totes > Core::kMaxWarehouseTotes ||
	    (!terms.projectId.empty() &&
	     terms.totes > StillNeeded(registry, rules, terms.regionId, terms.projectId, terms.itemId)))
		return Result::InvalidQuantity;
	if (terms.budget < 1)
		return Result::InvalidPrice;
	std::uint32_t open = 0;
	for (const auto [entity, tender] : registry.view<const World::Tender>().each())
		open += Live(tender) && tender.regionId == terms.regionId ? 1 : 0;
	if (open >= rules.tuning.maxOpenTenders)
		return Result::LimitReached;
	if (FundsOf(registry, rules, terms.regionId, terms.projectId) < terms.budget)
		return Result::InsufficientFunds;
	return Result::Succeeded;
}


// Credits the account. What procurement returns or pays out was the world's already, so only a
// balance near the limit overflows, an invariant breach that stops the step rather than wrap.
void Credit(std::int64_t &balance, std::int64_t amount)
{
	if (amount > Core::kMaxCredits - balance)
		throw std::overflow_error{"a procurement payment exceeds its account"};
	balance += amount;
}


// Publishes terms Check passed: the tender, its account and its budget moved into it.
void Published(SimWorld &world, const Rules &rules, const Terms &terms)
{
	entt::registry &registry = world.Registry();
	World::Identities &identities = *rules.pIdentities;
	identities.MustIssue(Kind::Tender);
	const std::string id = TenderId(
	    terms.regionId, terms.projectId.empty() ? terms.needId : terms.projectId, terms.itemId,
	    identities.LastIssued(Kind::Tender));
	const std::uint64_t now = world.Clock().Step();
	const entt::entity tender = identities.MustCreate(registry, Kind::Tender, id);
	registry.emplace<World::Tender>(
	    tender, terms.regionId, terms.projectId, terms.needId, terms.itemId, terms.venueId, terms.totes,
	    terms.budget, now, now + terms.bidDays * rules.stepsPerDay, terms.deliveryDays,
	    TenderState::Open, std::uint64_t{0});
	const entt::entity account = identities.MustCreate(registry, Kind::TenderAccount, id);
	registry.emplace<World::Account>(account, terms.budget);
	FundsOf(registry, rules, terms.regionId, terms.projectId) -= terms.budget;
}


// Closes an open tender, what its account holds returned to its region's public account.
void Close(SimWorld &world, const Rules &rules, entt::entity entity, TenderState state)
{
	entt::registry &registry = world.Registry();
	World::Tender &tender = registry.get<World::Tender>(entity);
	const std::string &id = registry.get<const World::Identity>(entity).id;
	const entt::entity account = rules.pIdentities->Require(Kind::TenderAccount, id);
	Credit(
	    FundsOf(registry, rules, tender.regionId, tender.projectId),
	    registry.get<const World::Account>(account).balance);
	rules.pIdentities->Destroy(registry, account);
	tender.state = state;
	tender.closed = world.Clock().Step();
}


// The region's closed tenders beyond procurement.keptClosed, oldest closed first, dropped.
void Prune(SimWorld &world, const Rules &rules, const std::string &regionId)
{
	entt::registry &registry = world.Registry();
	std::vector<std::tuple<std::uint64_t, std::string, entt::entity>> closed;
	for (const auto [entity, identity, tender] :
	     registry.view<const World::Identity, const World::Tender>().each())
		if (!Live(tender) && tender.regionId == regionId)
			closed.emplace_back(tender.closed, identity.id, entity);
	if (closed.size() <= rules.tuning.keptClosed)
		return;
	std::ranges::sort(closed);
	closed.resize(closed.size() - rules.tuning.keptClosed);
	for (const auto &[step, id, entity] : closed)
		rules.pIdentities->Destroy(registry, entity);
}


// The tenders no company was awarded, closed more than procurement.untakenDays ago, dropped.
void PruneUntaken(SimWorld &world, const Rules &rules)
{
	entt::registry &registry = world.Registry();
	const std::uint64_t kept = rules.tuning.untakenDays * rules.stepsPerDay;
	std::vector<std::pair<std::string, entt::entity>> untaken;
	for (const auto [entity, identity, tender] :
	     registry.view<const World::Identity, const World::Tender>().each())
		if (!Live(tender) && tender.companyId.empty() && tender.closed + kept < world.Clock().Step())
			untaken.emplace_back(identity.id, entity);
	std::ranges::sort(untaken);
	for (const auto &[id, entity] : untaken)
		rules.pIdentities->Destroy(registry, entity);
}


bool AiRun(const entt::registry &registry, const Rules &rules, const std::string &regionId)
{
	const std::optional<std::string_view> director = World::DirectorOf(
	    registry, *rules.pIdentities,
	    registry.get<const World::Region>(rules.pIdentities->Require(Kind::Region, regionId)));
	return director && director->empty();
}


// Whether the AI's development policy runs the region, its queue, tenders and reliefs: the AI's, or
// one the world's own trader bought, whose principal sets none (D-172).
bool AiDeveloped(const entt::registry &registry, const Rules &rules, const std::string &regionId)
{
	const std::optional<std::string_view> director = World::DirectorOf(
	    registry, *rules.pIdentities,
	    registry.get<const World::Region>(rules.pIdentities->Require(Kind::Region, regionId)));
	if (!director)
		return false;
	if (director->empty())
		return true;
	const entt::entity principal = rules.pIdentities->Find(Kind::Principal, std::string{*director});
	return principal != entt::null && registry.get<const World::Principal>(principal).npc;
}


// The bond on a winning total: the rate's share of it, rounded up.
std::int64_t BondOf(std::int64_t total, std::int64_t bps)
{
	return Jettison::Math::MulDiv(total, bps, Core::kWholeBps, Jettison::Math::Round::Up).value();
}


// A bid's score by kScoreVersion's terms, its region's corruption in basis points.
std::int64_t Scored(const World::Bid &bid, std::int64_t corruptionBps, std::int64_t shareBps)
{
	using Jettison::Math::MulDiv;
	using Jettison::Math::Round;
	const std::int64_t swayed =
	    MulDiv(bid.influence, corruptionBps, Core::kWholeBps, Round::Down).value();
	const std::int64_t most = MulDiv(bid.total, shareBps, Core::kWholeBps, Round::Down).value();
	return bid.total - std::min(swayed, most);
}


// An open tender's bidding closed: to its lowest scored bid, then its earliest accepted, then its
// company's ID, whose company can fund the bond, moved into the tender's BondAccount, the budget
// beyond the total returned; unawarded with none. Its bids are dropped either way.
void AwardAt(SimWorld &world, const Rules &rules, entt::entity entity)
{
	entt::registry &registry = world.Registry();
	const std::string id = registry.get<const World::Identity>(entity).id;
	const std::string &regionId = registry.get<const World::Tender>(entity).regionId;
	const std::int64_t corruptionBps =
	    AiRun(registry, rules, regionId)
	        ? std::llround(
	              registry.get<const World::Region>(rules.pIdentities->Require(Kind::Region, regionId))
	                  .corruption *
	              Core::kWholeBps)
	        : 0;

	// By score, then as the clean tender breaks ties; the companies differ, so the total never decides.
	std::vector<
	    std::tuple<std::int64_t, std::uint64_t, std::uint64_t, std::string, std::int64_t, entt::entity>>
	    bids;
	for (const auto [bid, placed] : registry.view<const World::Bid>().each())
		if (placed.tenderId == id)
			bids.emplace_back(
			    Scored(placed, corruptionBps, rules.influenceShareBps), placed.step, placed.order,
			    placed.companyId, placed.total, bid);
	std::ranges::sort(bids);
	World::Award award = bids.empty() ? World::Award::NoBids : World::Award::Unbonded;
	std::optional<std::size_t> won;
	for (std::size_t at = 0; at < bids.size() && !won; ++at)
	{
		const auto &[score, step, order, companyId, total, bid] = bids[at];
		if (registry
		        .get<const World::Account>(rules.pIdentities->Require(Kind::CompanyAccount, companyId))
		        .balance >= BondOf(total, rules.bondBps))
		{
			won = at;
			award = at == 0 ? World::Award::Lowest : World::Award::PastUnbonded;
		}
	}
	std::int64_t total = 0;
	std::string companyId;
	if (won)
	{
		total = std::get<4>(bids[*won]);
		companyId = std::get<3>(bids[*won]);
	}
	for (const auto &each : bids)
		rules.pIdentities->Destroy(registry, std::get<5>(each));
	World::Tender &tender = registry.get<World::Tender>(entity);
	tender.award = award;
	if (!won)
	{
		Close(world, rules, entity, TenderState::Unawarded);
		return;
	}
	const std::int64_t bond = BondOf(total, rules.bondBps);
	registry.get<World::Account>(rules.pIdentities->Require(Kind::CompanyAccount, companyId)).balance -=
	    bond;
	world.Events().Emit(
	    World::Activity{
	        .what = "bond", .companyId = companyId, .placeId = tender.venueId, .credits = -bond});
	const entt::entity held = rules.pIdentities->MustCreate(registry, Kind::BondAccount, id);
	registry.emplace<World::Account>(held, bond);
	World::Account &reserved =
	    registry.get<World::Account>(rules.pIdentities->Require(Kind::TenderAccount, id));
	Credit(FundsOf(registry, rules, tender.regionId, tender.projectId), reserved.balance - total);
	reserved.balance = total;
	tender.state = TenderState::Awarded;
	tender.companyId = companyId;
	tender.price = total;
	tender.bond = bond;
	tender.deliveryClose = world.Clock().Step() + tender.deliveryDays * rules.stepsPerDay;
}


// Ends an awarded tender's contract: what its account holds returned to the public account, the
// bond's share of the totes undelivered, rounded down, forfeit to it and the rest returned to the
// supplier, all of it once every tote is delivered. Fulfilled then, in default otherwise.
void Settle(SimWorld &world, const Rules &rules, entt::entity entity)
{
	entt::registry &registry = world.Registry();
	const World::Tender &tender = registry.get<const World::Tender>(entity);
	const entt::entity bond =
	    rules.pIdentities->Require(Kind::BondAccount, registry.get<const World::Identity>(entity).id);
	const std::int64_t held = registry.get<const World::Account>(bond).balance;
	const auto whole = static_cast<std::int64_t>(tender.totes);
	const auto missing = static_cast<std::int64_t>(tender.totes - tender.delivered);
	const std::int64_t forfeit =
	    Jettison::Math::MulDiv(held, missing, whole, Jettison::Math::Round::Down).value();
	Credit(
	    registry.get<World::Account>(rules.pIdentities->Require(Kind::PublicAccount, tender.regionId))
	        .balance,
	    forfeit);
	Credit(
	    registry.get<World::Account>(rules.pIdentities->Require(Kind::CompanyAccount, tender.companyId))
	        .balance,
	    held - forfeit);
	world.Events().Emit(
	    World::Activity{
	        .what = "bond-returned",
	        .companyId = tender.companyId,
	        .placeId = tender.venueId,
	        .credits = held - forfeit});
	rules.pIdentities->Destroy(registry, bond);
	Close(world, rules, entity, missing == 0 ? TenderState::Fulfilled : TenderState::Defaulted);
}


// The company the actor is principal of, for its bids; none for a company the world does not have,
// Result's UnknownTarget, or another's, NotAuthorised.
Result Bidder(
    const entt::registry &registry, const Rules &rules, const Actor &actor,
    const std::string &companyId)
{
	const entt::entity company = rules.pIdentities->Find(Kind::Company, companyId);
	if (company == entt::null)
		return Result::UnknownTarget;
	return registry.get<const World::Company>(company).principalId == actor.id ? Result::Succeeded
	                                                                           : Result::NotAuthorised;
}


Result Bids(SimWorld &world, const Rules &rules, const Actor &actor, const Bid &bid)
{
	entt::registry &registry = world.Registry();
	const entt::entity entity = rules.pIdentities->Find(Kind::Tender, bid.tenderId);
	if (entity == entt::null)
		return Result::UnknownTarget;
	if (const Result bidder = Bidder(registry, rules, actor, bid.companyId);
	    bidder != Result::Succeeded)
		return bidder;
	const World::Tender &tender = registry.get<const World::Tender>(entity);
	const std::uint64_t now = world.Clock().Step();
	if (tender.state != TenderState::Open || now >= tender.bidClose)
		return Result::Closed;
	if (bid.total < 1 || bid.total > tender.budget || bid.influence < 0)
		return Result::InvalidPrice;
	if (bid.influence > 0 && !AiRun(registry, rules, tender.regionId))
		return Result::NotAuthorised;
	const std::string id = World::BidId(bid.tenderId, bid.companyId);
	const entt::entity placed = rules.pIdentities->Find(Kind::Bid, id);
	World::Bid *pHeld = placed != entt::null ? &registry.get<World::Bid>(placed) : nullptr;
	if (bid.revision != (pHeld != nullptr ? pHeld->revision : 0))
		return Result::StaleRevision;
	if (pHeld == nullptr)
	{
		std::uint32_t bids = 0;
		for (const auto [other, each] : registry.view<const World::Bid>().each())
			bids += each.tenderId == bid.tenderId ? 1 : 0;
		if (bids >= rules.tuning.maxBids)
			return Result::LimitReached;
	}
	const std::int64_t paid = pHeld != nullptr ? pHeld->influence : 0;
	if (bid.influence > Core::kMaxCredits - paid)
		return Result::InvalidPrice;
	World::Account &account =
	    registry.get<World::Account>(rules.pIdentities->Require(Kind::CompanyAccount, bid.companyId));
	if (account.balance < bid.influence)
		return Result::InsufficientFunds;

	if (bid.influence > 0)
	{
		account.balance -= bid.influence;
		world.Events().Emit(
		    World::Activity{
		        .what = "influence",
		        .companyId = bid.companyId,
		        .placeId = tender.regionId,
		        .credits = -bid.influence});
	}
	const World::Bid accepted{
	    bid.tenderId,
	    bid.companyId,
	    bid.total,
	    pHeld != nullptr ? pHeld->revision + 1 : 1,
	    now,
	    rules.pRequests->RunningOrder(),
	    paid + bid.influence};
	if (pHeld != nullptr)
		*pHeld = accepted;
	else
		registry.emplace<World::Bid>(rules.pIdentities->MustCreate(registry, Kind::Bid, id), accepted);
	return Result::Succeeded;
}


Result Withdraws(SimWorld &world, const Rules &rules, const Actor &actor, const Withdraw &withdraw)
{
	entt::registry &registry = world.Registry();
	const entt::entity entity = rules.pIdentities->Find(Kind::Tender, withdraw.tenderId);
	if (entity == entt::null)
		return Result::UnknownTarget;
	if (const Result bidder = Bidder(registry, rules, actor, withdraw.companyId);
	    bidder != Result::Succeeded)
		return bidder;
	const World::Tender &tender = registry.get<const World::Tender>(entity);
	if (tender.state != TenderState::Open || world.Clock().Step() >= tender.bidClose)
		return Result::Closed;
	const entt::entity placed =
	    rules.pIdentities->Find(Kind::Bid, World::BidId(withdraw.tenderId, withdraw.companyId));
	if (placed == entt::null)
		return Result::UnknownTarget;
	rules.pIdentities->Destroy(registry, placed);
	return Result::Succeeded;
}


// The stock a tender's goods are delivered into: its project's, or its region's households' for a
// relief tender.
entt::entity Recipient(const Rules &rules, const World::Tender &tender)
{
	if (const entt::entity expedition = rules.pIdentities->Find(Kind::Expedition, tender.projectId);
	    expedition != entt::null)
		return expedition;
	return tender.projectId.empty()
	           ? rules.pIdentities->Require(Kind::Household, tender.regionId)
	           : rules.pIdentities->Require(
	                 Kind::Project, World::ProjectId(tender.regionId, tender.projectId));
}


Result Delivers(SimWorld &world, const Rules &rules, const Actor &actor, const Deliver &deliver)
{
	entt::registry &registry = world.Registry();
	const entt::entity entity = rules.pIdentities->Find(Kind::Tender, deliver.tenderId);
	const entt::entity shipEntity = rules.pIdentities->Find(Kind::Ship, deliver.shipId);
	if (entity == entt::null || shipEntity == entt::null)
		return Result::UnknownTarget;
	const World::Ship &ship = registry.get<const World::Ship>(shipEntity);
	if (const Result bidder = Bidder(registry, rules, actor, ship.companyId);
	    bidder != Result::Succeeded)
		return bidder;
	World::Tender &tender = registry.get<World::Tender>(entity);
	if (tender.state != TenderState::Awarded || world.Clock().Step() >= tender.deliveryClose)
		return Result::Closed;
	if (ship.companyId != tender.companyId)
		return Result::NotAuthorised;
	if (ship.dockedAt.empty())
		return Result::NotDocked;
	if (ship.dockedAt != tender.venueId)
		return Result::WrongVenue;
	World::Cargo &cargo = registry.get<World::Cargo>(shipEntity);
	const auto lot = std::ranges::find(cargo.lots, tender.itemId, &World::Lot::itemId);
	if (lot == cargo.lots.end())
		return Result::InsufficientStock;
	// A contract outliving its expedition's store delivers nowhere (L88).
	const entt::entity recipient = Recipient(rules, tender);
	auto *pStock = registry.try_get<World::Stock>(recipient);
	if (!pStock)
		return Result::Closed;
	World::Stock &stock = *pStock;
	const World::HoldingKey key{tender.venueId, tender.itemId};
	const auto holding = std::ranges::lower_bound(stock.holdings, key, {}, World::KeyOf);
	const bool held = holding != stock.holdings.end() && World::KeyOf(*holding) == key;
	const std::uint64_t warehoused = held ? holding->available + holding->reserved : 0;
	const std::uint64_t room =
	    Core::kMaxWarehouseTotes > warehoused ? Core::kMaxWarehouseTotes - warehoused : 0;
	const std::uint64_t accepted = std::min({lot->totes, tender.totes - tender.delivered, room});
	if (accepted == 0)
		return Result::CapacityExceeded;

	// Its payment, and the bond back with the last tote, planned before anything is written.
	World::Tender after = tender;
	after.delivered += accepted;
	const std::int64_t paid = World::Owed(after) - World::Owed(tender);
	const std::string &id = registry.get<const World::Identity>(entity).id;
	const std::int64_t bond =
	    after.delivered == after.totes
	        ? registry.get<const World::Account>(rules.pIdentities->Require(Kind::BondAccount, id))
	              .balance
	        : 0;
	World::Account &supplier = registry.get<World::Account>(
	    rules.pIdentities->Require(Kind::CompanyAccount, tender.companyId));
	if (paid > Core::kMaxCredits - supplier.balance ||
	    bond > Core::kMaxCredits - supplier.balance - paid)
		return Result::CapacityExceeded;

	lot->totes -= accepted;
	if (lot->totes == 0)
		cargo.lots.erase(lot);
	if (held)
		holding->available += accepted;
	else
		stock.holdings.insert(holding, {tender.venueId, tender.itemId, accepted, 0});
	tender.delivered = after.delivered;
	registry.get<World::Account>(rules.pIdentities->Require(Kind::TenderAccount, id)).balance -= paid;
	supplier.balance += paid;
	world.Events().Emit(
	    World::Activity{
	        .what = "contract",
	        .companyId = tender.companyId,
	        .shipId = deliver.shipId,
	        .placeId = tender.venueId,
	        .itemId = tender.itemId,
	        .totes = accepted,
	        .credits = paid});
	if (tender.delivered == tender.totes)
	{
		const std::string regionId = tender.regionId;
		Settle(world, rules, entity);
		Prune(world, rules, regionId);
	}

	// A government's expedition equipped by its tenders starts as a company's does (L88).
	if (registry.all_of<World::Expedition>(recipient))
		(void)World::Equip(world, recipient, rules.expeditions.inputs);
	return Result::Succeeded;
}


Result Abandons(SimWorld &world, const Rules &rules, const Actor &actor, const Abandon &abandon)
{
	entt::registry &registry = world.Registry();
	const entt::entity entity = rules.pIdentities->Find(Kind::Tender, abandon.tenderId);
	if (entity == entt::null)
		return Result::UnknownTarget;
	const World::Tender &tender = registry.get<const World::Tender>(entity);
	if (tender.companyId.empty())
		return Result::Closed;
	if (const Result bidder = Bidder(registry, rules, actor, tender.companyId);
	    bidder != Result::Succeeded)
		return bidder;
	if (tender.state != TenderState::Awarded || world.Clock().Step() >= tender.deliveryClose)
		return Result::Closed;
	const std::string regionId = tender.regionId;
	Settle(world, rules, entity);
	Prune(world, rules, regionId);
	return Result::Succeeded;
}


// Whether the actor directs the region's governor, so may publish and cancel its tenders.
bool Directs(
    const entt::registry &registry, const Rules &rules, const Actor &actor, const std::string &regionId)
{
	const std::optional<std::string_view> director = World::DirectorOf(
	    registry, *rules.pIdentities,
	    registry.get<const World::Region>(rules.pIdentities->Require(Kind::Region, regionId)));
	return director && !director->empty() && *director == actor.id;
}


Result Publishes(SimWorld &world, const Rules &rules, const Actor &actor, const Publish &publish)
{
	const entt::registry &registry = world.Registry();
	if (rules.pIdentities->Find(Kind::Region, publish.regionId) == entt::null)
		return Result::UnknownTarget;

	// Its project, or the expedition its region sponsors (L88), whose equipment, and as an open pair
	// crossing supplies, it takes, delivered at the expedition's venue.
	const entt::entity expedition = ExpeditionOf(registry, rules, publish.regionId, publish.projectId);
	const World::Expedition *pExpedition =
	    expedition == entt::null ? nullptr : &registry.get<const World::Expedition>(expedition);
	const bool equipment =
	    std::ranges::find(rules.expeditions.inputs, publish.itemId, &Content::ItemTotes::itemId) !=
	    rules.expeditions.inputs.end();
	if (pExpedition
	        ? !equipment && publish.itemId != rules.expeditions.crossing.itemId
	        : rules.pIdentities->Find(
	              Kind::Project, World::ProjectId(publish.regionId, publish.projectId)) == entt::null ||
	              !rules.plans.at(publish.projectId).needs.inputs.contains(publish.itemId))
		return Result::UnknownTarget;
	if (!Directs(registry, rules, actor, publish.regionId))
		return Result::NotAuthorised;
	// A port site no company has built takes no deliveries (L05), and no venue serves a generated
	// region.
	if (const Area *pArea = rules.AreaOf(publish.regionId);
	    pExpedition
	        ? publish.venueId != pExpedition->venueId
	        : !pArea || std::ranges::find(pArea->venues, publish.venueId) == pArea->venues.end() ||
	              registry
	                  .get<const World::Broker>(
	                      rules.pIdentities->Require(Kind::Broker, publish.venueId))
	                  .operatorId.empty())
		return Result::WrongVenue;
	const Content::ProcurementTuning &tuning = rules.tuning;
	if (publish.bidDays < tuning.minBidDays || publish.bidDays > tuning.maxBidDays ||
	    publish.deliveryDays < tuning.minDeliveryDays || publish.deliveryDays > tuning.maxDeliveryDays)
		return Result::InvalidQuantity;
	const Terms terms{publish.regionId, publish.projectId, "",
	                  publish.itemId,   publish.venueId,   publish.totes,
	                  publish.budget,   publish.bidDays,   publish.deliveryDays};
	if (const Result checked = Check(registry, rules, terms); checked != Result::Succeeded)
		return checked;
	const std::optional<std::int64_t> price =
	    rules.pricer.tenderPrice(world, publish.venueId, publish.itemId);
	const std::optional<std::int64_t> offered =
	    price ? Trade::Budget(
	                *price, static_cast<double>(publish.totes) * rules.unitsPerTote.at(publish.itemId),
	                pExpedition ? rules.expeditions.priorityPremium
	                            : rules.plans.at(publish.projectId).priorityPremium)
	          : std::nullopt;
	if (!offered || publish.budget - *offered > (tuning.mostBudgetTimes - 1) * *offered)
		return Result::InvalidPrice;
	Published(world, rules, terms);
	return Result::Succeeded;
}


// Cancels an open tender, its bids dropped and its budget returned.
void Withdrawn(SimWorld &world, const Rules &rules, entt::entity entity)
{
	const std::string tenderId = world.Registry().get<const World::Identity>(entity).id;
	for (const auto [bid, placed] : world.Registry().view<const World::Bid>().each())
		if (placed.tenderId == tenderId)
			rules.pIdentities->Destroy(world.Registry(), bid);
	Close(world, rules, entity, TenderState::Cancelled);
}


Result Cancels(SimWorld &world, const Rules &rules, const Actor &actor, const Cancel &cancel)
{
	const entt::entity entity = rules.pIdentities->Find(Kind::Tender, cancel.tenderId);
	if (entity == entt::null)
		return Result::UnknownTarget;
	const World::Tender &tender = world.Registry().get<const World::Tender>(entity);
	if (!Directs(world.Registry(), rules, actor, tender.regionId))
		return Result::NotAuthorised;
	if (tender.state != TenderState::Open || world.Clock().Step() >= tender.bidClose)
		return Result::Closed;
	const std::string regionId = tender.regionId;
	Withdrawn(world, rules, entity);
	Prune(world, rules, regionId);
	return Result::Succeeded;
}


// Puts the tuning project at the back of the region's queue: AlreadyQueued for one queued, under way or
// done there, or whose rank the region knows.
Result Enqueue(
    entt::registry &registry, const Rules &rules, const std::string &regionId,
    const std::string &projectId)
{
	const std::string id = World::ProjectId(regionId, projectId);
	entt::entity entity = rules.pIdentities->Find(Kind::Project, id);
	if (entity != entt::null &&
	    registry.get<const World::Project>(entity).phase != ProjectPhase::Cancelled)
		return Result::AlreadyQueued;
	if (Taught(
	        rules.plans.at(projectId),
	        registry.get<const World::Knowledge>(rules.pIdentities->Require(Kind::Region, regionId))))
		return Result::AlreadyQueued;
	std::uint64_t last = 0;
	for (const auto [other, project] : registry.view<const World::Project>().each())
		if (project.regionId == regionId)
			last = std::max(last, project.queued);
	if (entity == entt::null)
	{
		entity = rules.pIdentities->MustCreate(registry, Kind::Project, id);
		registry.emplace<World::Project>(entity, regionId, projectId);
		registry.emplace<World::Stock>(entity);
	}
	World::Project &project = registry.get<World::Project>(entity);
	project.phase = ProjectPhase::Queued;
	project.queued = last + 1;
	Advance(registry, regionId);
	return Result::Succeeded;
}


Result Queues(SimWorld &world, const Rules &rules, const Actor &actor, const Queue &queue)
{
	entt::registry &registry = world.Registry();
	if (rules.pIdentities->Find(Kind::Region, queue.regionId) == entt::null ||
	    !rules.plans.contains(queue.projectId))
		return Result::UnknownTarget;
	if (!Directs(registry, rules, actor, queue.regionId))
		return Result::NotAuthorised;

	// A public port is built on its region's port site, none a company holds (L85).
	if (rules.plans.at(queue.projectId).port)
	{
		const Area *pArea = rules.AreaOf(queue.regionId);
		if (!pArea || pArea->site.empty())
			return Result::UnknownTarget;
		if (registry.all_of<World::Construction>(rules.pIdentities->Require(Kind::Market, pArea->site)))
			return Result::SiteTaken;
	}
	return Enqueue(registry, rules, queue.regionId, queue.projectId);
}


Result DevelopmentSet(
    SimWorld &world, const Rules &rules, const Actor &actor, const SetDevelopment &set)
{
	entt::registry &registry = world.Registry();
	const entt::entity region = rules.pIdentities->Find(Kind::Region, set.regionId);
	if (region == entt::null)
		return Result::UnknownTarget;
	if (!Directs(registry, rules, actor, set.regionId))
		return Result::NotAuthorised;
	if (set.limit < 0)
		return Result::InvalidQuantity;
	registry.emplace_or_replace<World::Development>(region, set.tender, set.limit);
	return Result::Succeeded;
}


Result ProjectCancels(
    SimWorld &world, const Rules &rules, const Actor &actor, const CancelProject &cancel)
{
	entt::registry &registry = world.Registry();
	const entt::entity entity =
	    rules.pIdentities->Find(Kind::Project, World::ProjectId(cancel.regionId, cancel.projectId));
	if (entity == entt::null)
		return Result::UnknownTarget;
	if (!Directs(registry, rules, actor, cancel.regionId))
		return Result::NotAuthorised;
	World::Project &project = registry.get<World::Project>(entity);
	if (project.phase != ProjectPhase::Queued && project.phase != ProjectPhase::Tendering)
		return Result::Closed;
	std::vector<entt::entity> open;
	for (const auto [tender, terms] : registry.view<const World::Tender>().each())
		if (terms.state == TenderState::Open && terms.regionId == cancel.regionId &&
		    terms.projectId == cancel.projectId)
			open.push_back(tender);
	for (const entt::entity tender : open)
		Withdrawn(world, rules, tender);
	project.phase = ProjectPhase::Cancelled;
	Prune(world, rules, cancel.regionId);
	Advance(registry, cancel.regionId);
	return Result::Succeeded;
}


// What the AI issuer offers for the totes of the item at the venue: Trade::Budget of its tender price
// with the premium; none for goods the venue has no price for.
std::optional<std::int64_t> Offered(
    SimWorld &world, const Rules &rules, const std::string &venueId, const std::string &itemId,
    std::uint64_t totes, double premium)
{
	const std::optional<std::int64_t> price = rules.pricer.tenderPrice(world, venueId, itemId);
	return price ? Trade::Budget(
	                   *price, static_cast<double>(totes) * rules.unitsPerTote.at(itemId), premium)
	             : std::nullopt;
}


// A region the AI develops with nothing under way queues its public port where its port site is open,
// from ports.publicAfterDays, and its treasury holds what the port's goods would be tendered for at its
// first venue (L85); otherwise the lowest rank it does not know (L79), of those it could work today
// with goods some venue makes; of equals, the first by project ID.
void Develop(SimWorld &world, const Rules &rules, const Area &area)
{
	entt::registry &registry = world.Registry();
	const std::string &regionId = area.regionId;
	if (Head(registry, regionId) != nullptr)
		return;
	if (!rules.portProjectId.empty() && !area.site.empty() &&
	    world.Clock().Step() >= rules.publicFrom &&
	    !registry.all_of<World::Construction>(rules.pIdentities->Require(Kind::Market, area.site)) &&
	    rules.pIdentities->Find(Kind::Project, World::ProjectId(regionId, rules.portProjectId)) ==
	        entt::null)
	{
		const Plan &port = rules.plans.at(rules.portProjectId);
		std::optional<std::int64_t> cost = 0;
		for (const Content::ItemTotes &input : port.inputs)
			if (const std::optional<std::int64_t> offered = Offered(
			        world, rules, area.venues.front(), input.itemId, input.totes, port.priorityPremium);
			    cost && offered)
				*cost += *offered;
			else
				cost.reset();
		if (cost && registry.get<const World::Account>(
		                        rules.pIdentities->Require(Kind::PublicAccount, regionId))
		                    .balance >= *cost)
		{
			(void)Enqueue(registry, rules, regionId, rules.portProjectId);
			return;
		}
	}
	const entt::entity region = rules.pIdentities->Require(Kind::Region, regionId);
	const auto &knowledge = registry.get<const World::Knowledge>(region);
	const auto &facilities = registry.get<const World::Facilities>(region);
	const std::pair<const std::string, Plan> *pNext = nullptr;
	for (const auto &entry : rules.plans)
	{
		const Plan &plan = entry.second;
		if (!plan.skillId.empty() && plan.supplied && !Taught(plan, knowledge) &&
		    Known(plan, knowledge) && Operational(plan, facilities) &&
		    (pNext == nullptr || plan.rank < pNext->second.rank))
			pNext = &entry;
	}
	if (pNext != nullptr)
		(void)Enqueue(registry, rules, regionId, pNext->first);
}


// The AI issuer's tenders, as kTenders gives them; reliefs only on a turn's last step.
void Issue(SimWorld &world, const Rules &rules, bool reliefs)
{
	ZoneScopedN("Manifest.Procurement.Issue");
	entt::registry &registry = world.Registry();
	const Content::ProcurementTuning &tuning = rules.tuning;
	for (const Area &area : rules.areas)
	{
		if (area.venues.empty())
			continue;

		// A player's region tenders under its policy, within its limit (D-110).
		World::Development *pPolicy = nullptr;
		std::int64_t committed = 0;
		if (!AiDeveloped(registry, rules, area.regionId))
		{
			pPolicy = registry.try_get<World::Development>(
			    rules.pIdentities->Require(Kind::Region, area.regionId));
			if (pPolicy == nullptr || !pPolicy->tender)
				continue;
			for (const auto [entity, tender] : registry.view<const World::Tender>().each())
				if (Live(tender) && tender.regionId == area.regionId)
					committed += tender.budget;
		}
		else
			Develop(world, rules, area);
		if (const World::Project *pHead = Head(registry, area.regionId); pHead != nullptr)
		{
			const std::string &projectId = pHead->projectId;
			const Plan &plan = rules.plans.at(projectId);
			// Tenders what the input still needs, or a lot of it: whether it did.
			const auto tendered = [&](const Content::ItemTotes &input)
			{
				std::uint64_t totes =
				    StillNeeded(registry, rules, area.regionId, projectId, input.itemId);
				const bool open = AnyLive(
				    registry,
				    [&](const World::Tender &tender)
				    {
					    return tender.regionId == area.regionId && tender.projectId == projectId &&
					           tender.itemId == input.itemId;
				    });
				if (totes == 0 || (open && plan.lotCredits == 0))
					return false;
				const auto budgetOf = [&](std::uint64_t count)
				{
					return Offered(
					    world, rules, area.venues.front(), input.itemId, count, plan.priorityPremium);
				};
				if (const std::optional<std::int64_t> one = budgetOf(1);
				    one && *one > 0 && plan.lotCredits > 0)
					totes = std::min(
					    totes,
					    std::max<std::uint64_t>(1, static_cast<std::uint64_t>(plan.lotCredits / *one)));
				const std::optional<std::int64_t> budget = budgetOf(totes);
				const Terms terms{area.regionId,      projectId,           "",
				                  input.itemId,       area.venues.front(), totes,
				                  budget.value_or(0), tuning.aiBidDays,    tuning.aiDeliveryDays};
				if (!budget)
					return false;
				if (pPolicy != nullptr && *budget > pPolicy->limit - committed)
				{
					pPolicy->wait = World::DevelopmentWait::SpendingLimit;
					return false;
				}
				const Result checked = Check(registry, rules, terms);
				if (pPolicy != nullptr && checked == Result::InsufficientFunds)
					pPolicy->wait = World::DevelopmentWait::InsufficientFunds;
				if (checked != Result::Succeeded)
					return false;
				Published(world, rules, terms);
				committed += *budget;
				if (pPolicy != nullptr)
					pPolicy->wait = World::DevelopmentWait::None;
				return true;
			};
			for (const Content::ItemTotes &input : plan.inputs)
				while (tendered(input) && plan.lotCredits > 0) {}
		}
	}
	if (!reliefs)
		return;
	for (const Trade::Relief &relief : rules.pricer.reliefs(world))
	{
		if (!AiDeveloped(registry, rules, relief.regionId))
			continue;
		const bool open = AnyLive(
		    registry, [&](const World::Tender &tender)
		    { return tender.regionId == relief.regionId && tender.needId == relief.needId; });
		const Terms terms{relief.regionId,      "",           relief.needId, relief.itemId,
		                  relief.venueId,       relief.totes, relief.budget, tuning.aiBidDays,
		                  tuning.aiDeliveryDays};
		if (!open && Check(registry, rules, terms) == Result::Succeeded)
			Published(world, rules, terms);
	}
}


// Whether a tender closed, or its contract ended, at the step.
bool AnyClosedAt(const entt::registry &registry, std::uint64_t step)
{
	for (const auto [entity, tender] : registry.view<const World::Tender>().each())
		if (!Live(tender) && tender.closed == step)
			return true;
	return false;
}


void Tenders(SimWorld &world, const Rules &rules)
{
	ZoneScopedN("Manifest.Procurement.Tenders");
	entt::registry &registry = world.Registry();
	const std::uint64_t now = world.Clock().Step();

	// An expedition cancelled before launch takes no more (L88): its open tenders are cancelled, their
	// budgets to the public account, and its awarded ones run on.
	std::vector<std::pair<std::string, entt::entity>> unwanted;
	for (const auto [entity, identity, tender] :
	     registry.view<const World::Identity, const World::Tender>().each())
		if (const entt::entity expedition =
		        ExpeditionOf(registry, rules, tender.regionId, tender.projectId);
		    tender.state == TenderState::Open && expedition != entt::null &&
		    registry.get<const World::Expedition>(expedition).phase ==
		        World::ExpeditionPhase::Cancelled)
			unwanted.emplace_back(identity.id, entity);
	std::ranges::sort(unwanted);
	for (const auto &[id, entity] : unwanted)
	{
		const std::string regionId = registry.get<const World::Tender>(entity).regionId;
		Withdrawn(world, rules, entity);
		Prune(world, rules, regionId);
	}
	std::vector<std::pair<std::string, entt::entity>> lapsing;
	std::vector<std::pair<std::string, entt::entity>> closing;
	for (const auto [entity, identity, tender] :
	     registry.view<const World::Identity, const World::Tender>().each())
	{
		if (tender.state == TenderState::Awarded && tender.deliveryClose <= now)
			lapsing.emplace_back(identity.id, entity);
		if (tender.state == TenderState::Open && tender.bidClose <= now)
			closing.emplace_back(identity.id, entity);
	}
	std::ranges::sort(lapsing);
	std::ranges::sort(closing);
	std::set<std::string, std::less<>> regions;

	// Defaults first, so a bond returned can fund an award closing in the same step.
	for (const auto &[id, entity] : lapsing)
	{
		regions.insert(registry.get<const World::Tender>(entity).regionId);
		Settle(world, rules, entity);
	}
	for (const auto &[id, entity] : closing)
	{
		regions.insert(registry.get<const World::Tender>(entity).regionId);
		AwardAt(world, rules, entity);
	}
	for (const std::string &regionId : regions)
		Prune(world, rules, regionId);

	// Ended now, by this system or by a command before it: a default's totes are tendered again.
	const bool ended = AnyClosedAt(registry, now);
	const bool turnEnds = World::EndsPeriod(now, rules.turnSteps);
	if (now == 0 || !closing.empty() || ended || turnEnds)
		Issue(world, rules, turnEnds);

	// On a step TendersNext always names, so passing steps over drops what stepping does.
	if (turnEnds)
		PruneUntaken(world, rules);
}


// The first step the tenders have to run in: the world's first, one a tender closed in, the next bid
// or delivery close or the turn's last step.
std::uint64_t TendersNext(const SimWorld &world, const Rules &rules)
{
	const std::uint64_t now = world.Clock().Step();
	if (now == 0 || AnyClosedAt(world.Registry(), now))
		return now;
	std::uint64_t next = World::LastStepOf(now, rules.turnSteps);
	for (const auto [entity, tender] : world.Registry().view<const World::Tender>().each())
	{
		if (tender.state == TenderState::Open)
			next = std::min(next, std::max(now, tender.bidClose));
		if (tender.state == TenderState::Awarded)
			next = std::min(next, std::max(now, tender.deliveryClose));
	}
	return next;
}


// Why a loaded project breaks its plan, or none: of no plan, worked past its steps or Done short of
// them, or holding what it does not need, an item it does not take, more than it takes, or anything
// once its inputs are consumed.
std::optional<std::string> Unplanned(
    const Rules &rules, const World::Project &project, const World::Stock &stock)
{
	const auto plan = rules.plans.find(project.projectId);
	if (plan == rules.plans.end())
		return std::format("'{}' names no project", project.projectId);
	const ProjectNeeds &needed = plan->second.needs;
	const bool done = project.phase == ProjectPhase::Done;
	if (done ? project.worked != needed.workSteps : project.worked >= needed.workSteps)
		return std::format(
		    "the project '{}' is worked {} of its {} steps", project.projectId, project.worked,
		    needed.workSteps);
	std::map<std::string, std::uint64_t, std::less<>> held;
	for (const World::Holding &holding : stock.holdings)
		held[holding.itemId] += holding.available + holding.reserved;
	for (const auto &[itemId, totes] : held)
	{
		const auto input = needed.inputs.find(itemId);

		// Delivered to before it starts, and kept when it is taken out of the queue (D-110).
		const bool holds = project.phase == ProjectPhase::Tendering ||
		                   project.phase == ProjectPhase::Queued ||
		                   project.phase == ProjectPhase::Cancelled;
		if (!holds || input == needed.inputs.end() || totes > input->second)
			return std::format(
			    "the project '{}' holds {} totes of '{}', more than it needs", project.projectId, totes,
			    itemId);
	}
	return std::nullopt;
}


std::shared_ptr<Rules> MakeRules(
    SimWorld &world, const Command::Requests &requests, World::Identities &identities,
    const Content::ContentSet &content)
{
	const Content::ScenarioDefinition &scenario = Content::SelectedScenario(content);
	auto rules = std::make_shared<Rules>();
	rules->pIdentities = &identities;
	rules->pRequests = &requests;
	rules->pricer = Trade::MakePricer(world, identities, content);
	rules->tuning = content.tuning.procurement;
	rules->bondBps = std::llround(content.tuning.procurement.performanceSecurityRate * Core::kWholeBps);
	rules->influenceShareBps =
	    std::llround(content.tuning.procurement.maxInfluenceShare * Core::kWholeBps);
	const World::Periods periods =
	    World::PeriodsOf(world.FixedStep(), content.tuning.economy.intervalSeconds);
	rules->stepsPerDay = periods.daySteps;
	rules->turnSteps = periods.turnSteps;
	rules->publicFrom = periods.daySteps * content.tuning.ports.publicAfterDays;
	std::set<std::string, std::less<>> made;
	for (const Content::VenueDefinition &venue : scenario.venues)
		for (const Content::MarketEntry &entry : venue.market)
			if (entry.production > 0.0)
				made.insert(entry.itemId);
	for (const Content::ProjectDefinition &project : content.tuning.projects)
	{
		Plan plan;
		plan.inputs = project.inputs;
		for (const Content::ItemTotes &input : project.inputs)
			plan.needs.inputs.emplace(input.itemId, input.totes);
		plan.needs.workSteps = Steps(project.workDays, world.FixedStep());
		plan.supplied = std::ranges::all_of(
		    project.inputs,
		    [&](const Content::ItemTotes &input) { return made.contains(input.itemId); });
		plan.skills = project.requiredSkills;
		if (project.rank > 1)
			plan.skills.push_back({project.teachesSkill, project.rank - 1});
		plan.facility = project.facility;
		plan.recipeId = project.unlocksRecipe;
		plan.skillId = project.teachesSkill;
		plan.rank = project.rank;
		plan.port = project.buildsPort;
		if (project.buildsPort)
			rules->portProjectId = project.projectId;
		plan.climbKept = content.tuning.ranks.climbKept;
		plan.priorityPremium = project.priorityPremium;
		plan.lotCredits = project.lotCredits;
		rules->plans.emplace(project.projectId, std::move(plan));
	}
	for (const Content::RegionDefinition &region : scenario.regions)
	{
		Area &area = rules->areas.emplace_back();
		area.regionId = region.regionId;
		for (const Content::VenueDefinition &venue : scenario.venues)
			if (std::ranges::find(
			        venue.regions, region.regionId, &Content::RegionSelection::regionId) !=
			    venue.regions.end())
				area.venues.push_back(venue.venueId);
		for (const Content::VenueDefinition &venue : scenario.venues)
			if (venue.site == region.regionId)
				area.site = venue.venueId;
	}
	for (const Core::ItemNode &item : content.gameMode.items)
		rules->unitsPerTote.emplace(item.itemId, Content::UnitsPerTote(item));
	rules->expeditions = content.tuning.expeditions;
	return rules;
}
} // namespace


std::uint64_t Steps(std::uint32_t days, double fixedStep)
{
	return Jettison::Time::StepsFor(
	           static_cast<double>(days * Jettison::Time::kSecondsPerDay), fixedStep,
	           Jettison::Time::StepRounding::Nearest, 1)
	    .value();
}


std::string TenderId(
    std::string_view regionId, std::string_view purpose, std::string_view itemId, std::uint64_t count)
{
	return std::format("{}:{}:{}:{}", regionId, purpose, itemId, count);
}


void RegisterTypes()
{
	static const bool registered = []
	{
		Command::RegisterTypes();
		using namespace Jettison::Reflect;
		constexpr Attribute kSaved = Attribute::Saved;
		RegisterType<Queue>("Manifest.Procurement.Queue")
		    .Field<&Queue::regionId>("regionId", kSaved)
		    .Field<&Queue::projectId>("projectId", kSaved);
		RegisterType<SetDevelopment>("Manifest.Procurement.SetDevelopment")
		    .Field<&SetDevelopment::regionId>("regionId", kSaved)
		    .Field<&SetDevelopment::tender>("tender", kSaved)
		    .Field<&SetDevelopment::limit>("limit", kSaved);
		RegisterType<CancelProject>("Manifest.Procurement.CancelProject")
		    .Field<&CancelProject::regionId>("regionId", kSaved)
		    .Field<&CancelProject::projectId>("projectId", kSaved);
		RegisterType<Publish>("Manifest.Procurement.Publish")
		    .Field<&Publish::regionId>("regionId", kSaved)
		    .Field<&Publish::projectId>("projectId", kSaved)
		    .Field<&Publish::itemId>("itemId", kSaved)
		    .Field<&Publish::venueId>("venueId", kSaved)
		    .Field<&Publish::totes>("totes", kSaved)
		    .Field<&Publish::budget>("budget", kSaved)
		    .Field<&Publish::bidDays>("bidDays", kSaved)
		    .Field<&Publish::deliveryDays>("deliveryDays", kSaved);
		RegisterType<Cancel>("Manifest.Procurement.Cancel")
		    .Field<&Cancel::tenderId>("tenderId", kSaved);
		RegisterType<Bid>("Manifest.Procurement.Bid")
		    .Field<&Bid::tenderId>("tenderId", kSaved)
		    .Field<&Bid::companyId>("companyId", kSaved)
		    .Field<&Bid::total>("total", kSaved)
		    .Field<&Bid::revision>("revision", kSaved)
		    .Field<&Bid::influence>("influence", kSaved);
		RegisterType<Withdraw>("Manifest.Procurement.Withdraw")
		    .Field<&Withdraw::tenderId>("tenderId", kSaved)
		    .Field<&Withdraw::companyId>("companyId", kSaved);
		RegisterType<Deliver>("Manifest.Procurement.Deliver")
		    .Field<&Deliver::tenderId>("tenderId", kSaved)
		    .Field<&Deliver::shipId>("shipId", kSaved);
		RegisterType<Abandon>("Manifest.Procurement.Abandon")
		    .Field<&Abandon::tenderId>("tenderId", kSaved);
		Freight::RegisterTypes();
		return true;
	}();
	(void)registered;
}


void Register(
    SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Content::ContentSet &content)
{
	std::shared_ptr<const Rules> rules = MakeRules(world, requests, identities, content);
	world.AddLoadCheck(
	    [rules](const entt::registry &loaded, double /*simSeconds*/) -> std::optional<std::string>
	    {
		    for (const auto [entity, project, stock] :
		         loaded.view<const World::Project, const World::Stock>().each())
			    if (std::optional<std::string> problem = Unplanned(*rules, project, stock))
				    return problem;
		    return std::nullopt;
	    });

	requests.Register<Queue>(
	    std::string{kQueue}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const Queue &queue)
	    { return Queues(on, *rules, actor, queue); });
	requests.Register<SetDevelopment>(
	    std::string{kSetDevelopment}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const SetDevelopment &set)
	    { return DevelopmentSet(on, *rules, actor, set); });
	requests.Register<CancelProject>(
	    std::string{kCancelProject}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const CancelProject &cancel)
	    { return ProjectCancels(on, *rules, actor, cancel); });
	requests.Register<Publish>(
	    std::string{kPublish}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const Publish &publish)
	    { return Publishes(on, *rules, actor, publish); });
	requests.Register<Cancel>(
	    std::string{kCancel}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const Cancel &cancel)
	    { return Cancels(on, *rules, actor, cancel); });
	requests.Register<Bid>(
	    std::string{kBid}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const Bid &bid)
	    { return Bids(on, *rules, actor, bid); });
	requests.Register<Deliver>(
	    std::string{kDeliver}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const Deliver &deliver)
	    { return Delivers(on, *rules, actor, deliver); });
	requests.Register<Abandon>(
	    std::string{kAbandon}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const Abandon &abandon)
	    { return Abandons(on, *rules, actor, abandon); });
	requests.Register<Withdraw>(
	    std::string{kWithdraw}, kVersion, Command::ActorKind::Principal,
	    [rules](SimWorld &on, const Actor &actor, const Withdraw &withdraw)
	    { return Withdraws(on, *rules, actor, withdraw); });

	using Jettison::Ecs::Access;
	world.RegisterSystem(
	    {.name = std::string{kTenders},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access =
	         Access::Of<
	             World::Region, World::Organisation, World::Knowledge, World::Facilities, World::Pantry,
	             World::Order, World::Broker, World::Company, World::Development, World::Construction>()
	             .Writing<
	                 World::Tender, World::Account, World::Identity, World::Bid, World::Development,
	                 World::Project, World::Stock, World::Expedition>(),
	     .after = {std::string{Trade::kExpiry}},
	     .run = [rules, &world](entt::registry &, double) { Tenders(world, *rules); },
	     .before = {std::string{Trade::kEconomy}}},
	    {.next = [rules](const SimWorld &target) { return TendersNext(target, *rules); }});
	world.RegisterSystem(
	    {.name = std::string{kProjects},
	     .phase = Jettison::Ecs::TickPhase::Simulation,
	     .access = Access::Of<World::Facilities, World::Identity>()
	                   .Writing<World::Project, World::Stock, World::Knowledge>(),
	     .after = {std::string{kTenders}},
	     .run = [rules, &world](entt::registry &, double) { Work(world, *rules); },
	     .before = {std::string{Trade::kEconomy}}},
	    {.next = [rules](const SimWorld &target) { return WorkNext(target, *rules); },
	     .skip = [](SimWorld &target, std::uint64_t passed, double) { WorkSkip(target, passed); }});
	Freight::Register(world, requests, identities, content);
}
} // namespace Manifest::Procurement
