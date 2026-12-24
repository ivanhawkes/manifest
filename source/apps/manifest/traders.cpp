// manifest-traders <options> [--players <n>] [--hours <h>] [--every <h>] [--activity <directory>]
// [--established <bps>] [--visits <minutes>] [--jobs <n>] [--monopoly <venue> [--haul <bps>]
// [--handling <bps>]]: balances trading without a server (L01, L76), its activity log in the directory
// where one is given. It provisions the players and puts each one's ship on a standing policy, as
// manifest-bot does, each standing in for one of the world's own traders (World::Policy's worldTrader)
// but the jobs, then steps the world, printing each trade as it is chosen and, every few hours, how
// many ships make for each venue, what the companies hold, what they have hauled and how the regions
// fare. Established, the world is one well under way (the user's, 2026-12-09): the companies start with
// 50,000 to 500,000 credits, and Bot1 is a magnate who governs the Phestos Highlands, owns the
// scenario's freighter and pulse carrier and scales every fare of Phestos's gates to the basis points.
// With visits, each ship stands in for a player who looks in only in an evening of three hours and
// three visits of so many minutes a day (L76): its policy is on only then, unhandicapped as the world's
// own traders are. The jobs, spread among them, are players' ships on standing policies, handicapped as
// players' are and always on, so the two trade side by side in one world. With a monopoly, a player
// with no ship on a policy directs the venue's operator and holds its haul and handling (L49) at the
// rates given, or at the tuning's, so that the two runs differ in nothing else. A development tool, not
// shipped. A start that fails exits 1, a bad command line 2.
#include <manifest/company/Company.h>
#include <manifest/content/Content.h>
#include <manifest/host/ActivityLog.h>
#include <manifest/host/Start.h>
#include <manifest/policy/Policy.h>
#include <manifest/procurement/Procurement.h>
#include <manifest/space/Lanes.h>
#include <manifest/travel/Travel.h>
#include <manifest/types/Pricing.h>
#include <manifest/world/State.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/core/Log.h>
#include <jettison/core/Text.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/sim/SimWorld.h>

namespace
{
using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::World::Kind;

constexpr std::uint64_t kStepsPerMinute = 3'600;
constexpr std::uint64_t kMinutesPerHour = 60;
constexpr std::uint64_t kMinutesPerDay = 24 * kMinutesPerHour;

// The player L76 tunes a ship on its own against: an evening of three hours and three short visits a
// day, from the run's start at midnight.
constexpr std::uint64_t kEveningHour = 19;
constexpr std::uint64_t kEveningHours = 3;
constexpr std::array<std::uint64_t, 3> kVisitHours{8, 12, 16};


struct Arguments
{
	std::uint64_t players{60};
	std::uint64_t hours{48};
	std::uint64_t every{6};
	std::string activity;

	// The magnate's gates' fare scale; 0 for a new world.
	std::uint64_t established{0};

	// The minutes of each short visit of a player, whose ships trade only in their visits; 0 for ships
	// always on their policies.
	std::uint64_t visits{0};

	// How many of the ships are players' on standing policies (L76's measure in one world).
	std::uint64_t jobs{0};

	// The venue a player holds the haul and handling of, none if empty, at these rates; 0 for the
	// tuning's.
	std::string monopoly;
	std::uint64_t haul{0};
	std::uint64_t handling{0};
};


int Usage()
{
	std::fputs(
	    std::format(
	        "usage: manifest-traders {} [--players <n>] [--hours <h>] [--every <h>] "
	        "[--activity <directory>] [--established <bps>] [--visits <minutes>] [--jobs <n>] "
	        "[--monopoly <venue> [--haul <bps>] [--handling <bps>]]\n",
	        Manifest::Host::kOptionsUsage)
	        .c_str(),
	    stderr);
	return Jettison::Core::kUsageExitCode;
}


std::optional<Arguments> ParseArguments(const std::vector<std::string_view> &rest)
{
	Arguments arguments;
	if (rest.size() % 2 != 0)
		return std::nullopt;
	for (std::size_t index = 0; index < rest.size(); index += 2)
	{
		if (rest[index] == "--activity")
		{
			arguments.activity = rest[index + 1];
			continue;
		}
		if (rest[index] == "--monopoly")
		{
			arguments.monopoly = rest[index + 1];
			continue;
		}
		std::uint64_t *pValue = rest[index] == "--players"       ? &arguments.players
		                        : rest[index] == "--hours"       ? &arguments.hours
		                        : rest[index] == "--every"       ? &arguments.every
		                        : rest[index] == "--established" ? &arguments.established
		                        : rest[index] == "--visits"      ? &arguments.visits
		                        : rest[index] == "--jobs"        ? &arguments.jobs
		                        : rest[index] == "--haul"        ? &arguments.haul
		                        : rest[index] == "--handling"    ? &arguments.handling
		                                                         : nullptr;
		const std::string_view text = rest[index + 1];
		if (!pValue)
			return std::nullopt;
		*pValue = Jettison::Core::ParseNumber<std::uint64_t>(text).value_or(0);
		if (*pValue == 0)
			return std::nullopt;
	}
	if (arguments.jobs > arguments.players)
		return std::nullopt;
	return arguments;
}


// Whether the player looks in at the minute of the run (Arguments::visits): always without visits.
bool Visiting(std::uint64_t minute, std::uint64_t visits)
{
	const std::uint64_t at = minute % kMinutesPerDay;
	const auto within = [at](std::uint64_t hour, std::uint64_t minutes)
	{ return at >= hour * kMinutesPerHour && at < hour * kMinutesPerHour + minutes; };
	return visits == 0 || within(kEveningHour, kEveningHours * kMinutesPerHour) ||
	       std::ranges::any_of(kVisitHours, [&](std::uint64_t hour) { return within(hour, visits); });
}


// Steps to the step, quiet ones passed over: how many ran in full, which is what a run's time goes on.
std::uint64_t StepTo(
    Jettison::Sim::SimWorld &world, std::uint64_t step, Manifest::Host::ActivityLog *pActivity)
{
	return Manifest::Host::ForwardTo(
	    world, step,
	    [&](std::vector<Jettison::Sim::SimEvent> events)
	    {
		    if (pActivity)
			    pActivity->Add(world.Registry(), events, world.Clock().Step());
	    });
}


template <typename T>
void Run(
    Jettison::Sim::SimWorld &world, const Manifest::Host::Services &services, const Actor &actor,
    Manifest::Host::ActivityLog *pActivity, std::string_view command, std::uint32_t version,
    const T &payload)
{
	const std::uint64_t sequence =
	    services.requests.Submit(world, actor, command, version, payload).sequence;
	(void)StepTo(world, world.Clock().Step() + 1, pActivity);
	const auto completed = services.requests.Outcome(actor, sequence);
	if (!completed || completed->result != Manifest::Command::Result::Succeeded)
		throw std::runtime_error{std::format("{} did not succeed for {}", command, actor.id)};
}


// The venue the job's ship makes for or is at, by its phase.
const std::string &Target(const Manifest::World::Job &job)
{
	return job.phase == Manifest::World::Phase::ToDestination ||
	               job.phase == Manifest::World::Phase::Selling
	           ? job.destinationId
	           : job.sourceId;
}


constexpr std::string_view kMagnate = "Bot1";


// The companies' wealth and the magnate's homeworld, ships and gates, as Arguments::established says.
void Establish(
    Jettison::Sim::SimWorld &world, const Manifest::Host::Services &services,
    Manifest::Host::ActivityLog *pActivity, std::uint64_t scaleBps)
{
	constexpr std::int64_t kMagnateCredits = 20'000'000;
	constexpr std::int64_t kWealthStep = 50'000;
	constexpr std::int64_t kWealthSteps = 10;
	constexpr std::int64_t kDevelopmentLimit = 2'000'000;
	const std::string home = "RegionPhestosHighlands";
	entt::registry &registry = world.Registry();
	std::string magnateId;
	std::int64_t number = 0;
	for (const auto &[entity, identity, company] :
	     registry.view<const Manifest::World::Identity, const Manifest::World::Company>().each())
	{
		if (!company.principalId.starts_with("Bot"))
			continue;
		const bool magnate = company.principalId == kMagnate;
		if (magnate)
			magnateId = identity.id;
		registry
		    .get<Manifest::World::Account>(services.identities.Find(Kind::CompanyAccount, identity.id))
		    .balance = magnate ? kMagnateCredits : (1 + number++ % kWealthSteps) * kWealthStep;
	}
	const auto act = [&](std::string_view command, std::uint32_t version, const auto &payload)
	{
		Run(world, services, Actor{ActorKind::Principal, std::string{kMagnate}}, pActivity, command,
		    version, payload);
	};
	namespace Company = Manifest::Company;
	namespace Procurement = Manifest::Procurement;
	act(Company::kFound, Company::kVersion, Company::Found{home, magnateId, "Highlands"});
	act(Company::kApply, Company::kVersion, Company::Apply{"OrganisationAlbaPortAuthority"});
	for (const char *pGrant : {"GrantFreighterMedium", "GrantPulseCarrier"})
		act(Company::kClaim, Company::kVersion, Company::Claim{pGrant});

	// Its development: the last rank of each skill, tendered for it.
	for (const char *pSkill :
	     {"Agriculture", "Irrigation", "WaterTreatment", "Mining", "Smelting", "Construction"})
		act(Procurement::kQueue, Procurement::kVersion,
		    Procurement::Queue{home, std::format("Project{}5", pSkill)});
	act(Procurement::kSetDevelopment, Procurement::kVersion,
	    Procurement::SetDevelopment{home, true, kDevelopmentLimit});
	const std::string &governorId =
	    registry.get<const Manifest::World::Region>(services.identities.Find(Kind::Region, home))
	        .governorId;
	std::vector<std::string> gates;
	for (const auto &[entity, fare] : registry.view<const Manifest::World::GateFare>().each())
		if (fare.operatorId == governorId)
			gates.push_back(fare.gateId);
	for (const std::string &gateId : gates)
		act(Manifest::Travel::kSetFareScale, Manifest::Travel::kVersion,
		    Manifest::Travel::SetFareScale{gateId, static_cast<int>(scaleBps)});
}


// A player who directs the operator of Arguments::monopoly, and the rates they post there.
void Monopolise(
    Jettison::Sim::SimWorld &world, const Manifest::Host::Services &services,
    Manifest::Host::ActivityLog *pActivity, const Arguments &arguments)
{
	entt::registry &registry = world.Registry();
	const std::string name = "Monopolist";
	Run(world, services, Actor{ActorKind::Administrator, "Host"}, pActivity,
	    Manifest::Company::kProvision, Manifest::Company::kVersion,
	    Manifest::Company::Provision{name, name, name + " Co", name + " Ship"});
	const entt::entity broker = services.identities.Find(Kind::Broker, arguments.monopoly);
	if (broker == entt::null)
		throw std::runtime_error{std::format("no venue '{}'", arguments.monopoly)};
	registry
	    .get<Manifest::World::Organisation>(services.identities.Require(
	        Kind::Organisation, registry.get<const Manifest::World::Broker>(broker).operatorId))
	    .principalId = name;
	Manifest::World::Fees fees = registry.get<const Manifest::World::Fees>(
	    services.identities.Require(Kind::Market, arguments.monopoly));
	if (arguments.haul != 0)
		fees.haulBps = static_cast<int>(arguments.haul);
	if (arguments.handling != 0)
		fees.handlingBps = static_cast<int>(arguments.handling);
	Run(world, services, Actor{ActorKind::Principal, name}, pActivity, Manifest::Company::kSetFees,
	    Manifest::Company::kVersion, Manifest::Company::SetFees{arguments.monopoly, std::move(fees)});
}


// Each venue's prices, its best asks over the base prices of what its people need, at the station and
// brought down to them, and of all it sells, the mean of each, its haul's last hour and its takings,
// for what one leg's owner does to them (L49).
void ReportVenues(const entt::registry &registry, const Manifest::Content::ContentSet &content)
{
	const auto microcredits = [&content](const std::string &itemId)
	{
		constexpr double kMicro = 1e6;
		return Manifest::Core::BasePrice(Manifest::Content::FindItem(content, itemId)->basePrice)
		           .value()
		           .ToDouble() *
		       kMicro;
	};
	std::map<std::string, std::pair<Manifest::World::Haulage, std::int64_t>> venues;
	std::map<std::string, double> hauls;
	for (const auto &[entity, identity, haulage, fees] :
	     registry
	         .view<
	             const Manifest::World::Identity, const Manifest::World::Haulage,
	             const Manifest::World::Fees>()
	         .each())
	{
		venues[identity.id].first = haulage;
		hauls[identity.id] = fees.haulBps / static_cast<double>(Manifest::Core::kWholeBps);
	}
	for (const auto &[entity, identity, account] :
	     registry.view<const Manifest::World::Identity, const Manifest::World::Account>().each())
		if (identity.kind == Kind::VenueAccount && venues.contains(identity.id))
			venues[identity.id].second = account.balance;
	for (const auto &[entity, reports] : registry.view<const Manifest::World::Reports>().each())
		for (const Manifest::World::Report &report : reports.reports)
		{
			std::map<std::string, double> asked;
			double all = 0.0;
			for (const Manifest::World::Line &line : report.lines)
				if (const double base = microcredits(line.itemId); line.Ask() > 0 && base > 0.0)
					all += asked[line.itemId] = static_cast<double>(line.Ask()) / base;
			double needs = 0.0;
			int met = 0;
			for (const Manifest::Content::NeedDefinition &need : content.tuning.needs)
			{
				double least = 0.0;
				for (const Manifest::Content::ItemSelection &item : need.items)
					if (const auto ask = asked.find(item.itemId);
					    ask != asked.end() && (least == 0.0 || ask->second < least))
						least = ask->second;
				needs += least;
				met += least > 0.0 ? 1 : 0;
			}
			const auto &[haulage, takings] = venues[report.venueId];
			std::fputs(
			    std::format(
			        "venue {}: needs {:.3f} of base, {:.3f} brought down ({} on sale), goods {:.3f}, "
			        "haul {} up {} down of {} {} waiting, account {}\n",
			        report.venueId, needs / std::max(met, 1),
			        needs / std::max(met, 1) + (met > 0 ? hauls[report.venueId] : 0.0), met,
			        all / std::max(1.0, static_cast<double>(asked.size())), haulage.up, haulage.down,
			        haulage.capacity, haulage.waiting, takings)
			        .c_str(),
			    stdout);
		}
}


struct Trader
{
	entt::entity ship{entt::null};
	entt::entity account{entt::null};
	Manifest::World::Job last;

	// Not counted in the companies' wealth.
	bool magnate{false};

	// A player's ship on a standing policy (Arguments::jobs), counted apart.
	bool job{false};
};


void Report(
    const entt::registry &registry, const std::vector<Trader> &traders, std::uint64_t minute,
    std::uint64_t full, std::uint64_t hauled, std::uint64_t hauledByJobs)
{
	std::map<std::string, int> making;
	std::map<std::string, int> trades;
	std::int64_t wealth = 0;
	std::int64_t companies = 0;
	std::int64_t jobWealth = 0;
	std::int64_t jobs = 0;
	std::set<std::string> jobCompanies;
	std::optional<std::int64_t> magnate;
	int blocked = 0;
	int laden = 0;
	for (const Trader &trader : traders)
	{
		const auto &job = registry.get<const Manifest::World::Job>(trader.ship);
		++making[Target(job)];
		++trades[std::format("{} {}>{}", job.itemId, job.sourceId, job.destinationId)];
		const std::int64_t balance =
		    registry.get<const Manifest::World::Account>(trader.account).balance;
		if (trader.magnate)
			magnate = magnate.value_or(balance) + job.cost;
		if (trader.job)
		{
			jobWealth += balance + job.cost;
			++jobs;
			jobCompanies.insert(registry.get<const Manifest::World::Ship>(trader.ship).companyId);
		}
		wealth += trader.magnate || trader.job ? 0 : balance + job.cost;
		companies += trader.magnate || trader.job ? 0 : 1;
		blocked += job.blockage != Manifest::World::Blockage::None ? 1 : 0;
		laden += job.blockage != Manifest::World::Blockage::None && job.totes > 0 ? 1 : 0;
	}
	const auto line = [](const std::map<std::string, int> &counts)
	{
		std::vector<std::pair<int, std::string>> most;
		most.reserve(counts.size());
		for (const auto &[name, count] : counts)
			most.emplace_back(count, name);
		std::ranges::sort(most, std::greater{});
		std::string text;
		for (const auto &[count, name] : most)
			text += std::format(" {}={}", name.empty() ? "none" : name, count);
		return text;
	};
	// How far each journey under way has got, for ships that never arrive.
	std::map<std::string, int> legs;
	for (const Trader &trader : traders)
		if (const auto *pJourney = registry.try_get<const Manifest::World::Journey>(trader.ship);
		    pJourney && !pJourney->Ended())
			++legs
			    [registry.all_of<Manifest::Space::OnLane>(trader.ship) ? "OnLane"
			     : pJourney->leg == Manifest::World::Leg::Transiting   ? "AtGate"
			     : pJourney->leg == Manifest::World::Leg::Cruising     ? "Cruising"
			                                                           : "NearStation"];
	std::fputs(("legs:" + line(legs) + "\n").c_str(), stdout);

	// Whether goods are still made and people supplied: the batches under way and those finished with
	// no room for their goods, and the regions' condition and shortages.
	std::size_t batches = 0;
	std::ptrdiff_t waiting = 0;
	for (const auto &[entity, production] : registry.view<const Manifest::World::Production>().each())
	{
		batches += production.batches.size();
		waiting += std::ranges::count_if(
		    production.batches,
		    [](const Manifest::World::Batch &batch) { return batch.progress >= batch.duration; });
	}
	double regions = 0.0;
	double health = 0.0;
	double happiness = 0.0;
	double worst = 100.0;
	for (const auto &[entity, region] : registry.view<const Manifest::World::Region>().each())
	{
		regions += 1.0;
		health += region.health;
		happiness += region.happiness;
		worst = std::min({worst, region.health, region.happiness});
	}

	// How far each region has developed (D-139): its ranks' mean, how well they are kept up, its health
	// and happiness, its treasury and employer in thousands, what it is building with the totes its
	// contracts have brought, and the needs it goes short of, with the share unmet over the last hour.
	std::map<std::string, std::string> building;
	for (const auto &[entity, project] : registry.view<const Manifest::World::Project>().each())
		if (project.phase == Manifest::World::ProjectPhase::Tendering ||
		    project.phase == Manifest::World::ProjectPhase::Working)
			building[project.regionId] =
			    (project.phase == Manifest::World::ProjectPhase::Working ? "+" : "?") +
			    project.projectId;
	std::map<std::string, std::uint64_t> brought;
	for (const auto &[entity, tender] : registry.view<const Manifest::World::Tender>().each())
		brought[tender.regionId + tender.projectId] += tender.delivered;
	for (auto &[regionId, project] : building)
		project += std::format("({})", brought[regionId + project.substr(1)]);
	std::map<std::string, std::map<Kind, std::int64_t>> accounts;
	for (const auto &[entity, identity, account] :
	     registry.view<const Manifest::World::Identity, const Manifest::World::Account>().each())
		accounts[identity.id][identity.kind] = account.balance / 1'000;
	constexpr double kShort = 0.005;
	std::map<std::string, std::string> unmet;
	for (const auto &[entity, identity, pantry] :
	     registry.view<const Manifest::World::Identity, const Manifest::World::Pantry>().each())
		for (const Manifest::World::Unmet &need : pantry.unmet)
			if (need.pressure >= kShort)
				unmet[identity.id] += std::format(" {}={:.2f}", need.needId, need.pressure);
	for (const auto &[entity, identity, region, knowledge] :
	     registry
	         .view<
	             const Manifest::World::Identity, const Manifest::World::Region,
	             const Manifest::World::Knowledge>()
	         .each())
	{
		double ranks = 0.0;
		double kept = 0.0;
		for (const Manifest::World::SkillRank &skill : knowledge.skills)
		{
			ranks += skill.rank;
			kept += skill.kept;
		}
		const double skills = std::max(1.0, static_cast<double>(knowledge.skills.size()));
		const auto *pGrid = registry.try_get<const Manifest::World::Grid>(entity);
		const std::string power = pGrid == nullptr ? std::string{}
		                                           : std::format(
		                                                 " power {:.0f}/{:.0f}MW of {:.0f}",
		                                                 pGrid->made, pGrid->drawn, pGrid->capacity);
		const auto *pCompute = registry.try_get<const Manifest::World::Compute>(entity);
		const std::string compute =
		    pCompute == nullptr ? std::string{}
		                        : std::format(
		                              " compute {:.1f}/{:.1f} of {:.1f} AI {:.2f}", pCompute->made,
		                              pCompute->wanted, pCompute->capacity, pCompute->capability);
		std::fputs(
		    std::format(
		        "region {}: rank {:.2f} kept {:.2f} health {:.0f} happiness {:.0f} treasury {}k "
		        "employer "
		        "{}k households {}k tax {} income {}{}{} {}{}\n",
		        identity.id, ranks / skills, kept / skills, region.health, region.happiness,
		        accounts[identity.id][Kind::PublicAccount],
		        accounts[identity.id][Kind::EmployerAccount],
		        accounts[identity.id][Kind::HouseholdAccount], region.wageTaxBps,
		        region.basicIncomeOn ? region.basicIncome : 0, power, compute, building[identity.id],
		        unmet[identity.id])
		        .c_str(),
		    stdout);
	}
	std::map<std::string, int> tenders;
	for (const auto &[entity, tender] : registry.view<const Manifest::World::Tender>().each())
		if (!tender.projectId.empty())
		{
			using enum Manifest::World::TenderState;
			const bool taken =
			    tender.state == Open || tender.state == Awarded || tender.state == Fulfilled;
			++tenders[taken ? std::string{Jettison::Reflect::EnumName(tender.state)} : "Untaken"];
		}
	std::fputs(("project tenders:" + line(tenders) + "\n").c_str(), stdout);

	// The contracts companies have won, project and relief alike, by how they stand: whether ships on
	// policies deliver them (L76).
	std::map<std::string, int> contracts;
	for (const auto &[entity, tender] : registry.view<const Manifest::World::Tender>().each())
		if (!tender.companyId.empty())
			++contracts
			    [(jobCompanies.contains(tender.companyId) ? "job" : "") +
			     std::string{Jettison::Reflect::EnumName(tender.state)}];
	std::fputs(("contracts:" + line(contracts) + "\n").c_str(), stdout);

	// What each class owns of what it would, the regions' mean, and its funds in thousands, from the
	// poorest.
	std::vector<std::pair<double, double>> classes;
	for (const auto &[entity, pantry] : registry.view<const Manifest::World::Pantry>().each())
	{
		classes.resize(std::max(classes.size(), pantry.classes.size()));
		for (std::size_t at = 0; at < pantry.classes.size(); ++at)
		{
			classes[at].first += pantry.classes[at].possessions / regions;
			classes[at].second += pantry.classes[at].funds / 1'000.0;
		}
	}
	std::string owned = "classes:";
	for (const auto &[possessions, funds] : classes)
		owned += std::format(" {:.2f} ({:.0f}k)", possessions, funds);
	std::fputs((owned + "\n").c_str(), stdout);
	int shortOf = 0;
	for (const auto &[entity, pantry] : registry.view<const Manifest::World::Pantry>().each())
		shortOf += pantry.severity > 0.0 ? 1 : 0;
	std::fputs(
	    std::format(
	        "world: {} totes hauled, {} by jobs, {} batches, {} waiting; health {:.1f}, happiness "
	        "{:.1f}, "
	        "worst {:.1f}, {} of {} regions short; {} blocked laden\n",
	        hauled, hauledByJobs, batches, waiting, health / regions, happiness / regions, worst,
	        shortOf, regions, laden)
	        .c_str(),
	    stdout);
	if (magnate)
		std::fputs(std::format("magnate: {} credits\n", *magnate).c_str(), stdout);
	if (jobs > 0)
		std::fputs(std::format("jobs: wealth {} a company\n", jobWealth / jobs).c_str(), stdout);
	std::fputs(
	    std::format(
	        "hour {}: {} full steps, wealth {} a company, {} blocked; {} venues:{}; {} trades:{}\n",
	        minute / kMinutesPerHour, full, wealth / std::max<std::int64_t>(companies, 1), blocked,
	        making.size(), line(making), trades.size(), line(trades))
	        .c_str(),
	    stdout);
	std::fflush(stdout);
}


void Trade(const Manifest::Host::Options &options, const Arguments &arguments)
{
	const auto session = Manifest::Host::Start(options);
	Jettison::Sim::SimWorld &world = session->World();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	entt::registry &registry = world.Registry();
	std::optional<Manifest::Host::ActivityLog> activity;
	if (!arguments.activity.empty())
		activity.emplace(arguments.activity, world.FixedStep());
	Manifest::Host::ActivityLog *pActivity = activity ? &*activity : nullptr;
	for (std::uint64_t number = 1; number <= arguments.players; ++number)
	{
		const std::string name = std::format("Bot{}", number);
		Run(world, services, Actor{ActorKind::Administrator, "Host"}, pActivity,
		    Manifest::Company::kProvision, Manifest::Company::kVersion,
		    Manifest::Company::Provision{name, name, name + " Co", name + " Ship"});
	}
	if (arguments.established != 0)
		Establish(world, services, pActivity, arguments.established);
	if (!arguments.monopoly.empty())
		Monopolise(world, services, pActivity, arguments);
	std::vector<Trader> traders;
	std::vector<std::pair<std::string, std::string>> ships;
	for (const auto &[entity, identity, ship] :
	     registry.view<const Manifest::World::Identity, const Manifest::World::Ship>().each())
	{
		const std::string &principal = registry
		                                   .get<const Manifest::World::Company>(
		                                       services.identities.Find(Kind::Company, ship.companyId))
		                                   .principalId;
		if (!principal.starts_with("Bot"))
			continue;
		ships.emplace_back(principal, identity.id);

		// The jobs spread evenly among the ships.
		const std::uint64_t number = ships.size();
		traders.push_back(
		    {entity,
		     services.identities.Find(Kind::CompanyAccount, ship.companyId),
		     {},
		     arguments.established != 0 && principal == kMagnate,
		     number * arguments.jobs / arguments.players >
		         (number - 1) * arguments.jobs / arguments.players});
	}

	// Each ship's policy, set off so that its job decides nothing before the tool marks the rest as the
	// world's own traders, which a player's company is not, then turned on, the jobs' always and the
	// rest's only in visits, between steps so that a visit's first decision is the world's trader's
	// too.
	for (std::size_t index = 0; index < ships.size(); ++index)
	{
		Run(world, services, Actor{ActorKind::Principal, ships[index].first}, pActivity,
		    Manifest::Policy::kSet, Manifest::Policy::kVersion,
		    Manifest::Policy::Set{
		        ships[index].second, false, 0, 0, 0, true, Manifest::Policy::BotMarginBps(index + 1)});
		registry.get<Manifest::World::Policy>(traders[index].ship).worldTrader = !traders[index].job;
	}
	const auto setPolicies = [&](bool enabled)
	{
		for (const Trader &trader : traders)
			registry.get<Manifest::World::Policy>(trader.ship).enabled = enabled || trader.job;
	};
	bool visiting = Visiting(0, arguments.visits);
	setPolicies(visiting);

	const std::uint64_t start = world.Clock().Step();
	std::uint64_t full = 0;
	std::uint64_t hauled = 0;
	std::uint64_t hauledByJobs = 0;
	for (std::uint64_t minute = 0; minute <= arguments.hours * kMinutesPerHour; ++minute)
	{
		full += StepTo(world, start + minute * kStepsPerMinute, pActivity);
		if (Visiting(minute, arguments.visits) != visiting)
			setPolicies(visiting = !visiting);
		if (pActivity)
			pActivity->Write(world.Clock().Step());
		for (std::size_t index = 0; index < traders.size(); ++index)
		{
			Trader &trader = traders[index];
			const auto &job = registry.get<const Manifest::World::Job>(trader.ship);
			if (!job.itemId.empty() &&
			    (job.itemId != trader.last.itemId || job.sourceId != trader.last.sourceId ||
			     job.destinationId != trader.last.destinationId || job.totes != trader.last.totes))
				std::fputs(
				    std::format(
				        "minute {} {} {} {} {}>{} totes {} cost {} estimate {}{}{}\n", minute,
				        ships[index].first, job.totes > 0 ? "bought" : "chose", job.itemId,
				        job.sourceId, job.destinationId, job.totes, job.cost, job.estimate,
				        job.tenderId.empty() ? "" : " tender", trader.job ? " job" : "")
				        .c_str(),
				    stdout);
			const std::uint64_t left = job.itemId == trader.last.itemId ? job.totes : 0;
			const std::uint64_t unloaded = trader.last.totes - std::min(trader.last.totes, left);
			hauled += unloaded;
			hauledByJobs += trader.job ? unloaded : 0;
			trader.last = job;
		}
		if (minute % (arguments.every * kMinutesPerHour) == 0)
		{
			ReportVenues(registry, services.fleet.Content());
			Report(registry, traders, minute, full, hauled, hauledByJobs);
		}
	}
	session->Shutdown();
}
} // namespace


int main(int argc, char **argv)
{
	try
	{
		const std::vector<std::string_view> given(argv + 1, argv + argc);
		std::vector<std::string_view> rest;
		const std::optional<Manifest::Host::Options> options =
		    Manifest::Host::ParseOptions(given, rest);
		const std::optional<Arguments> arguments = options ? ParseArguments(rest) : std::nullopt;
		if (!arguments)
			return Usage();
		Trade(*options, *arguments);
	}
	catch (const std::exception &error)
	{
		std::fputs(std::format("{}\n", error.what()).c_str(), stderr);
		return 1;
	}
	catch (...)
	{
		std::fputs("an exception of an unknown type\n", stderr);
		return 1;
	}
	return 0;
}
