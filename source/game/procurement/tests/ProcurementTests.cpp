#include "Hosted.h"
#include "Scenario.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <map>
#include <string>
#include <vector>

#include <jettison/ecs/Scheduler.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/SimWorld.h>

#include <manifest/command/Requests.h>
#include <manifest/company/Company.h>
#include <manifest/host/Start.h>
#include <manifest/procurement/Freight.h>
#include <manifest/procurement/Procurement.h>
#include <manifest/query/Query.h>
#include <manifest/trade/Economy.h>
#include <manifest/trade/Trade.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Haulage.h>
#include <manifest/world/World.h>

using namespace Manifest::Procurement;
using Jettison::Sim::SimWorld;
using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Receipt;
using Manifest::Command::Result;
using Manifest::World::Kind;
using Manifest::World::ProjectPhase;
using Manifest::World::TenderState;
namespace World = Manifest::World;
namespace Fr = Manifest::Freight;

namespace
{
const Manifest::Content::ContentSet &Governance()
{
	return Manifest::Test::Scenario("governance");
}


constexpr std::string_view kEast = "RegionGlaukosEast";
constexpr std::string_view kGlaukos = "VenueJorvik";
constexpr std::string_view kBronze = "ProjectBronzeMetallurgy";
constexpr std::uint64_t kDay = 86'400;
const Actor kAda{ActorKind::Principal, "Ada"};
const Actor kBea{ActorKind::Principal, "Bea"};
const Actor kDi{ActorKind::Principal, "Di"};
const Actor kHost{ActorKind::Administrator, "Host"};

// Seven days of one-second steps.
constexpr std::uint64_t kWorkSteps = 7ULL * 86'400;


// What a station of the scenario's takes to load or unload the totes, at the rate it opens with.
std::int64_t Handling(std::string_view itemId, std::uint64_t totes)
{
	const Manifest::Content::ContentSet &content = Governance();
	return World::ChargeOf(
	    World::BaseWorth(content, itemId, totes), content.tuning.haulage.handlingBps);
}


// The governance scenario as the host starts it, its market and projects among the systems.
struct Hosted
{
	explicit Hosted(const Manifest::Content::ContentSet &content = Governance())
	    : identities{(
	          Manifest::Company::RegisterTypes(), Manifest::Trade::RegisterTypes(), RegisterTypes(),
	          World::RegisterWorld(world))},
	      requests{Manifest::Command::RegisterRequests(world, identities)}
	{
		Manifest::Travel::Fleet &fleet =
		    Manifest::Travel::Register(world, requests, identities, content);
		Manifest::Company::RegisterCommands(world, requests, identities, fleet, content);
		Manifest::Trade::Register(world, requests, identities, content);
		Register(world, requests, identities, content);
		World::CreateInitialState(world, identities, content);
		Manifest::Travel::OpenStations(world, fleet);
		for (const std::string name : {"Ada", "Bea", "Cy"})
			world.Registry().emplace<World::Principal>(
			    identities.Create(world.Registry(), Kind::Principal, name), name);
	}


	// Fixture bootstrap: Ada directs Glaukos East's council, as W13's founding will let a player, or
	// the AI does again.
	void Direct(const std::string &principal = "Ada")
	{
		world.Registry()
		    .get<World::Organisation>(
		        identities.Find(Kind::Organisation, "OrganisationGlaukosEastCouncil"))
		    .principalId = principal;
	}


	// A tin tender Glaukos East's council publishes, its budget 10,000 credits and its bids closing in
	// a day, the AI then running the council again, so its government can be swayed; its ID.
	std::string AiTender()
	{
		Direct();
		REQUIRE(Publishes("ItemTin", 1, 10'000, 1) == Result::Succeeded);
		Direct("");
		return TenderId(kEast, kBronze, "ItemTin", 1);
	}


	// Fixture bootstrap: Glaukos East's government at the corruption, as a scenario authors it.
	void Corrupt(double corruption)
	{
		world.Registry()
		    .get<World::Region>(identities.Find(Kind::Region, std::string{kEast}))
		    .corruption = corruption;
	}


	// The credits of the influence activities raised since the last call, as the activity log has them.
	std::int64_t Influenced()
	{
		std::int64_t credits = 0;
		for (const Jettison::Sim::SimEvent &raised : world.Events().Take())
			if (const auto *pActivity = raised.event.try_cast<const World::Activity>();
			    pActivity != nullptr && pActivity->what == "influence")
				credits += pActivity->credits;
		return credits;
	}


	// Fixture bootstrap: a company of the principal's with its credits, as provisioning gives one.
	void AddCompany(const std::string &principal, const std::string &company, std::int64_t credits)
	{
		entt::registry &registry = world.Registry();
		if (identities.Find(Kind::Principal, principal) == entt::null)
			registry.emplace<World::Principal>(
			    identities.Create(registry, Kind::Principal, principal), principal);
		const entt::entity entity = identities.Create(registry, Kind::Company, company);
		registry.emplace<World::Company>(entity, principal, company);
		registry.emplace<World::Stock>(entity);
		registry.emplace<World::Account>(
		    identities.Create(registry, Kind::CompanyAccount, company), credits);
	}


	// The request admitted as the actor's next, to run in the next step; its sequence.
	template <typename T>
	std::uint64_t Queue(const Actor &actor, std::string_view command, const T &payload)
	{
		const Manifest::Command::Submitted submitted =
		    requests.Submit(world, actor, command, kVersion, payload);
		REQUIRE(submitted.receipt.status == Receipt::Status::Queued);
		return submitted.sequence;
	}


	Result Outcome(const Actor &actor, std::uint64_t sequence) const
	{
		const auto completed = requests.Outcome(actor, sequence);
		REQUIRE(completed);
		return completed->result;
	}


	World::Tender TenderOf(const std::string &id) const
	{
		const entt::entity entity = identities.Find(Kind::Tender, id);
		REQUIRE(entity != entt::null);
		return world.Registry().get<World::Tender>(entity);
	}


	// The request admitted as the actor's next and run in the next step.
	template <typename T> Result Run(const Actor &actor, std::string_view command, const T &payload)
	{
		return Manifest::Test::RunNext(world, requests, actor, command, kVersion, payload);
	}


	Result Publishes(
	    std::string_view item, std::uint64_t totes, std::int64_t budget = 1'000,
	    std::uint32_t bidDays = 2, std::uint32_t deliveryDays = 30, const Actor &actor = kAda)
	{
		return Run(
		    actor, kPublish,
		    Publish{
		        std::string{kEast}, std::string{kBronze}, std::string{item}, std::string{kGlaukos},
		        totes, budget, bidDays, deliveryDays});
	}


	std::int64_t Balance(Kind kind, const std::string &id) const
	{
		const entt::entity account = identities.Find(kind, id);
		REQUIRE(account != entt::null);
		return world.Registry().get<World::Account>(account).balance;
	}


	std::int64_t Public() const
	{
		return Balance(Kind::PublicAccount, std::string{kEast});
	}


	// Every tender, by ID.
	std::map<std::string, World::Tender> Tenders() const
	{
		std::map<std::string, World::Tender> tenders;
		for (const auto [entity, identity, tender] :
		     world.Registry().view<const World::Identity, const World::Tender>().each())
			tenders.emplace(identity.id, tender);
		return tenders;
	}


	// Every project tender, by ID: the relief tenders the AI calls for short households left out.
	std::map<std::string, World::Tender> ProjectTenders() const
	{
		std::map<std::string, World::Tender> tenders = Tenders();
		std::erase_if(tenders, [](const auto &entry) { return entry.second.projectId.empty(); });
		return tenders;
	}


	void FastForwardTo(std::uint64_t step)
	{
		Manifest::Host::ForwardTo(world, step);
	}


	entt::entity ProjectEntity() const
	{
		const entt::entity project =
		    identities.Find(Kind::Project, World::ProjectId(kEast, "ProjectBronzeMetallurgy"));
		REQUIRE(project != entt::null);
		return project;
	}


	World::Project &Project()
	{
		return world.Registry().get<World::Project>(ProjectEntity());
	}


	World::Stock &Held()
	{
		return world.Registry().get<World::Stock>(ProjectEntity());
	}


	World::Knowledge &Knows(std::string_view region = kEast)
	{
		return world.Registry().get<World::Knowledge>(
		    identities.Find(Kind::Region, std::string{region}));
	}


	// Fixture bootstrap: the workshop put out of action or back, which nothing in the game does yet.
	void SetWorkshop(bool operational)
	{
		world.Registry()
		    .get<World::Facilities>(identities.Find(Kind::Region, std::string{kEast}))
		    .facilities.at(0)
		    .operational = operational;
	}


	// Fixture bootstrap: what deliveries would put in the project's stock.
	void Deliver(std::vector<World::Holding> holdings)
	{
		Held().holdings = std::move(holdings);
	}


	// A company of the principal's, provisioned as a player's is, its starter ship docked at Glaukos
	// Highport carrying the lots (fixture bootstrap, as buying and loading would).
	void AddHauler(const std::string &principal, std::vector<World::Lot> lots)
	{
		REQUIRE(
		    Run(kHost, Manifest::Company::kProvision,
		        Manifest::Company::Provision{principal, principal, principal, "Kestrel"}) ==
		    Result::Succeeded);
		const std::string shipId = std::format("Ship{}", identities.LastIssued(Kind::Ship));
		REQUIRE(Ship(shipId).dockedAt == kGlaukos);
		Cargo(shipId).lots = std::move(lots);
	}


	World::Ship &Ship(const std::string &shipId)
	{
		return world.Registry().get<World::Ship>(identities.Find(Kind::Ship, shipId));
	}


	World::Cargo &Cargo(const std::string &shipId)
	{
		return world.Registry().get<World::Cargo>(identities.Find(Kind::Ship, shipId));
	}


	// The tender awarded to the company at the total: its bid placed and its bid close run.
	void Award(
	    const std::string &tenderId, const Actor &actor, const std::string &companyId,
	    std::int64_t total)
	{
		REQUIRE(Run(actor, kBid, Bid{tenderId, companyId, total, 0}) == Result::Succeeded);
		FastForwardTo(TenderOf(tenderId).bidClose + 1);
		REQUIRE(TenderOf(tenderId).state == TenderState::Awarded);
		REQUIRE(TenderOf(tenderId).companyId == companyId);
	}


	// Fixture bootstrap: every input of the project's, as the shuttles would have brought them down.
	void Land()
	{
		Project().store = {
		    {std::string{kGlaukos}, "ItemCopper", 9, 0}, {std::string{kGlaukos}, "ItemTin", 1, 0}};
	}


	void Start()
	{
		Land();
		world.Step();
		REQUIRE(Project().phase == ProjectPhase::Working);
	}

	SimWorld world{1.0, 0};
	World::Identities &identities;
	Manifest::Command::Requests &requests;
};


// The marks on the company's social score.
std::vector<World::Mark> MarksOf(const Hosted &hosted, const std::string &company)
{
	const auto *pSocial = hosted.world.Registry().try_get<const World::SocialScore>(
	    hosted.identities.Find(Kind::Company, company));
	return pSocial != nullptr ? pSocial->marks : std::vector<World::Mark>{};
}
} // namespace


TEST_CASE("Whole days are their steps at the fixed step")
{
	CHECK(Steps(7, 1.0) == kWorkSteps);
	CHECK(Steps(7, 1.0 / 60.0) == 36'288'000);
	CHECK(Steps(1, 1.0e6) == 1);
}


TEST_CASE("A region's project starts tendering with nothing held, its region's knowledge seeded")
{
	Hosted hosted;
	CHECK(hosted.Project() == World::Project{std::string{kEast}, "ProjectBronzeMetallurgy"});
	CHECK(hosted.Held().holdings.empty());
	CHECK(hosted.Knows() == World::Knowledge{{{"SkillSmelting", 1}}, {}});
	CHECK(
	    hosted.world.Registry()
	        .get<World::Facilities>(hosted.identities.Find(Kind::Region, std::string{kEast}))
	        .facilities ==
	    std::vector<World::Facility>{
	        {"FacilityGlaukosEastWorkshop", Manifest::Content::FacilityKind::Workshop, true}});
	CHECK(hosted.world.Registry().view<const World::Project>().size() == 1);

	const Jettison::Ecs::Scheduler &scheduler = hosted.world.Scheduler();
	const std::vector<std::string> order = scheduler.Order(Jettison::Ecs::TickPhase::Simulation);
	REQUIRE(order.size() >= 5);
	CHECK(
	    std::vector<std::string>{order.begin(), order.begin() + 5} ==
	    std::vector<std::string>{
	        std::string{Manifest::Trade::kExpiry}, std::string{kTenders}, std::string{kProjects},
	        std::string{Fr::kFreight}, std::string{Manifest::Trade::kEconomy}});
	CHECK(scheduler.Ambiguities(Jettison::Ecs::TickPhase::Simulation).empty());
}


TEST_CASE("A project waits for every input, and an idle workshop leaves them unconsumed")
{
	const std::string forge{kGlaukos};
	const std::vector<World::Hauled> whole{{forge, "ItemCopper", 9, 0}, {forge, "ItemTin", 1, 0}};
	Hosted hosted;
	hosted.Deliver({{forge, "ItemCopper", 8, 0}, {forge, "ItemTin", 1, 0}});
	hosted.FastForwardTo(3 * 3'600);
	CHECK(hosted.Project().phase == ProjectPhase::Tendering);
	CHECK(
	    hosted.Project().store ==
	    std::vector<World::Hauled>{{forge, "ItemCopper", 8, 0}, {forge, "ItemTin", 1, 0}});
	CHECK(hosted.Held().holdings.empty());

	hosted.Deliver({{forge, "ItemCopper", 1, 0}});
	hosted.SetWorkshop(false);
	hosted.FastForwardTo(5 * 3'600 + 1);
	CHECK(hosted.Project().phase == ProjectPhase::Tendering);
	CHECK(hosted.Project().store == whole);

	hosted.SetWorkshop(true);
	hosted.world.Step();
	CHECK(hosted.Project().phase == ProjectPhase::Working);
	CHECK(hosted.Project().worked == 1);
	CHECK(hosted.Project().store.empty());
}


TEST_CASE("A project's goods go down by the haul, paid once by its region's treasury, and start it")
{
	const std::string forge{kGlaukos};
	const std::vector<World::Holding> inputs{{forge, "ItemCopper", 9, 0}, {forge, "ItemTin", 1, 0}};
	Hosted hosted;
	hosted.Deliver(inputs);
	hosted.FastForwardTo(3'599);
	CHECK(hosted.Project().store.empty());
	const std::int64_t before = hosted.Balance(Kind::VenueAccount, forge);
	const std::int64_t funds = hosted.Public();
	hosted.world.Step();
	const std::vector<World::Hauled> moving{{forge, "ItemCopper", 0, 9}, {forge, "ItemTin", 0, 1}};
	CHECK(hosted.Project().store == moving);
	CHECK(hosted.Held().holdings.empty());
	CHECK(hosted.Balance(Kind::VenueAccount, forge) > before);

	// Beside a treasury that has them not to carry, all else in the step alike: what it paid is their
	// charge, less the wage tax on the crew's half of it. A treasury with nothing has them carried all
	// the same.
	Hosted idle;
	idle.FastForwardTo(3'599);
	const std::int64_t idleFunds = idle.Public();
	idle.world.Step();
	const double worth =
	    World::BaseWorth(Governance(), "ItemCopper", 9) + World::BaseWorth(Governance(), "ItemTin", 1);
	const std::int64_t charge = World::ChargeOf(worth, 100);
	const std::int64_t crew = charge / 2;
	CHECK((idle.Public() - idleFunds) - (hosted.Public() - funds) == charge - crew / 10);
	Hosted broke;
	broke.Deliver(inputs);
	broke.FastForwardTo(3'599);
	broke.world.Registry()
	    .get<World::Account>(broke.identities.Find(Kind::PublicAccount, std::string{kEast}))
	    .balance = 0;
	broke.world.Step();
	CHECK(broke.Project().store == moving);

	// Saved on its way, it carries on alike; landed, the next step starts the work, with nothing more
	// paid and none left over.
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	hosted.FastForwardTo(7'200);
	CHECK(hosted.Project().phase == ProjectPhase::Tendering);
	hosted.world.Step();
	CHECK(hosted.Project().phase == ProjectPhase::Working);
	CHECK(hosted.Project().store.empty());
	while (loaded.world.Clock().Step() < 7'201)
		loaded.world.Step();
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE("What a project taken out of the queue was delivered stays where it is, and counts again")
{
	const std::string forge{kGlaukos};
	Hosted hosted;
	hosted.Direct();
	hosted.Deliver({{forge, "ItemCopper", 4, 0}});
	hosted.FastForwardTo(3'600);
	REQUIRE(
	    hosted.Run(kAda, kCancelProject, CancelProject{std::string{kEast}, std::string{kBronze}}) ==
	    Result::Succeeded);
	hosted.Deliver({{forge, "ItemCopper", 2, 0}});
	hosted.FastForwardTo(3 * 3'600);
	CHECK(hosted.Project().store == std::vector<World::Hauled>{{forge, "ItemCopper", 4, 0}});
	CHECK(hosted.Held().holdings.size() == 1);
	REQUIRE(
	    hosted.Run(kAda, kQueue, Queue{std::string{kEast}, std::string{kBronze}}) == Result::Succeeded);
	CHECK(hosted.Publishes("ItemCopper", 4) == Result::InvalidQuantity);
	CHECK(hosted.Publishes("ItemCopper", 3) == Result::Succeeded);
	hosted.FastForwardTo(5 * 3'600);
	CHECK(hosted.Project().store == std::vector<World::Hauled>{{forge, "ItemCopper", 6, 0}});
}


TEST_CASE("Work pauses with its workshop and resumes, and its last step unlocks the recipe once")
{
	Hosted hosted;
	hosted.Start();
	for (int step = 0; step < 10; ++step)
		hosted.world.Step();
	CHECK(hosted.Project().worked == 11);

	hosted.SetWorkshop(false);
	hosted.world.Step();
	hosted.world.Step();
	CHECK(hosted.Project().phase == ProjectPhase::Paused);
	CHECK(hosted.Project().worked == 11);
	hosted.SetWorkshop(true);
	hosted.world.Step();
	CHECK(hosted.Project().phase == ProjectPhase::Working);
	CHECK(hosted.Project().worked == 12);
	CHECK(hosted.Held().holdings.empty());

	// The steps until the last, passed over where the systems allow, then the last.
	const std::uint64_t last = hosted.world.Clock().Step() + (kWorkSteps - 12) - 1;
	hosted.FastForwardTo(last);
	CHECK(hosted.Project().phase == ProjectPhase::Working);
	CHECK(hosted.Project().worked == kWorkSteps - 1);
	CHECK(hosted.Knows().recipes.empty());
	hosted.world.Step();
	CHECK(hosted.Project().phase == ProjectPhase::Done);
	CHECK(hosted.Project().worked == kWorkSteps);
	CHECK(hosted.Knows().recipes == std::vector<std::string>{"RecipeBronze"});
	CHECK(hosted.Knows("RegionGlaukosWest").recipes.empty());

	// Done, nothing more is worked or unlocked, and the knowledge outlasts the workshop.
	hosted.SetWorkshop(false);
	hosted.world.Step();
	CHECK(hosted.Project().phase == ProjectPhase::Done);
	CHECK(hosted.Project().worked == kWorkSteps);
	CHECK(hosted.Knows().recipes == std::vector<std::string>{"RecipeBronze"});
}


TEST_CASE("Work passed over leaves the bytes stepping does, across its start, a pause and its end")
{
	Hosted stepped;
	Hosted passed;
	for (Hosted *pHosted : {&stepped, &passed})
		pHosted->Deliver(
		    {{std::string{kGlaukos}, "ItemCopper", 9, 0}, {std::string{kGlaukos}, "ItemTin", 1, 0}});
	for (int step = 0; step < 9'000; ++step)
		stepped.world.Step();
	passed.FastForwardTo(9'000);
	CHECK(passed.Project().phase == ProjectPhase::Working);
	CHECK(passed.world.StateHash() == stepped.world.StateHash());

	for (Hosted *pHosted : {&stepped, &passed})
		pHosted->SetWorkshop(false);
	stepped.world.Step();
	passed.world.Step();
	CHECK(passed.Project().phase == ProjectPhase::Paused);
	for (Hosted *pHosted : {&stepped, &passed})
		pHosted->SetWorkshop(true);

	// Each to 50 steps past the end, the one stepped through its last 100.
	const std::uint64_t end = stepped.world.Clock().Step() + (kWorkSteps - stepped.Project().worked);
	stepped.FastForwardTo(end - 50);
	for (int step = 0; step < 100; ++step)
		stepped.world.Step();
	passed.FastForwardTo(end + 50);
	CHECK(stepped.Project().phase == ProjectPhase::Done);
	CHECK(passed.world.StateHash() == stepped.world.StateHash());
}


// L31d: at full AI capability a project that teaches a skill does half as much again a day, its seven
// days in five, and one in a region short of the capability it takes waits.
TEST_CASE("AI capability speeds a skill's project, a day at a time, and holds one that needs more")
{
	Manifest::Content::ContentSet content = Governance();
	content.tuning.compute.research = 0.5;
	content.tuning.compute.capabilityDays = std::numeric_limits<double>::infinity();
	const auto project = std::ranges::find(
	    content.tuning.projects, kBronze, &Manifest::Content::ProjectDefinition::projectId);
	project->unlocksRecipe.clear();
	project->teachesSkill = "SkillMachineLearning";
	project->capability = 0.75;
	Hosted stepped{content};
	Hosted passed{content};
	const auto setCapability = [](Hosted &hosted, double capability)
	{
		hosted.world.Registry().emplace_or_replace<World::Compute>(
		    hosted.identities.Find(Kind::Region, std::string{kEast}),
		    World::Compute{.capability = capability});
	};
	for (Hosted *pHosted : {&stepped, &passed})
	{
		setCapability(*pHosted, 0.5);
		pHosted->Land();
		pHosted->world.Step();
		CHECK(pHosted->Project().phase == ProjectPhase::Tendering);
		setCapability(*pHosted, 1.0);
	}

	// Across the first day's end, the one stepped through it.
	stepped.FastForwardTo(kDay - 50);
	for (int step = 0; step < 100; ++step)
		stepped.world.Step();
	passed.FastForwardTo(kDay + 50);
	CHECK(passed.Project().worked == kDay + kDay / 2 + 49);
	CHECK(passed.world.StateHash() == stepped.world.StateHash());

	constexpr std::uint64_t kSped = 5;
	passed.FastForwardTo(kSped * kDay);
	CHECK(passed.Project().phase == ProjectPhase::Working);
	passed.FastForwardTo(kSped * kDay + 1);
	CHECK(passed.Project().phase == ProjectPhase::Done);
	CHECK(World::RankOf(passed.Knows(), "SkillMachineLearning") == 1);
}


TEST_CASE("A save part-way through a project's work loads and carries it on alike")
{
	Hosted hosted;
	hosted.Start();
	hosted.world.Step();
	const std::vector<std::byte> save = hosted.world.Save();
	Hosted loaded;
	loaded.world.Load(save);
	CHECK(loaded.Project() == hosted.Project());
	hosted.world.Step();
	loaded.world.Step();
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE("A save whose project holds or has worked what it may not does not load")
{
	Hosted hosted;
	const std::uint64_t before = hosted.world.StateHash();
	const std::string forge{kGlaukos};
	const auto refused = [&](auto change)
	{
		Hosted broken;
		change(broken);
		CHECK_THROWS_AS(hosted.world.Load(broken.world.Save()), Jettison::Serialise::FormatError);
	};
	refused([&](Hosted &broken) { broken.Deliver({{forge, "ItemCopper", 10, 0}}); });
	refused([&](Hosted &broken) { broken.Deliver({{forge, "ItemOats", 1, 0}}); });
	refused(
	    [&](Hosted &broken)
	    {
		    broken.Start();
		    broken.Deliver({{forge, "ItemTin", 1, 0}});
	    });

	// Landed or coming down (L128): too many, some no input of its own, too many with those still at
	// the station, and any once it is working.
	refused([&](Hosted &broken) { broken.Project().store = {{forge, "ItemCopper", 5, 5}}; });
	refused([&](Hosted &broken) { broken.Project().store = {{forge, "ItemOats", 1, 0}}; });
	refused(
	    [&](Hosted &broken)
	    {
		    broken.Deliver({{forge, "ItemCopper", 5, 0}});
		    broken.Project().store = {{forge, "ItemCopper", 5, 0}};
	    });
	refused(
	    [&](Hosted &broken)
	    {
		    broken.Start();
		    broken.Project().store = {{forge, "ItemTin", 1, 0}};
	    });
	refused([&](Hosted &broken) { broken.Project().store = {{forge, "ItemTin", 0, 0}}; });
	refused([](Hosted &broken) { broken.Project().worked = 1; });
	refused(
	    [](Hosted &broken)
	    {
		    broken.Start();
		    broken.Project().worked = kWorkSteps;
	    });
	refused(
	    [](Hosted &broken)
	    {
		    broken.Start();
		    broken.Project().phase = ProjectPhase::Done;
	    });
	refused([](Hosted &broken) { broken.Project().projectId = "ProjectNowhere"; });

	// Two projects of one region under way.
	refused(
	    [](Hosted &broken)
	    {
		    broken.Direct();
		    const std::string guild{"ProjectSmeltersGuild"};
		    broken.Knows().skills.clear();
		    REQUIRE(broken.Run(kAda, kQueue, Queue{std::string{kEast}, guild}) == Result::Succeeded);
		    broken.world.Registry()
		        .get<World::Project>(
		            broken.identities.Find(Kind::Project, World::ProjectId(kEast, guild)))
		        .phase = ProjectPhase::Tendering;
	    });
	refused([](Hosted &broken) { broken.Project().regionId = "RegionNowhere"; });
	refused([](Hosted &broken)
	        { broken.world.Registry().remove<World::Stock>(broken.ProjectEntity()); });
	refused([](Hosted &broken)
	        { broken.Knows().skills.push_back(World::SkillRank{"SkillAnything", 1}); });
	refused([](Hosted &broken) { broken.Knows().skills.at(0).rank = 0; });
	refused([](Hosted &broken) { broken.Knows().recipes = {"RecipeB", "RecipeA"}; });
	refused(
	    [](Hosted &broken)
	    {
		    auto &facilities =
		        broken.world.Registry()
		            .get<World::Facilities>(broken.identities.Find(Kind::Region, std::string{kEast}))
		            .facilities;
		    facilities.push_back(facilities.front());
	    });
	CHECK(hosted.world.StateHash() == before);

	// What a project may hold loads.
	Hosted partial;
	partial.Deliver({{forge, "ItemCopper", 3, 0}});
	partial.Project().store = {{forge, "ItemCopper", 4, 2}};
	hosted.world.Load(partial.world.Save());
	CHECK(hosted.world.StateHash() == partial.world.StateHash());
}


TEST_CASE("As the world starts the AI issuer tenders each input its project needs, priced by need")
{
	Hosted hosted;
	const std::int64_t funds = hosted.Public();
	const auto unitsPerTote = [](std::string_view itemId)
	{
		const auto &items = Governance().gameMode.items;
		const auto item = std::ranges::find(items, itemId, &Manifest::Core::ItemNode::itemId);
		REQUIRE(item != items.end());
		return item->unitsPerCubicMetre / static_cast<double>(Manifest::Core::kTotesPerIbc);
	};
	const auto budget = [&](std::string_view itemId, std::uint64_t totes)
	{
		const std::optional<std::int64_t> price =
		    Manifest::Trade::MakePricer(hosted.world, hosted.identities, Governance())
		        .tenderPrice(hosted.world, kGlaukos, itemId);
		REQUIRE(price);
		const std::optional<std::int64_t> priced =
		    Manifest::Trade::Budget(*price, static_cast<double>(totes) * unitsPerTote(itemId), 0.5);
		REQUIRE(priced);
		return *priced;
	};
	const std::int64_t copper = budget("ItemCopper", 9);
	const std::int64_t tin = budget("ItemTin", 1);
	hosted.world.Step();

	const std::string east{kEast};
	const std::string bronze{kBronze};
	const std::string forge{kGlaukos};
	const std::map<std::string, World::Tender> expected{
	    {TenderId(kEast, kBronze, "ItemCopper", 1),
	     {east, bronze, "", "ItemCopper", forge, 9, copper, 0, kDay, 14, TenderState::Open, 0}},
	    {TenderId(kEast, kBronze, "ItemTin", 2),
	     {east, bronze, "", "ItemTin", forge, 1, tin, 0, kDay, 14, TenderState::Open, 0}}};
	CHECK(hosted.Tenders() == expected);
	CHECK(hosted.Public() == funds - copper - tin);
	CHECK(hosted.Balance(Kind::TenderAccount, TenderId(kEast, kBronze, "ItemCopper", 1)) == copper);
	CHECK(hosted.Balance(Kind::TenderAccount, TenderId(kEast, kBronze, "ItemTin", 2)) == tin);

	// Posted: a player with no company reads every tender's terms at the venue they watch, and none
	// unasked (L75).
	CHECK(Manifest::Query::Observe(hosted.world, hosted.identities, kBea).tenders.empty());
	CHECK(Manifest::Query::Observe(hosted.world, hosted.identities, kBea, "Nowhere").tenders.empty());
	const Manifest::Query::Snapshot seen =
	    Manifest::Query::Observe(hosted.world, hosted.identities, kBea, kGlaukos);
	CHECK(seen.tendersAt == kGlaukos);
	REQUIRE(seen.tenders.size() == 2);
	CHECK(seen.tenders[0].tenderId == TenderId(kEast, kBronze, "ItemCopper", 1));
	CHECK(seen.tenders[0].tender == expected.begin()->second);
}


TEST_CASE("A tender with no award closes at its bid close, its budget back, and the AI tenders again")
{
	Hosted hosted;
	const std::int64_t funds = hosted.Public();
	hosted.FastForwardTo(kDay);
	CHECK(hosted.ProjectTenders().size() == 2);
	hosted.world.Step();

	const std::map<std::string, World::Tender> tenders = hosted.ProjectTenders();
	REQUIRE(tenders.size() == 4);
	for (const char *pItem : {"ItemCopper", "ItemTin"})
	{
		const World::Tender &closed =
		    tenders.at(TenderId(kEast, kBronze, pItem, pItem == std::string{"ItemCopper"} ? 1 : 2));
		CHECK(closed.state == TenderState::Unawarded);
		CHECK(closed.closed == kDay);
	}
	CHECK(
	    hosted.identities.Find(Kind::TenderAccount, TenderId(kEast, kBronze, "ItemCopper", 1)) ==
	    entt::null);

	// The relief tenders share the sequence, so the new ones are found by their item.
	std::map<std::string, std::size_t> reopened;
	for (const auto &[id, tender] : tenders)
		if (tender.state == TenderState::Open)
		{
			CHECK(tender.published == kDay);
			CHECK(tender.bidClose == 2 * kDay);
			++reopened[tender.itemId];
		}
	CHECK(reopened == std::map<std::string, std::size_t>{{"ItemCopper", 1}, {"ItemTin", 1}});

	// The public account has had its tax since, and holds back only its open budgets, relief
	// tenders' among them.
	std::int64_t reserved = 0;
	for (const auto &[id, tender] : hosted.Tenders())
		if (tender.state == TenderState::Open && tender.regionId == kEast)
			reserved += tender.budget;
	CHECK(hosted.Public() >= funds - reserved);
}


TEST_CASE("The governor's director publishes and cancels, and every refusal writes nothing")
{
	Hosted hosted;
	hosted.Direct();
	const std::int64_t funds = hosted.Public();
	hosted.world.Step();
	CHECK(hosted.Tenders().empty());

	const auto unchanged = [&](Result result, auto send)
	{
		const std::map<std::string, World::Tender> before = hosted.Tenders();
		const std::int64_t balance = hosted.Public();
		CHECK(send() == result);
		CHECK(hosted.Tenders() == before);
		CHECK(hosted.Public() == balance);
	};
	const std::string east{kEast};
	const std::string bronze{kBronze};
	const std::string forge{kGlaukos};
	const auto publish = [&](Publish payload)
	{ return [&hosted, payload] { return hosted.Run(kAda, kPublish, payload); }; };
	unchanged(
	    Result::NotAuthorised, [&] { return hosted.Publishes("ItemCopper", 1, 1'000, 2, 30, kBea); });
	unchanged(
	    Result::UnknownTarget,
	    publish({"RegionNowhere", bronze, "ItemCopper", forge, 1, 1'000, 2, 30}));
	unchanged(
	    Result::UnknownTarget, publish({east, "ProjectNowhere", "ItemCopper", forge, 1, 1'000, 2, 30}));
	unchanged(Result::UnknownTarget, [&] { return hosted.Publishes("ItemOats", 1); });

	// Glaukos West has no project, and its governor is the AI's.
	unchanged(
	    Result::UnknownTarget,
	    publish({"RegionGlaukosWest", bronze, "ItemCopper", forge, 1, 1'000, 2, 30}));
	unchanged(
	    Result::WrongVenue, publish({east, bronze, "ItemCopper", "VenueDyflinn", 1, 1'000, 2, 30}));
	unchanged(Result::InvalidQuantity, [&] { return hosted.Publishes("ItemCopper", 0); });
	unchanged(Result::InvalidQuantity, [&] { return hosted.Publishes("ItemCopper", 10); });
	unchanged(Result::InvalidQuantity, [&] { return hosted.Publishes("ItemCopper", 1, 1'000, 0, 30); });
	unchanged(Result::InvalidQuantity, [&] { return hosted.Publishes("ItemCopper", 1, 1'000, 8, 30); });
	unchanged(Result::InvalidQuantity, [&] { return hosted.Publishes("ItemCopper", 1, 1'000, 2, 61); });
	unchanged(Result::InvalidPrice, [&] { return hosted.Publishes("ItemCopper", 1, 0); });
	unchanged(Result::InsufficientFunds, [&] { return hosted.Publishes("ItemCopper", 1, funds + 1); });

	// A treasury emptied into one tote: far past twice what the AI would offer for it (D-147).
	unchanged(Result::InvalidPrice, [&] { return hosted.Publishes("ItemCopper", 1, funds); });

	const std::uint64_t published = hosted.world.Clock().Step();
	CHECK(hosted.Publishes("ItemCopper", 4, 2'000, 7, 60) == Result::Succeeded);
	const std::string first = TenderId(kEast, kBronze, "ItemCopper", 1);
	CHECK(
	    hosted.Tenders().at(first) == World::Tender{
	                                      east, bronze, "", "ItemCopper", forge, 4, 2'000, published,
	                                      published + 7 * kDay, 60, TenderState::Open, 0});
	CHECK(hosted.Public() == funds - 2'000);

	// Five copper are left to call for.
	unchanged(Result::InvalidQuantity, [&] { return hosted.Publishes("ItemCopper", 6); });
	CHECK(hosted.Publishes("ItemCopper", 5) == Result::Succeeded);
	unchanged(Result::InvalidQuantity, [&] { return hosted.Publishes("ItemCopper", 1); });

	unchanged(Result::NotAuthorised, [&] { return hosted.Run(kBea, kCancel, Cancel{first}); });
	unchanged(
	    Result::UnknownTarget, [&] { return hosted.Run(kAda, kCancel, Cancel{"TenderNowhere"}); });
	CHECK(hosted.Run(kAda, kCancel, Cancel{first}) == Result::Succeeded);
	CHECK(hosted.Tenders().at(first).state == TenderState::Cancelled);
	CHECK(hosted.Tenders().at(first).closed == hosted.world.Clock().Step() - 1);
	CHECK(hosted.identities.Find(Kind::TenderAccount, first) == entt::null);
	CHECK(hosted.Public() == funds - 1'000);
	unchanged(Result::Closed, [&] { return hosted.Run(kAda, kCancel, Cancel{first}); });

	// The copper it called for can be called for again.
	CHECK(hosted.Publishes("ItemCopper", 4) == Result::Succeeded);
}


TEST_CASE("A cancel at its tender's bid close is refused, and the step before it is not")
{
	Hosted hosted;
	hosted.Direct();
	CHECK(hosted.Publishes("ItemCopper", 1, 1'000, 1) == Result::Succeeded);
	CHECK(hosted.Publishes("ItemCopper", 1, 1'000, 1) == Result::Succeeded);
	const std::string early = TenderId(kEast, kBronze, "ItemCopper", 1);
	const std::string late = TenderId(kEast, kBronze, "ItemCopper", 2);
	hosted.FastForwardTo(hosted.Tenders().at(early).bidClose - 1);
	CHECK(hosted.Run(kAda, kCancel, Cancel{early}) == Result::Succeeded);
	REQUIRE(hosted.world.Clock().Step() <= hosted.Tenders().at(late).bidClose);
	hosted.FastForwardTo(hosted.Tenders().at(late).bidClose);
	CHECK(hosted.Run(kAda, kCancel, Cancel{late}) == Result::Closed);
	CHECK(hosted.Tenders().at(late).state == TenderState::Unawarded);
}


TEST_CASE("A region's open tenders are bounded, and it keeps its last closed ones")
{
	Manifest::Content::ContentSet content = Governance();
	content.tuning.procurement.maxOpenTenders = 8;
	Hosted hosted{content};
	hosted.Direct();
	for (int count = 0; count < 8; ++count)
		CHECK(hosted.Publishes("ItemCopper", 1) == Result::Succeeded);
	const std::int64_t balance = hosted.Public();
	CHECK(hosted.Publishes("ItemTin", 1) == Result::LimitReached);
	CHECK(hosted.Public() == balance);

	for (std::uint64_t count = 1; count <= 8; ++count)
		CHECK(
		    hosted.Run(kAda, kCancel, Cancel{TenderId(kEast, kBronze, "ItemCopper", count)}) ==
		    Result::Succeeded);
	for (std::uint64_t count = 9; count <= 17; ++count)
	{
		CHECK(hosted.Publishes("ItemCopper", 1) == Result::Succeeded);
		CHECK(
		    hosted.Run(kAda, kCancel, Cancel{TenderId(kEast, kBronze, "ItemCopper", count)}) ==
		    Result::Succeeded);
	}
	const std::map<std::string, World::Tender> tenders = hosted.Tenders();
	CHECK(tenders.size() == 16);
	CHECK(!tenders.contains(TenderId(kEast, kBronze, "ItemCopper", 1)));
	CHECK(tenders.contains(TenderId(kEast, kBronze, "ItemCopper", 2)));
	CHECK(tenders.contains(TenderId(kEast, kBronze, "ItemCopper", 17)));
}


TEST_CASE("A tender no one took is dropped a day after it closes, and an award's record is kept")
{
	Hosted hosted;
	hosted.Direct();
	hosted.AddCompany("Bea", "CompanyBea", 10'000);
	const auto id = [](std::uint64_t sequence)
	{ return TenderId(kEast, kBronze, "ItemCopper", sequence); };
	const std::string cancelled = id(1);
	const std::string unawarded = id(2);
	const std::string defaulted = id(3);
	const std::string running = id(4);
	CHECK(hosted.Publishes("ItemCopper", 1) == Result::Succeeded);
	CHECK(hosted.Publishes("ItemCopper", 1, 1'000, 2) == Result::Succeeded);
	CHECK(hosted.Publishes("ItemCopper", 1, 1'000, 1, 1) == Result::Succeeded);
	CHECK(hosted.Publishes("ItemCopper", 1, 1'000, 1, 60) == Result::Succeeded);
	CHECK(hosted.Run(kAda, kCancel, Cancel{cancelled}) == Result::Succeeded);
	for (const std::string &tender : {defaulted, running})
		CHECK(hosted.Run(kBea, kBid, Bid{tender, "CompanyBea", 500, 0}) == Result::Succeeded);

	// Kept the day through, then dropped at a turn's end, no turn longer than a day.
	const std::uint64_t close = hosted.TenderOf(unawarded).bidClose;
	hosted.FastForwardTo(close - kDay);
	CHECK(hosted.TenderOf(cancelled).state == TenderState::Cancelled);
	hosted.FastForwardTo(close + kDay);
	CHECK(!hosted.Tenders().contains(cancelled));
	CHECK(hosted.TenderOf(unawarded).state == TenderState::Unawarded);
	hosted.FastForwardTo(close + 2 * kDay);
	const std::map<std::string, World::Tender> tenders = hosted.Tenders();
	CHECK(!tenders.contains(unawarded));
	REQUIRE(tenders.contains(defaulted));
	CHECK(tenders.at(defaulted).state == TenderState::Defaulted);
	REQUIRE(tenders.contains(running));
	CHECK(tenders.at(running).state == TenderState::Awarded);
}


TEST_CASE("On a turn's last step the AI calls a relief tender for a need its households are short of")
{
	Hosted hosted;
	hosted.world.Step();
	const std::string needId = Governance().tuning.needs.front().needId;
	World::Pantry &pantry = hosted.world.Registry().get<World::Pantry>(
	    hosted.identities.Find(Kind::Household, std::string{kEast}));
	pantry.unmet.push_back({needId, 1.0, 0.5});
	hosted.FastForwardTo(59);
	std::vector<Manifest::Trade::Relief> reliefs =
	    Manifest::Trade::MakePricer(hosted.world, hosted.identities, Governance())
	        .reliefs(hosted.world);
	std::erase_if(
	    reliefs, [](const Manifest::Trade::Relief &relief) { return relief.regionId != kEast; });
	REQUIRE(reliefs.size() == 1);
	const Manifest::Trade::Relief relief = reliefs.front();
	hosted.world.Step();

	std::vector<World::Tender> called;
	for (const auto &[id, tender] : hosted.Tenders())
		if (!tender.needId.empty())
			called.push_back(tender);
	REQUIRE(called.size() == 1);
	CHECK(
	    called.front() == World::Tender{
	                          relief.regionId, "", needId, relief.itemId, relief.venueId, relief.totes,
	                          relief.budget, 59, 59 + kDay, 14, TenderState::Open, 0});

	// Open, it is not called again on the next turn.
	hosted.FastForwardTo(120);
	std::size_t reliefTenders = 0;
	for (const auto &[id, tender] : hosted.Tenders())
		reliefTenders += tender.needId.empty() ? 0 : 1;
	CHECK(reliefTenders == 1);
}


TEST_CASE("A relief tender its treasury cannot fund is called on credit, or not at all")
{
	const auto called = [](std::int64_t limit)
	{
		Hosted hosted;
		hosted.world.Step();
		entt::registry &registry = hosted.world.Registry();
		hosted.AddCompany("Di", "Company1", 1'000'000);
		const std::string east{kEast};
		const entt::entity region = hosted.identities.Find(Kind::Region, east);
		registry.emplace<World::Borrowing>(
		    region, std::vector<World::CreditLine>{{.companyId = "Company1", .limit = limit}});
		registry.get<World::Pantry>(hosted.identities.Find(Kind::Household, east))
		    .unmet.push_back({Governance().tuning.needs.front().needId, 1.0, 0.5});
		registry.get<World::Account>(hosted.identities.Find(Kind::PublicAccount, east)).balance = 0;
		hosted.FastForwardTo(60);
		std::int64_t budget = 0;
		for (const auto &[id, tender] : hosted.Tenders())
			if (!tender.needId.empty() && tender.regionId == kEast)
				budget += tender.budget;
		const std::int64_t lent = 1'000'000 - hosted.Balance(Kind::CompanyAccount, "Company1");
		CHECK(registry.get<World::Borrowing>(region).lines.at(0).owed == lent);
		return std::pair{budget, lent};
	};
	const auto [budget, lent] = called(1'000'000);
	CHECK(budget > 0);
	CHECK(lent > 0);
	CHECK(lent <= budget);

	// Its creditor's limit a credit short of it, nothing is lent and nothing tendered.
	CHECK(called(lent - 1) == std::pair<std::int64_t, std::int64_t>{0, 0});
}


TEST_CASE("A region's works wait until its treasury holds more than it owes")
{
	const auto tendered = [](std::int64_t past)
	{
		Hosted hosted;
		hosted.AddCompany("Di", "Company1", 0);
		hosted.world.Registry().emplace<World::Borrowing>(
		    hosted.identities.Find(Kind::Region, std::string{kEast}),
		    std::vector<World::CreditLine>{
		        {.companyId = "Company1", .owed = hosted.Public() - past, .since = 0}});
		hosted.world.Step();
		return std::ranges::count_if(
		    hosted.ProjectTenders(), [](const auto &entry) { return entry.second.regionId == kEast; });
	};
	CHECK(tendered(0) == 0);
	CHECK(tendered(100'000) > 0);
}


TEST_CASE("A save whose tender reserves other than its budget does not load")
{
	Hosted hosted;
	hosted.world.Step();
	const std::uint64_t before = hosted.world.StateHash();
	const std::string copper = TenderId(kEast, kBronze, "ItemCopper", 1);
	const auto refused = [&](auto change)
	{
		Hosted broken;
		broken.world.Step();
		change(broken);
		CHECK_THROWS_AS(hosted.world.Load(broken.world.Save()), Jettison::Serialise::FormatError);
	};
	refused(
	    [&](Hosted &broken)
	    {
		    broken.world.Registry()
		        .get<World::Account>(broken.identities.Find(Kind::TenderAccount, copper))
		        .balance -= 1;
	    });
	refused(
	    [&](Hosted &broken)
	    {
		    broken.identities.Destroy(
		        broken.world.Registry(), broken.identities.Find(Kind::TenderAccount, copper));
	    });
	refused(
	    [&](Hosted &broken)
	    {
		    World::Tender &tender = broken.world.Registry().get<World::Tender>(
		        broken.identities.Find(Kind::Tender, copper));
		    tender.state = TenderState::Unawarded;
		    tender.closed = 1;
	    });
	refused(
	    [&](Hosted &broken)
	    {
		    broken.identities.Destroy(
		        broken.world.Registry(), broken.identities.Find(Kind::Tender, copper));
	    });
	refused(
	    [&](Hosted &broken)
	    {
		    broken.world.Registry()
		        .get<World::Tender>(broken.identities.Find(Kind::Tender, copper))
		        .totes = 0;
	    });
	refused(
	    [&](Hosted &broken)
	    {
		    broken.world.Registry()
		        .get<World::Tender>(broken.identities.Find(Kind::Tender, copper))
		        .totes = Manifest::Core::kMaxWarehouseTotes + 1;
	    });
	refused(
	    [&](Hosted &broken)
	    {
		    broken.world.Registry()
		        .get<World::Tender>(broken.identities.Find(Kind::Tender, copper))
		        .needId = "NeedAnything";
	    });
	refused(
	    [&](Hosted &broken)
	    {
		    broken.world.Registry()
		        .get<World::Tender>(broken.identities.Find(Kind::Tender, copper))
		        .projectId = "ProjectNowhere";
	    });
	CHECK(hosted.world.StateHash() == before);
}


TEST_CASE("Sealed bids are placed, replaced at their revision and withdrawn, each its company's alone")
{
	Hosted hosted;
	hosted.Direct();
	hosted.AddCompany("Ada", "CompanyA", 10'000);
	hosted.AddCompany("Bea", "CompanyB", 10'000);
	REQUIRE(hosted.Publishes("ItemTin", 1, 10'000, 1) == Result::Succeeded);
	const std::string tin = TenderId(kEast, kBronze, "ItemTin", 1);
	const auto bid = [&](const Actor &actor, const std::string &company, std::int64_t total,
	                     std::uint64_t revision, const std::string &tender = "")
	{ return hosted.Run(actor, kBid, Bid{tender.empty() ? tin : tender, company, total, revision}); };

	CHECK(bid(kBea, "CompanyB", 8'000, 0) == Result::Succeeded);
	CHECK(bid(kBea, "CompanyB", 7'000, 0) == Result::StaleRevision);
	CHECK(bid(kBea, "CompanyB", 7'000, 1) == Result::Succeeded);
	CHECK(bid(kBea, "CompanyB", 6'000, 1) == Result::StaleRevision);
	CHECK(bid(kBea, "CompanyA", 7'000, 0) == Result::NotAuthorised);
	CHECK(bid(kBea, "CompanyNowhere", 7'000, 0) == Result::UnknownTarget);
	CHECK(bid(kBea, "CompanyB", 7'000, 2, "TenderNowhere") == Result::UnknownTarget);
	CHECK(bid(kBea, "CompanyB", 0, 2) == Result::InvalidPrice);
	CHECK(bid(kBea, "CompanyB", 10'001, 2) == Result::InvalidPrice);

	// The governor's own company bids as any other.
	CHECK(bid(kAda, "CompanyA", 9'000, 0) == Result::Succeeded);

	const auto bidsOf = [&](const Actor &actor)
	{
		std::vector<Manifest::Query::BidView> bids;
		for (const Manifest::Query::CompanyView &company :
		     Manifest::Query::Observe(hosted.world, hosted.identities, actor).companies)
			bids.insert(bids.end(), company.bids.begin(), company.bids.end());
		return bids;
	};
	const std::vector<Manifest::Query::BidView> beas = bidsOf(kBea);
	REQUIRE(beas.size() == 1);
	CHECK(beas[0].bidId == World::BidId(tin, "CompanyB"));
	CHECK(beas[0].bid.total == 7'000);
	CHECK(beas[0].bid.revision == 2);
	const std::vector<Manifest::Query::BidView> adas = bidsOf(kAda);
	REQUIRE(adas.size() == 1);
	CHECK(adas[0].bid.companyId == "CompanyA");

	CHECK(hosted.Run(kAda, kWithdraw, Withdraw{tin, "CompanyB"}) == Result::NotAuthorised);
	CHECK(hosted.Run(kBea, kWithdraw, Withdraw{tin, "CompanyB"}) == Result::Succeeded);
	CHECK(hosted.Run(kBea, kWithdraw, Withdraw{tin, "CompanyB"}) == Result::UnknownTarget);
	CHECK(bidsOf(kBea).empty());
	CHECK(bid(kBea, "CompanyB", 7'000, 0) == Result::Succeeded);
}


TEST_CASE("At its bid close a tender goes to its lowest bid, then the earliest, its bond held")
{
	Hosted hosted;
	hosted.Direct();
	hosted.AddCompany("Bea", "CompanyB", 10'000);
	hosted.AddCompany("Cy", "CompanyC", 10'000);
	hosted.AddCompany("Ada", "CompanyA", 10'000);
	REQUIRE(hosted.Publishes("ItemTin", 1, 10'000, 1, 30) == Result::Succeeded);
	const std::string tin = TenderId(kEast, kBronze, "ItemTin", 1);

	// Bea's is admitted after Cy's, in the same step, at the same total, her company's ID the lower.
	const std::uint64_t cys =
	    hosted.Queue(Actor{ActorKind::Principal, "Cy"}, kBid, Bid{tin, "CompanyC", 6'000, 0});
	const std::uint64_t beas = hosted.Queue(kBea, kBid, Bid{tin, "CompanyB", 6'000, 0});
	const std::uint64_t adas = hosted.Queue(kAda, kBid, Bid{tin, "CompanyA", 7'000, 0});
	hosted.world.Step();
	CHECK(hosted.Outcome(kBea, beas) == Result::Succeeded);
	CHECK(hosted.Outcome(Actor{ActorKind::Principal, "Cy"}, cys) == Result::Succeeded);
	CHECK(hosted.Outcome(kAda, adas) == Result::Succeeded);

	const std::uint64_t close = hosted.TenderOf(tin).bidClose;
	hosted.FastForwardTo(close);
	const std::int64_t before = hosted.Public();
	hosted.world.Step();
	const World::Tender awarded = hosted.TenderOf(tin);
	CHECK(awarded.state == TenderState::Awarded);
	CHECK(awarded.award == World::Award::Lowest);
	CHECK(awarded.companyId == "CompanyC");
	CHECK(awarded.price == 6'000);
	CHECK(awarded.bond == 600);
	CHECK(awarded.deliveryClose == close + 30 * kDay);
	CHECK(hosted.Public() == before + 4'000);
	CHECK(hosted.Balance(Kind::TenderAccount, tin) == 6'000);
	CHECK(hosted.Balance(Kind::BondAccount, tin) == 600);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyC") == 9'400);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 10'000);
	CHECK(hosted.world.Registry().view<const World::Bid>().empty());

	// Posted: the winner and its total, seen by a player who did not bid.
	Manifest::Query::Snapshot seen =
	    Manifest::Query::Observe(hosted.world, hosted.identities, kAda, kGlaukos);
	std::erase_if(seen.tenders, [](const auto &view) { return view.tender.projectId.empty(); });
	REQUIRE(seen.tenders.size() == 1);
	CHECK(seen.tenders[0].tender == awarded);
}


TEST_CASE("Of equal totals the earlier step's wins, and a bid replaced is accepted anew")
{
	const Actor cy{ActorKind::Principal, "Cy"};
	for (const bool replaced : {false, true})
	{
		CAPTURE(replaced);
		Hosted hosted;
		const std::string tin = hosted.AiTender();
		hosted.AddCompany("Bea", "CompanyB", 10'000);
		hosted.AddCompany("Cy", "CompanyC", 10'000);
		REQUIRE(hosted.Run(cy, kBid, Bid{tin, "CompanyC", 6'000, 0}) == Result::Succeeded);
		REQUIRE(hosted.Run(kBea, kBid, Bid{tin, "CompanyB", 6'000, 0}) == Result::Succeeded);
		if (replaced)
			REQUIRE(hosted.Run(cy, kBid, Bid{tin, "CompanyC", 6'000, 1}) == Result::Succeeded);
		hosted.FastForwardTo(hosted.TenderOf(tin).bidClose + 1);
		CHECK(hosted.TenderOf(tin).companyId == (replaced ? "CompanyB" : "CompanyC"));
	}
}


TEST_CASE("Equal totals accepted in one step and order go to the company of the lower ID")
{
	Hosted hosted;
	hosted.Direct();
	hosted.AddCompany("Bea", "CompanyB", 10'000);
	hosted.AddCompany("Ada", "CompanyA", 10'000);
	REQUIRE(hosted.Publishes("ItemTin", 1, 10'000, 1) == Result::Succeeded);
	const std::string tin = TenderId(kEast, kBronze, "ItemTin", 1);

	// As agents act, after their step's requests: Bea's first.
	CHECK(
	    hosted.requests.Act(hosted.world, kBea, kBid, kVersion, Bid{tin, "CompanyB", 5'000, 0}) ==
	    Result::Succeeded);
	CHECK(
	    hosted.requests.Act(hosted.world, kAda, kBid, kVersion, Bid{tin, "CompanyA", 5'000, 0}) ==
	    Result::Succeeded);
	hosted.FastForwardTo(hosted.TenderOf(tin).bidClose + 1);
	CHECK(hosted.TenderOf(tin).companyId == "CompanyA");
}


TEST_CASE("A winner short of its bond is passed over, and an earlier award's bond spends a later one's")
{
	Hosted hosted;
	hosted.Direct();
	hosted.AddCompany("Bea", "CompanyB", 650);
	hosted.AddCompany("Cy", "CompanyC", 10'000);
	const Actor cy{ActorKind::Principal, "Cy"};
	const std::string east{kEast};
	const std::string bronze{kBronze};
	const std::string forge{kGlaukos};
	for (const char *pItem : {"ItemCopper", "ItemTin", "ItemCopper"})
		hosted.Queue(kAda, kPublish, Publish{east, bronze, pItem, forge, 1, 10'000, 1, 30});
	hosted.world.Step();
	const std::string first = TenderId(kEast, kBronze, "ItemCopper", 1);
	const std::string second = TenderId(kEast, kBronze, "ItemTin", 2);
	const std::string third = TenderId(kEast, kBronze, "ItemCopper", 3);
	for (const std::string &tender : {first, second, third})
		CHECK(hosted.Run(kBea, kBid, Bid{tender, "CompanyB", 6'000, 0}) == Result::Succeeded);
	CHECK(hosted.Run(cy, kBid, Bid{second, "CompanyC", 6'500, 0}) == Result::Succeeded);
	const std::uint64_t close = hosted.TenderOf(first).bidClose;
	REQUIRE(hosted.TenderOf(third).bidClose == close);
	hosted.FastForwardTo(close + 1);

	CHECK(hosted.TenderOf(first).companyId == "CompanyB");
	CHECK(hosted.TenderOf(first).award == World::Award::Lowest);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 50);
	const World::Tender passed = hosted.TenderOf(second);
	CHECK(passed.companyId == "CompanyC");
	CHECK(passed.award == World::Award::PastUnbonded);
	CHECK(passed.price == 6'500);
	CHECK(passed.bond == 650);
	const World::Tender unbonded = hosted.TenderOf(third);
	CHECK(unbonded.state == TenderState::Unawarded);
	CHECK(unbonded.award == World::Award::Unbonded);
	CHECK(unbonded.closed == close);
	CHECK(hosted.identities.Find(Kind::TenderAccount, third) == entt::null);
	CHECK(hosted.identities.Find(Kind::BondAccount, third) == entt::null);
}


TEST_CASE("A bid or withdrawal at its tender's bid close is refused, and a tender's bids are bounded")
{
	Hosted hosted;
	hosted.Direct();
	hosted.AddCompany("Bea", "CompanyB", 10'000);
	REQUIRE(hosted.Publishes("ItemTin", 1, 10'000, 1) == Result::Succeeded);
	const std::string tin = TenderId(kEast, kBronze, "ItemTin", 1);
	for (int count = 1; count < 32; ++count)
	{
		const std::string principal = std::format("P{}", count);
		hosted.AddCompany(principal, std::format("CompanyP{:02}", count), 10'000);
		CHECK(
		    hosted.Run(
		        Actor{ActorKind::Principal, principal}, kBid,
		        Bid{tin, std::format("CompanyP{:02}", count), 9'000, 0}) == Result::Succeeded);
	}
	CHECK(hosted.Run(kBea, kBid, Bid{tin, "CompanyB", 9'000, 0}) == Result::Succeeded);
	hosted.AddCompany("P32", "CompanyP32", 10'000);
	CHECK(
	    hosted.Run(Actor{ActorKind::Principal, "P32"}, kBid, Bid{tin, "CompanyP32", 9'000, 0}) ==
	    Result::LimitReached);

	// A replacement is no new bid.
	CHECK(hosted.Run(kBea, kBid, Bid{tin, "CompanyB", 8'000, 1}) == Result::Succeeded);

	hosted.FastForwardTo(hosted.TenderOf(tin).bidClose);
	const std::uint64_t bid = hosted.Queue(kBea, kBid, Bid{tin, "CompanyB", 7'000, 2});
	const std::uint64_t withdrawal = hosted.Queue(kBea, kWithdraw, Withdraw{tin, "CompanyB"});
	hosted.world.Step();
	CHECK(hosted.Outcome(kBea, bid) == Result::Closed);
	CHECK(hosted.Outcome(kBea, withdrawal) == Result::Closed);
	CHECK(hosted.TenderOf(tin).companyId == "CompanyB");
	CHECK(hosted.TenderOf(tin).price == 8'000);
}


TEST_CASE("The AI tenders again for what closed unawarded, and not for what its contract calls for")
{
	Hosted hosted;
	hosted.AddCompany("Bea", "CompanyB", 1'000'000);
	hosted.world.Step();
	const std::string tin = TenderId(kEast, kBronze, "ItemTin", 2);
	CHECK(hosted.Run(kBea, kBid, Bid{tin, "CompanyB", 100, 0}) == Result::Succeeded);
	hosted.FastForwardTo(kDay + 1);
	CHECK(hosted.TenderOf(tin).state == TenderState::Awarded);
	CHECK(hosted.TenderOf(TenderId(kEast, kBronze, "ItemCopper", 1)).state == TenderState::Unawarded);
	hosted.FastForwardTo(kDay + 120);
	std::map<std::string, std::size_t> open;
	for (const auto &[id, tender] : hosted.ProjectTenders())
		if (tender.state == TenderState::Open || tender.state == TenderState::Awarded)
			++open[tender.itemId];
	CHECK(open == std::map<std::string, std::size_t>{{"ItemCopper", 1}, {"ItemTin", 1}});
}


TEST_CASE("A save whose award or bids break their rules does not load")
{
	Hosted hosted;
	hosted.Direct();
	hosted.AddCompany("Bea", "CompanyB", 10'000);
	const std::uint64_t before = hosted.world.StateHash();
	const std::string tin = TenderId(kEast, kBronze, "ItemTin", 1);
	const auto awarded = [&](Hosted &broken)
	{
		broken.Direct();
		broken.AddCompany("Bea", "CompanyB", 10'000);
		REQUIRE(broken.Publishes("ItemTin", 1, 10'000, 1) == Result::Succeeded);
		REQUIRE(broken.Run(kBea, kBid, Bid{tin, "CompanyB", 6'000, 0}) == Result::Succeeded);
		broken.FastForwardTo(broken.TenderOf(tin).bidClose + 1);
		REQUIRE(broken.TenderOf(tin).state == TenderState::Awarded);
	};
	const auto refused = [&](auto change)
	{
		Hosted broken;
		awarded(broken);
		change(broken);
		CHECK_THROWS_AS(hosted.world.Load(broken.world.Save()), Jettison::Serialise::FormatError);
	};
	const auto account = [](Hosted &broken, Kind kind, const std::string &id) -> World::Account &
	{ return broken.world.Registry().get<World::Account>(broken.identities.Find(kind, id)); };
	const auto tender = [&](Hosted &broken) -> World::Tender &
	{ return broken.world.Registry().get<World::Tender>(broken.identities.Find(Kind::Tender, tin)); };
	refused([&](Hosted &broken) { account(broken, Kind::BondAccount, tin).balance += 1; });
	refused([&](Hosted &broken) { account(broken, Kind::TenderAccount, tin).balance += 1; });
	refused([&](Hosted &broken) { tender(broken).companyId = "CompanyNowhere"; });
	refused([&](Hosted &broken) { tender(broken).price = 10'001; });
	refused([&](Hosted &broken) { tender(broken).award = World::Award::NoBids; });
	refused(
	    [&](Hosted &broken)
	    {
		    entt::registry &registry = broken.world.Registry();
		    registry.emplace<World::Bid>(
		        broken.identities.Create(registry, Kind::Bid, World::BidId(tin, "CompanyB")), tin,
		        "CompanyB", 5'000, std::uint64_t{1}, std::uint64_t{0}, std::uint64_t{0});
	    });
	refused(
	    [&](Hosted &broken)
	    {
		    entt::registry &registry = broken.world.Registry();
		    registry.emplace<World::Account>(
		        broken.identities.Create(registry, Kind::BondAccount, "TenderNowhere"), 1);
	    });
	CHECK(hosted.world.StateHash() == before);

	Hosted good;
	awarded(good);
	hosted.world.Load(good.world.Save());
	CHECK(hosted.world.StateHash() == good.world.StateHash());
}


TEST_CASE("Influence sways a corrupt government's award as far as its bound, a clean one's not at all")
{
	const Actor cy{ActorKind::Principal, "Cy"};
	const auto awardOf = [&](double corruption, std::int64_t total, std::int64_t influence)
	{
		Hosted hosted;
		const std::string tin = hosted.AiTender();
		hosted.Corrupt(corruption);
		hosted.AddCompany("Bea", "CompanyB", 10'000);
		hosted.AddCompany("Cy", "CompanyC", 10'000);
		const std::int64_t treasury = hosted.Public();
		const std::uint64_t cys = hosted.Queue(cy, kBid, Bid{tin, "CompanyC", 6'000, 0});
		const std::uint64_t beas = hosted.Queue(kBea, kBid, Bid{tin, "CompanyB", total, 0, influence});
		hosted.world.Step();
		CHECK(hosted.Outcome(kBea, beas) == Result::Succeeded);
		CHECK(hosted.Outcome(cy, cys) == Result::Succeeded);

		// Paid into no account: the public one is as it was.
		CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 10'000 - influence);
		CHECK(hosted.Public() == treasury);
		hosted.FastForwardTo(hosted.TenderOf(tin).bidClose + 1);
		return hosted.TenderOf(tin);
	};

	// Equal totals: the earlier bid wins a clean tender; a corrupt one goes to influence it notices.
	CHECK(awardOf(0.0, 6'000, 0).companyId == "CompanyC");
	CHECK(awardOf(0.0, 6'000, 5'000).companyId == "CompanyC");
	CHECK(awardOf(0.5, 6'000, 1).companyId == "CompanyC");
	CHECK(awardOf(0.5, 6'000, 2).companyId == "CompanyB");

	// A dearer bid, its score its total less half its influence, ties at 6,000 and then passes it.
	CHECK(awardOf(0.5, 7'000, 2'000).companyId == "CompanyC");
	CHECK(awardOf(0.5, 7'000, 2'002).companyId == "CompanyB");

	// Never more than a quarter of its total off, however much is paid.
	CHECK(awardOf(1.0, 8'000, 9'000).companyId == "CompanyC");
	const World::Tender swayed = awardOf(1.0, 7'996, 9'000);
	CHECK(swayed.companyId == "CompanyB");
	CHECK(swayed.award == World::Award::Lowest);
	CHECK(swayed.price == 7'996);
	CHECK(swayed.bond == 800);
}


TEST_CASE("Influence never makes a bid eligible, lifts the budget or reaches a region a player directs")
{
	Hosted hosted;
	const std::string tin = hosted.AiTender();
	hosted.Corrupt(1.0);
	hosted.AddCompany("Bea", "CompanyB", 10'000);
	hosted.AddCompany("Cy", "CompanyC", 10'000);
	(void)hosted.Influenced();
	const auto bid = [&](std::int64_t total, std::int64_t influence, std::uint64_t revision = 0)
	{ return hosted.Run(kBea, kBid, Bid{tin, "CompanyB", total, revision, influence}); };
	CHECK(bid(10'001, 5'000) == Result::InvalidPrice);
	CHECK(bid(0, 5'000) == Result::InvalidPrice);
	CHECK(bid(6'000, -1) == Result::InvalidPrice);
	CHECK(bid(6'000, 10'001) == Result::InsufficientFunds);
	CHECK(bid(6'000, 5'000, 1) == Result::StaleRevision);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 10'000);
	CHECK(hosted.Influenced() == 0);

	// A region a player directs is protected: influence on its tender is refused, and influence paid
	// before a player came to direct it counts for nothing at the award, nor comes back.
	hosted.Direct();
	CHECK(bid(6'000, 1) == Result::NotAuthorised);
	hosted.Direct("");
	CHECK(bid(7'000, 4'000) == Result::Succeeded);
	CHECK(
	    hosted.Run(Actor{ActorKind::Principal, "Cy"}, kBid, Bid{tin, "CompanyC", 6'500, 0}) ==
	    Result::Succeeded);
	hosted.Direct();

	// At the bid close a bid is refused, its influence unpaid.
	hosted.FastForwardTo(hosted.TenderOf(tin).bidClose);
	const std::uint64_t late = hosted.Queue(kBea, kBid, Bid{tin, "CompanyB", 5'000, 1, 1'000});
	hosted.world.Step();
	CHECK(hosted.Outcome(kBea, late) == Result::Closed);
	CHECK(hosted.TenderOf(tin).companyId == "CompanyC");
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 6'000);
}


TEST_CASE("Influence is charged once as its bid is accepted, seen by its company alone, never refunded")
{
	Hosted hosted;
	const std::string tin = hosted.AiTender();
	hosted.Corrupt(0.5);
	hosted.AddCompany("Bea", "CompanyB", 10'000);
	hosted.AddCompany("Cy", "CompanyC", 10'000);
	(void)hosted.Influenced();
	const Bid first{tin, "CompanyB", 8'000, 0, 300};
	const std::uint64_t sequence = hosted.requests.NextSequence(kBea);
	CHECK(hosted.Run(kBea, kBid, first) == Result::Succeeded);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 9'700);
	CHECK(hosted.Influenced() == -300);

	// The request retried is answered from the ledger, and charges nothing.
	const Receipt retried = hosted.requests.Admit(
	    hosted.world, kBea, sequence, std::string{kBid}, kVersion,
	    Jettison::Serialise::BinaryArchive::Write(first, Jettison::Serialise::FormatVersion{kVersion}));
	CHECK(retried.status == Receipt::Status::Completed);
	CHECK(retried.result == Result::Succeeded);
	hosted.world.Step();
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 9'700);

	// A replacement's influence adds to the bid's.
	CHECK(hosted.Run(kBea, kBid, Bid{tin, "CompanyB", 7'000, 1, 200}) == Result::Succeeded);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 9'500);
	CHECK(hosted.Influenced() == -200);
	const auto bidsOf = [&](const Actor &actor)
	{
		std::vector<Manifest::Query::BidView> bids;
		for (const Manifest::Query::CompanyView &company :
		     Manifest::Query::Observe(hosted.world, hosted.identities, actor).companies)
			bids.insert(bids.end(), company.bids.begin(), company.bids.end());
		return bids;
	};
	const std::vector<Manifest::Query::BidView> beas = bidsOf(kBea);
	REQUIRE(beas.size() == 1);
	CHECK(beas[0].bid.influence == 500);
	CHECK(bidsOf(Actor{ActorKind::Principal, "Cy"}).empty());

	// Withdrawn, it stays spent.
	CHECK(hosted.Run(kBea, kWithdraw, Withdraw{tin, "CompanyB"}) == Result::Succeeded);
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyB") == 9'500);
}


TEST_CASE("A swayed tender and its influence survive a save on either side of its award, paid once")
{
	const Actor cy{ActorKind::Principal, "Cy"};
	Hosted hosted;
	const std::string tin = hosted.AiTender();
	hosted.Corrupt(0.5);
	hosted.AddCompany("Bea", "CompanyB", 10'000);
	hosted.AddCompany("Cy", "CompanyC", 10'000);
	REQUIRE(hosted.Run(kBea, kBid, Bid{tin, "CompanyB", 6'000, 0}) == Result::Succeeded);
	const Bid swaying{tin, "CompanyC", 6'000, 0, 2};
	const std::uint64_t sequence = hosted.Queue(cy, kBid, swaying);
	const std::vector<std::byte> pending = hosted.world.Save();
	hosted.world.Step();
	REQUIRE(hosted.Outcome(cy, sequence) == Result::Succeeded);
	const std::vector<std::byte> bidding = hosted.world.Save();
	const std::uint64_t close = hosted.TenderOf(tin).bidClose;
	hosted.FastForwardTo(close + 1);
	const std::vector<std::byte> awarded = hosted.world.Save();
	CHECK(hosted.TenderOf(tin).companyId == "CompanyC");
	CHECK(hosted.Balance(Kind::CompanyAccount, "CompanyC") == 9'398);

	for (const std::vector<std::byte> *pSave : {&pending, &bidding, &awarded})
	{
		Hosted loaded;
		loaded.world.Load(*pSave);
		if (pSave == &pending)
		{
			loaded.world.Step();

			// Retried after the load, it is answered from the ledger and pays nothing more.
			const Receipt retried = loaded.requests.Admit(
			    loaded.world, cy, sequence, std::string{kBid}, kVersion,
			    Jettison::Serialise::BinaryArchive::Write(
			        swaying, Jettison::Serialise::FormatVersion{kVersion}));
			CHECK(retried.status == Receipt::Status::Completed);
			CHECK(retried.result == Result::Succeeded);
		}
		loaded.FastForwardTo(close + 1);
		CHECK(loaded.world.StateHash() == hosted.world.StateHash());
		CHECK(loaded.TenderOf(tin).companyId == "CompanyC");
		CHECK(loaded.Balance(Kind::CompanyAccount, "CompanyC") == 9'398);
	}
}


TEST_CASE("A save whose region's corruption or bid's influence breaks its rules does not load")
{
	Hosted hosted;
	const std::uint64_t before = hosted.world.StateHash();
	const auto refused = [&](auto change)
	{
		Hosted broken;
		const std::string tin = broken.AiTender();
		broken.AddCompany("Bea", "CompanyB", 10'000);
		REQUIRE(broken.Run(kBea, kBid, Bid{tin, "CompanyB", 6'000, 0}) == Result::Succeeded);
		change(broken, tin);
		CHECK_THROWS_AS(hosted.world.Load(broken.world.Save()), Jettison::Serialise::FormatError);
	};
	refused([](Hosted &broken, const std::string &) { broken.Corrupt(1.5); });
	refused([](Hosted &broken, const std::string &) { broken.Corrupt(-0.1); });
	refused(
	    [](Hosted &broken, const std::string &tin)
	    {
		    broken.world.Registry()
		        .get<World::Bid>(broken.identities.Find(Kind::Bid, World::BidId(tin, "CompanyB")))
		        .influence = -1;
	    });
	CHECK(hosted.world.StateHash() == before);
}


TEST_CASE("Deliveries are paid their share of the total, an excess stays aboard, and the last fulfils")
{
	Hosted hosted;
	hosted.Direct();
	hosted.AddHauler("Di", {{"ItemCopper", 4}});
	REQUIRE(hosted.Publishes("ItemCopper", 9, 10'000, 1, 30) == Result::Succeeded);
	const std::string copper = TenderId(kEast, kBronze, "ItemCopper", 1);
	hosted.Award(copper, kDi, "Company1", 1'000);
	CHECK(hosted.Balance(Kind::BondAccount, copper) == 100);
	const std::int64_t credits = hosted.Balance(Kind::CompanyAccount, "Company1");
	const std::int64_t publicFunds = hosted.Public();
	const Deliver deliver{copper, "Ship1"};

	// Its handling at the station, charged for each delivery (L49).
	const auto handling = [](std::uint64_t totes) { return Handling("ItemCopper", totes); };
	const std::int64_t venue = hosted.Balance(Kind::VenueAccount, std::string{kGlaukos});

	// 4 of 9: 444.4 credits, to the nearest 444.
	CHECK(hosted.Run(kDi, kDeliver, deliver) == Result::Succeeded);
	CHECK(hosted.TenderOf(copper).delivered == 4);
	CHECK(hosted.Balance(Kind::TenderAccount, copper) == 556);
	CHECK(hosted.Balance(Kind::CompanyAccount, "Company1") == credits + 444 - handling(4));
	CHECK(hosted.Balance(Kind::VenueAccount, std::string{kGlaukos}) == venue + handling(4));
	CHECK(hosted.Cargo("Ship1").lots.empty());
	CHECK(hosted.Run(kDi, kDeliver, deliver) == Result::InsufficientStock);

	// 7 of 9: 777.8, to the nearest 778, so this one is paid 334.
	hosted.Cargo("Ship1").lots = {{"ItemCopper", 3}};
	CHECK(hosted.Run(kDi, kDeliver, deliver) == Result::Succeeded);
	CHECK(
	    hosted.Balance(Kind::CompanyAccount, "Company1") == credits + 778 - handling(4) - handling(3));
	CHECK(hosted.TenderOf(copper).state == TenderState::Awarded);

	// Five aboard for the two still owed: three stay aboard, and the total and the bond are paid.
	hosted.Cargo("Ship1").lots = {{"ItemCopper", 5}, {"ItemTin", 1}};
	CHECK(hosted.Run(kDi, kDeliver, deliver) == Result::Succeeded);
	const World::Tender fulfilled = hosted.TenderOf(copper);
	CHECK(fulfilled.state == TenderState::Fulfilled);
	CHECK(fulfilled.delivered == 9);
	CHECK(fulfilled.closed == hosted.world.Clock().Step() - 1);
	CHECK(
	    hosted.Balance(Kind::CompanyAccount, "Company1") ==
	    credits + 1'000 + 100 - handling(4) - handling(3) - handling(2));
	CHECK(hosted.Public() == publicFunds);
	CHECK(hosted.identities.Find(Kind::TenderAccount, copper) == entt::null);
	CHECK(hosted.identities.Find(Kind::BondAccount, copper) == entt::null);
	CHECK(hosted.Cargo("Ship1").lots == std::vector<World::Lot>{{"ItemCopper", 3}, {"ItemTin", 1}});
	CHECK(
	    hosted.Held().holdings ==
	    std::vector<World::Holding>{{std::string{kGlaukos}, "ItemCopper", 9, 0}});
	CHECK(hosted.Run(kDi, kDeliver, deliver) == Result::Closed);
	CHECK(hosted.Run(kDi, kAbandon, Abandon{copper}) == Result::Closed);
	CHECK(
	    MarksOf(hosted, "Company1") ==
	    std::vector<World::Mark>{
	        {World::Conduct::TenderDelivered, 10, fulfilled.closed, std::string{kEast}}});

	// Posted, its deliveries with it.
	Manifest::Query::Snapshot seen =
	    Manifest::Query::Observe(hosted.world, hosted.identities, kAda, kGlaukos);
	std::erase_if(seen.tenders, [](const auto &view) { return view.tender.projectId.empty(); });
	REQUIRE(seen.tenders.size() == 1);
	CHECK(seen.tenders[0].tender == fulfilled);
}


TEST_CASE(
    "A delivery is its contract's company's, from its ship docked at the venue, and refusals write "
    "nothing")
{
	Hosted hosted;
	hosted.Direct();
	hosted.AddHauler("Di", {{"ItemTin", 1}});
	hosted.AddHauler("Eve", {{"ItemTin", 1}});
	const Actor eve{ActorKind::Principal, "Eve"};
	REQUIRE(hosted.Publishes("ItemTin", 1, 10'000, 1, 1) == Result::Succeeded);
	const std::string tin = TenderId(kEast, kBronze, "ItemTin", 1);
	CHECK(hosted.Run(kDi, kDeliver, Deliver{tin, "Ship1"}) == Result::Closed);
	CHECK(hosted.Run(kDi, kAbandon, Abandon{tin}) == Result::Closed);
	hosted.Award(tin, kDi, "Company1", 500);
	const World::Tender awarded = hosted.TenderOf(tin);

	CHECK(hosted.Run(kDi, kDeliver, Deliver{"TenderNowhere", "Ship1"}) == Result::UnknownTarget);
	CHECK(hosted.Run(kDi, kDeliver, Deliver{tin, "ShipNowhere"}) == Result::UnknownTarget);
	CHECK(hosted.Run(kDi, kDeliver, Deliver{tin, "Ship2"}) == Result::NotAuthorised);
	CHECK(hosted.Run(eve, kDeliver, Deliver{tin, "Ship2"}) == Result::NotAuthorised);
	CHECK(hosted.Run(eve, kAbandon, Abandon{tin}) == Result::NotAuthorised);
	CHECK(hosted.Run(kDi, kAbandon, Abandon{"TenderNowhere"}) == Result::UnknownTarget);
	hosted.Ship("Ship1").dockedAt = "VenueDyflinn";
	CHECK(hosted.Run(kDi, kDeliver, Deliver{tin, "Ship1"}) == Result::WrongVenue);
	hosted.Ship("Ship1").dockedAt.clear();
	CHECK(hosted.Run(kDi, kDeliver, Deliver{tin, "Ship1"}) == Result::NotDocked);
	hosted.Ship("Ship1").dockedAt = kGlaukos;
	hosted.Cargo("Ship1").lots = {{"ItemCopper", 1}};
	CHECK(hosted.Run(kDi, kDeliver, Deliver{tin, "Ship1"}) == Result::InsufficientStock);
	CHECK(hosted.TenderOf(tin) == awarded);
	CHECK(hosted.Balance(Kind::TenderAccount, tin) == 500);
	CHECK(hosted.Cargo("Ship1").lots == std::vector<World::Lot>{{"ItemCopper", 1}});
	CHECK(hosted.Held().holdings.empty());
}


TEST_CASE("A delivery its supplier's account cannot be paid for is refused, and what is owed is exact")
{
	Hosted hosted;
	hosted.Direct();
	hosted.AddHauler("Di", {{"ItemCopper", 2}});
	REQUIRE(hosted.Publishes("ItemCopper", 9, 10'000, 1, 30) == Result::Succeeded);
	const std::string copper = TenderId(kEast, kBronze, "ItemCopper", 1);
	hosted.Award(copper, kDi, "Company1", 100);
	World::Account &company = hosted.world.Registry().get<World::Account>(
	    hosted.identities.Find(Kind::CompanyAccount, "Company1"));
	constexpr std::int64_t kNearLimit = std::numeric_limits<std::int64_t>::max() - 10;
	company.balance = kNearLimit;

	// 2 of 9 of 100 is 22 credits, past the account's room of 10: nothing delivered or paid.
	CHECK(hosted.Run(kDi, kDeliver, Deliver{copper, "Ship1"}) == Result::CapacityExceeded);
	CHECK(hosted.TenderOf(copper).delivered == 0);
	CHECK(company.balance == kNearLimit);
	CHECK(hosted.Balance(Kind::TenderAccount, copper) == 100);
	CHECK(hosted.Cargo("Ship1").lots == std::vector<World::Lot>{{"ItemCopper", 2}});

	// Half of a tender of four billion totes is half its total, to the nearest credit.
	World::Tender large;
	large.totes = 4'000'000'000;
	large.price = 3'999'999'999;
	large.delivered = 2'000'000'000;
	CHECK(World::Owed(large) == 2'000'000'000);
}


TEST_CASE("At its delivery close a contract short of its totes is in default, its deliveries kept")
{
	Hosted hosted;
	hosted.Direct();
	hosted.AddHauler("Di", {{"ItemCopper", 4}});
	REQUIRE(hosted.Publishes("ItemCopper", 9, 10'000, 1, 1) == Result::Succeeded);
	const std::string copper = TenderId(kEast, kBronze, "ItemCopper", 1);
	hosted.Award(copper, kDi, "Company1", 1'000);
	REQUIRE(hosted.Run(kDi, kDeliver, Deliver{copper, "Ship1"}) == Result::Succeeded);
	hosted.Cargo("Ship1").lots = {{"ItemCopper", 5}};

	const std::uint64_t close = hosted.TenderOf(copper).deliveryClose;
	hosted.FastForwardTo(close);
	const std::int64_t credits = hosted.Balance(Kind::CompanyAccount, "Company1");
	const std::int64_t publicFunds = hosted.Public();
	const std::uint64_t delivery = hosted.Queue(kDi, kDeliver, Deliver{copper, "Ship1"});
	const std::uint64_t abandon = hosted.Queue(kDi, kAbandon, Abandon{copper});
	hosted.world.Step();
	CHECK(hosted.Outcome(kDi, delivery) == Result::Closed);
	CHECK(hosted.Outcome(kDi, abandon) == Result::Closed);

	const World::Tender defaulted = hosted.TenderOf(copper);
	CHECK(defaulted.state == TenderState::Defaulted);
	CHECK(defaulted.closed == close);
	CHECK(defaulted.delivered == 4);

	// The total's 556 unpaid and the bond's share of the five missing, 55.6 rounded down, are the
	// public account's; the bond's other 45 is the supplier's again.
	CHECK(hosted.Public() == publicFunds + 556 + 55);
	CHECK(hosted.Balance(Kind::CompanyAccount, "Company1") == credits + 45);
	CHECK(hosted.identities.Find(Kind::TenderAccount, copper) == entt::null);
	CHECK(hosted.identities.Find(Kind::BondAccount, copper) == entt::null);
	CHECK(hosted.Held().holdings.empty());
	CHECK(
	    hosted.Project().store ==
	    std::vector<World::Hauled>{{std::string{kGlaukos}, "ItemCopper", 4, 0}});
	CHECK(hosted.Cargo("Ship1").lots == std::vector<World::Lot>{{"ItemCopper", 5}});

	// What its default leaves the project needing may be tendered again.
	CHECK(hosted.Publishes("ItemCopper", 6) == Result::InvalidQuantity);
	CHECK(hosted.Publishes("ItemCopper", 5) == Result::Succeeded);
}


TEST_CASE("A contract passed over to its delivery close leaves the bytes stepping does")
{
	Hosted stepped;
	Hosted passed;
	const std::string copper = TenderId(kEast, kBronze, "ItemCopper", 1);

	// A player's tender, published in the world's second step, so its closes fall on no turn's end.
	for (Hosted *pHosted : {&stepped, &passed})
	{
		pHosted->Direct();
		pHosted->AddHauler("Di", {{"ItemCopper", 4}});
		REQUIRE(pHosted->Publishes("ItemCopper", 9, 10'000, 1, 1) == Result::Succeeded);
		pHosted->Award(copper, kDi, "Company1", 1'000);
		REQUIRE(pHosted->Run(kDi, kDeliver, Deliver{copper, "Ship1"}) == Result::Succeeded);
	}
	const std::uint64_t close = stepped.TenderOf(copper).deliveryClose;
	stepped.FastForwardTo(close - 50);
	for (int step = 0; step < 100; ++step)
		stepped.world.Step();
	passed.FastForwardTo(close + 50);
	CHECK(stepped.TenderOf(copper).state == TenderState::Defaulted);
	CHECK(passed.TenderOf(copper).closed == close);
	CHECK(passed.world.StateHash() == stepped.world.StateHash());
}


TEST_CASE(
    "An abandoned contract forfeits its bond's undelivered share, and the AI tenders again at once")
{
	Hosted hosted;
	hosted.AddHauler("Di", {});
	const std::string copper = TenderId(kEast, kBronze, "ItemCopper", 1);
	REQUIRE(hosted.TenderOf(copper).totes == 9);
	hosted.Award(copper, kDi, "Company1", 1'000);
	const std::int64_t credits = hosted.Balance(Kind::CompanyAccount, "Company1");
	const std::int64_t publicFunds = hosted.Public();
	CHECK(hosted.Run(kBea, kAbandon, Abandon{copper}) == Result::NotAuthorised);
	CHECK(hosted.Run(kDi, kAbandon, Abandon{copper}) == Result::Succeeded);
	const std::uint64_t now = hosted.world.Clock().Step() - 1;

	const World::Tender abandoned = hosted.TenderOf(copper);
	CHECK(abandoned.state == TenderState::Defaulted);
	CHECK(abandoned.closed == now);
	CHECK(
	    MarksOf(hosted, "Company1") ==
	    std::vector<World::Mark>{{World::Conduct::TenderFailed, -40, now, std::string{kEast}}});
	CHECK(hosted.Balance(Kind::CompanyAccount, "Company1") == credits);
	std::vector<World::Tender> again;
	for (const auto &[id, tender] : hosted.Tenders())
		if (tender.itemId == "ItemCopper" && tender.state == TenderState::Open)
			again.push_back(tender);
	REQUIRE(again.size() == 1);
	CHECK(again[0].published == now);
	CHECK(again[0].totes == 9);

	// The whole total and the whole bond back, the new tender's budget reserved.
	CHECK(hosted.Public() == publicFunds + 1'000 + 100 - again[0].budget);
	CHECK(hosted.Run(kDi, kAbandon, Abandon{copper}) == Result::Closed);
}


TEST_CASE("A relief tender's goods are delivered into its region's households' stock")
{
	Hosted hosted;
	hosted.AddHauler("Di", {});
	const std::string needId = Governance().tuning.needs.front().needId;
	hosted.world.Registry()
	    .get<World::Pantry>(hosted.identities.Find(Kind::Household, std::string{kEast}))
	    .unmet.push_back({needId, 1.0, 0.5});
	hosted.FastForwardTo(60);
	std::string reliefId;
	for (const auto &[id, tender] : hosted.Tenders())
		if (tender.needId == needId && tender.regionId == kEast)
			reliefId = id;
	REQUIRE(!reliefId.empty());
	const World::Tender relief = hosted.TenderOf(reliefId);
	hosted.Award(reliefId, kDi, "Company1", 1);
	hosted.Ship("Ship1").dockedAt = relief.venueId;
	hosted.Cargo("Ship1").lots = {{relief.itemId, relief.totes}};

	CHECK(hosted.Run(kDi, kDeliver, Deliver{reliefId, "Ship1"}) == Result::Succeeded);
	CHECK(hosted.TenderOf(reliefId).state == TenderState::Fulfilled);
	const World::Stock &households = hosted.world.Registry().get<World::Stock>(
	    hosted.identities.Find(Kind::Household, std::string{kEast}));
	const auto held = std::ranges::find_if(
	    households.holdings, [&](const World::Holding &holding)
	    { return holding.venueId == relief.venueId && holding.itemId == relief.itemId; });
	REQUIRE(held != households.holdings.end());
	CHECK(held->available >= relief.totes);
	CHECK(hosted.Held().holdings.empty());
}


TEST_CASE(
    "A save part-way through a contract loads, and one whose deliveries break their rules does not")
{
	const std::string copper = TenderId(kEast, kBronze, "ItemCopper", 1);
	const auto delivering = [&](Hosted &hosted)
	{
		hosted.Direct();
		hosted.AddHauler("Di", {{"ItemCopper", 4}});
		REQUIRE(hosted.Publishes("ItemCopper", 9, 10'000, 1, 30) == Result::Succeeded);
		hosted.Award(copper, kDi, "Company1", 1'000);
		REQUIRE(hosted.Run(kDi, kDeliver, Deliver{copper, "Ship1"}) == Result::Succeeded);
	};
	Hosted hosted;
	delivering(hosted);
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.TenderOf(copper) == hosted.TenderOf(copper));
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	const std::uint64_t before = hosted.world.StateHash();
	const auto refused = [&](auto change)
	{
		Hosted broken;
		delivering(broken);
		change(broken);
		CHECK_THROWS_AS(hosted.world.Load(broken.world.Save()), Jettison::Serialise::FormatError);
	};
	const auto tender = [&](Hosted &broken) -> World::Tender &
	{
		return broken.world.Registry().get<World::Tender>(broken.identities.Find(Kind::Tender, copper));
	};

	// Its account holds the total less the 444 paid.
	refused(
	    [&](Hosted &broken)
	    {
		    broken.world.Registry()
		        .get<World::Account>(broken.identities.Find(Kind::TenderAccount, copper))
		        .balance += 444;
	    });
	refused([&](Hosted &broken) { tender(broken).delivered = 10; });
	refused([&](Hosted &broken) { tender(broken).state = TenderState::Fulfilled; });
	refused(
	    [&](Hosted &broken)
	    {
		    tender(broken).state = TenderState::Defaulted;
		    tender(broken).closed = broken.world.Clock().Step();
	    });
	CHECK(hosted.world.StateHash() == before);
}


TEST_CASE("A governor's queue runs its projects in order, and a cancel keeps what was delivered")
{
	constexpr std::string_view kWest = "RegionGlaukosWest";
	constexpr std::string_view kGuild = "ProjectSmeltersGuild";
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();

	// Fixture bootstrap: Ada directs Glaukos West's council, as founding lets a player, and its
	// workshop stands.
	registry
	    .get<World::Organisation>(
	        hosted.identities.Find(Kind::Organisation, "OrganisationGlaukosWestCouncil"))
	    .principalId = "Ada";
	registry.get<World::Facilities>(hosted.identities.Find(Kind::Region, std::string{kWest}))
	    .facilities = {
	    {"FacilityGlaukosWestWorkshop", Manifest::Content::FacilityKind::Workshop, true}};
	const auto queue = [&](const Actor &actor, std::string_view region, std::string_view project)
	{ return hosted.Run(actor, kQueue, Queue{std::string{region}, std::string{project}}); };
	const auto cancel = [&](std::string_view project)
	{
		return hosted.Run(
		    kAda, kCancelProject, CancelProject{std::string{kWest}, std::string{project}});
	};
	const auto project = [&](std::string_view id) -> World::Project &
	{
		const entt::entity entity = hosted.identities.Find(Kind::Project, World::ProjectId(kWest, id));
		REQUIRE(entity != entt::null);
		return registry.get<World::Project>(entity);
	};
	const auto treasury = [&] { return hosted.Balance(Kind::PublicAccount, std::string{kWest}); };

	CHECK(queue(kBea, kWest, kGuild) == Result::NotAuthorised);
	CHECK(queue(kAda, kEast, kGuild) == Result::NotAuthorised);
	CHECK(queue(kAda, kWest, "ProjectNone") == Result::UnknownTarget);
	CHECK(queue(kAda, "RegionNowhere", kGuild) == Result::UnknownTarget);
	CHECK(hosted.identities.Find(Kind::Project, World::ProjectId(kWest, kGuild)) == entt::null);

	// The first queued is the head at once; the next waits behind it.
	CHECK(queue(kAda, kWest, kGuild) == Result::Succeeded);
	CHECK(queue(kAda, kWest, kBronze) == Result::Succeeded);
	CHECK(queue(kAda, kWest, kGuild) == Result::AlreadyQueued);
	CHECK(project(kGuild).phase == ProjectPhase::Tendering);
	CHECK(project(kBronze).phase == ProjectPhase::Queued);
	CHECK(project(kBronze).queued > project(kGuild).queued);
	const auto publish = [&](std::string_view projectId, std::string_view item, std::uint64_t totes)
	{
		return hosted.Run(
		    kAda, kPublish,
		    Publish{
		        std::string{kWest}, std::string{projectId}, std::string{item}, std::string{kGlaukos},
		        totes, 1'000, 2, 30});
	};
	CHECK(publish(kBronze, "ItemCopper", 9) == Result::InvalidQuantity);
	const std::int64_t funds = treasury();
	CHECK(publish(kGuild, "ItemCopper", 3) == Result::Succeeded);
	CHECK(treasury() == funds - 1'000);

	// Cancelled: its open tender closed with its budget back, and Bronze the head.
	CHECK(cancel(kGuild) == Result::Succeeded);
	CHECK(treasury() == funds);
	for (const auto &[id, tender] : hosted.Tenders())
		if (tender.regionId == kWest)
			CHECK(tender.state == TenderState::Cancelled);
	CHECK(project(kGuild).phase == ProjectPhase::Cancelled);
	CHECK(project(kBronze).phase == ProjectPhase::Tendering);
	CHECK(cancel(kGuild) == Result::Closed);
	CHECK(cancel("ProjectNone") == Result::UnknownTarget);

	// What an awarded contract delivered to it is kept, saved, and taken up again behind Bronze.
	registry.get<World::Stock>(hosted.identities.Find(Kind::Project, World::ProjectId(kWest, kGuild)))
	    .holdings = {{std::string{kGlaukos}, "ItemCopper", 3, 0}};
	CHECK(queue(kAda, kWest, kGuild) == Result::Succeeded);
	CHECK(project(kGuild).phase == ProjectPhase::Queued);
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());

	// Bronze cannot start where smelting is not known; taken out, the guild starts once its copper has
	// come down, teaches smelting, and Bronze, queued again, is the head.
	CHECK(cancel(kBronze) == Result::Succeeded);
	CHECK(queue(kAda, kWest, kBronze) == Result::Succeeded);
	hosted.FastForwardTo(hosted.world.Clock().Step() + 2 * 3'600 + 1);
	CHECK(project(kGuild).phase == ProjectPhase::Working);
	CHECK(project(kBronze).phase == ProjectPhase::Queued);
	CHECK(cancel(kGuild) == Result::Closed);
	hosted.FastForwardTo(hosted.world.Clock().Step() + 3 * kDay);
	CHECK(project(kGuild).phase == ProjectPhase::Done);
	CHECK(hosted.Knows(kWest).skills == std::vector<World::SkillRank>{{"SkillSmelting", 1}});
	CHECK(project(kBronze).phase == ProjectPhase::Tendering);
	CHECK(queue(kAda, kWest, kGuild) == Result::AlreadyQueued);
}


TEST_CASE(
    "Projects work in entity order: a stocked one a head gives way to starts then or the step after")
{
	constexpr std::string_view kWest = "RegionGlaukosWest";
	const std::string head = "ProjectHead";
	const std::string next = "ProjectNext";
	Manifest::Content::ContentSet content = Governance();
	for (const auto &[projectId, skillId] :
	     {std::pair{head, "SkillSmelting"}, std::pair{next, "SkillAgriculture"}})
	{
		Manifest::Content::ProjectDefinition &project = content.tuning.projects.emplace_back();
		project.projectId = projectId;
		project.inputs = {{"ItemCopper", 2}};
		project.workDays = 1;
		project.teachesSkill = skillId;
		project.rank = 1;
		project.lotCredits = 1;
	}
	for (const bool nextIsLater : {false, true})
	{
		CAPTURE(nextIsLater);
		Hosted hosted{content};
		entt::registry &registry = hosted.world.Registry();
		registry
		    .get<World::Organisation>(
		        hosted.identities.Find(Kind::Organisation, "OrganisationGlaukosWestCouncil"))
		    .principalId = "Ada";
		const auto queue = [&](const std::string &projectId)
		{
			REQUIRE(
			    hosted.Run(kAda, kQueue, Queue{std::string{kWest}, projectId}) == Result::Succeeded);
		};
		const auto entity = [&](const std::string &projectId)
		{ return hosted.identities.Find(Kind::Project, World::ProjectId(kWest, projectId)); };

		// Queued first and cancelled, the next keeps the entity before the head's.
		if (!nextIsLater)
		{
			queue(next);
			REQUIRE(
			    hosted.Run(kAda, kCancelProject, CancelProject{std::string{kWest}, next}) ==
			    Result::Succeeded);
		}
		queue(head);
		queue(next);
		REQUIRE((entt::to_integral(entity(next)) > entt::to_integral(entity(head))) == nextIsLater);

		// Fixture bootstrap: both hold all they need.
		for (const std::string &projectId : {head, next})
			registry.get<World::Stock>(entity(projectId)).holdings = {
			    {std::string{kGlaukos}, "ItemCopper", 2, 0}};
		const World::Project &first = registry.get<World::Project>(entity(head));
		const World::Project &second = registry.get<World::Project>(entity(next));
		const std::uint64_t last = hosted.world.Clock().Step() + 2 * kDay;
		while (first.phase != ProjectPhase::Done && hosted.world.Clock().Step() < last)
			hosted.world.Step();
		REQUIRE(first.phase == ProjectPhase::Done);
		CHECK(second.phase == (nextIsLater ? ProjectPhase::Working : ProjectPhase::Tendering));
		CHECK(second.worked == (nextIsLater ? 1 : 0));
		CHECK(second.store.empty() == nextIsLater);
		hosted.world.Step();
		CHECK(second.phase == ProjectPhase::Working);
		CHECK(second.worked == (nextIsLater ? 2 : 1));
	}
}


TEST_CASE("An AI-run region develops its skills rank by rank, as far as goods are made for it")
{
	constexpr std::string_view kWest = "RegionGlaukosWest";
	Manifest::Content::ContentSet content = Governance();
	content.tuning.ranks.skills.clear();
	const auto fields = [&](int rank, const std::string &itemId)
	{
		Manifest::Content::ProjectDefinition &project = content.tuning.projects.emplace_back();
		project.projectId = std::format("ProjectFields{}", rank);
		project.inputs = {{itemId, 2}};
		project.workDays = 1;
		project.teachesSkill = "SkillAgriculture";
		project.rank = rank;

		// A credit's lot is the least there is, a tote.
		project.lotCredits = 1;
	};
	fields(1, "ItemCopper");
	fields(2, "ItemTin");

	// With nothing in the scenario to make bronze, the AI leaves the third rank be.
	fields(3, "ItemBronze");
	for (Manifest::Content::VenueDefinition &venue : content.scenarios.at("governance").venues)
		std::erase_if(
		    venue.market,
		    [](const Manifest::Content::MarketEntry &entry) { return entry.itemId == "ItemBronze"; });
	Hosted hosted{content};
	entt::registry &registry = hosted.world.Registry();
	const auto project = [&](int rank)
	{
		return hosted.identities.Find(
		    Kind::Project, World::ProjectId(kWest, std::format("ProjectFields{}", rank)));
	};
	const auto deliver = [&](int rank, const std::string &itemId)
	{
		REQUIRE(project(rank) != entt::null);
		CHECK(registry.get<const World::Project>(project(rank)).phase == ProjectPhase::Tendering);
		CHECK(
		    std::ranges::any_of(
		        hosted.ProjectTenders(),
		        [&](const auto &entry)
		        {
			        return entry.second.regionId == kWest && entry.second.itemId == itemId &&
			               entry.second.state == TenderState::Open;
		        }));
		registry.get<World::Stock>(project(rank)).holdings = {{std::string{kGlaukos}, itemId, 2, 0}};
		hosted.FastForwardTo(hosted.world.Clock().Step() + 2 * kDay);
		CHECK(registry.get<const World::Project>(project(rank)).phase == ProjectPhase::Done);
		CHECK(hosted.Knows(kWest).skills == std::vector<World::SkillRank>{{"SkillAgriculture", rank}});
	};

	// No workshop stands there, and the fields need none.
	hosted.world.Step();
	CHECK(project(2) == entt::null);
	const std::map<std::string, World::Tender> lots = hosted.ProjectTenders();
	CHECK(
	    std::ranges::count_if(
	        lots, [&](const auto &entry)
	        { return entry.second.regionId == kWest && entry.second.totes == 1; }) == 2);
	deliver(1, "ItemCopper");

	// Badly kept up, the first rank holds back the second, its goods there or not.
	hosted.Knows(kWest).skills.at(0).kept = 0.2;
	registry.get<World::Stock>(project(2)).holdings = {{std::string{kGlaukos}, "ItemTin", 2, 0}};
	hosted.FastForwardTo(hosted.world.Clock().Step() + kDay);
	CHECK(registry.get<const World::Project>(project(2)).phase == ProjectPhase::Tendering);
	hosted.Knows(kWest).skills.at(0).kept = 1.0;
	REQUIRE(registry.get<World::Stock>(project(2)).holdings.empty());
	registry.get<World::Project>(project(2)).store.clear();
	hosted.FastForwardTo(hosted.world.Clock().Step() + kDay);
	deliver(2, "ItemTin");
	CHECK(project(3) == entt::null);

	Hosted loaded{content};
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE("A player's development policy tenders the head's inputs within its limit, and says why not")
{
	constexpr std::string_view kWest = "RegionGlaukosWest";
	const std::string west{kWest};
	Hosted hosted;
	entt::registry &registry = hosted.world.Registry();

	// Fixture bootstrap: Ada directs Glaukos West's council, and its guild is queued.
	registry
	    .get<World::Organisation>(
	        hosted.identities.Find(Kind::Organisation, "OrganisationGlaukosWestCouncil"))
	    .principalId = "Ada";
	CHECK(hosted.Run(kAda, kQueue, Queue{west, "ProjectSmeltersGuild"}) == Result::Succeeded);
	const auto set = [&](const Actor &actor, std::string regionId, bool tender, std::int64_t limit)
	{ return hosted.Run(actor, kSetDevelopment, SetDevelopment{std::move(regionId), tender, limit}); };
	const auto wests = [&]
	{
		std::vector<World::Tender> tenders;
		for (const auto &[id, tender] : hosted.Tenders())
			if (tender.regionId == kWest)
				tenders.push_back(tender);
		return tenders;
	};
	const entt::entity region = hosted.identities.Find(Kind::Region, west);
	const auto policy = [&] { return registry.get<World::Development>(region); };

	// With no policy, a player's region is not the AI's to tender for.
	hosted.FastForwardTo(120);
	CHECK(wests().empty());
	CHECK_FALSE(registry.all_of<World::Development>(region));

	CHECK(set(kBea, west, true, 1'000'000) == Result::NotAuthorised);
	CHECK(set(kAda, std::string{kEast}, true, 1'000'000) == Result::NotAuthorised);
	CHECK(set(kAda, "RegionNowhere", true, 1'000'000) == Result::UnknownTarget);
	CHECK(set(kAda, west, true, -1) == Result::InvalidQuantity);
	CHECK_FALSE(registry.all_of<World::Development>(region));

	// Past its limit it waits, and says so.
	CHECK(set(kAda, west, true, 10) == Result::Succeeded);
	hosted.FastForwardTo(180);
	CHECK(wests().empty());
	CHECK(policy() == World::Development{true, 10, World::DevelopmentWait::SpendingLimit});

	// Within it but with its treasury empty, it waits for the funds.
	World::Account &treasury =
	    registry.get<World::Account>(hosted.identities.Find(Kind::PublicAccount, west));
	const std::int64_t funds = treasury.balance;
	treasury.balance = 0;
	CHECK(set(kAda, west, true, 1'000'000) == Result::Succeeded);
	CHECK(policy().wait == World::DevelopmentWait::None);
	hosted.FastForwardTo(240);
	CHECK(wests().empty());
	CHECK(policy().wait == World::DevelopmentWait::InsufficientFunds);

	// Funded, the guild's copper is tendered at the turn's end as an AI region's would be.
	treasury.balance = funds;
	hosted.FastForwardTo(300);
	REQUIRE(wests().size() == 1);
	const World::Tender tendered = wests()[0];
	CHECK(tendered.projectId == "ProjectSmeltersGuild");
	CHECK(tendered.itemId == "ItemCopper");
	CHECK(tendered.totes == 3);
	CHECK(tendered.bidClose == tendered.published + kDay);
	CHECK(policy().wait == World::DevelopmentWait::None);

	// Saved and loaded alike; turned off, a cancelled tender is not tendered again.
	Hosted loaded;
	loaded.world.Load(hosted.world.Save());
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	CHECK(set(kAda, west, false, 1'000'000) == Result::Succeeded);
	std::string tenderId;
	for (const auto &[id, tender] : hosted.Tenders())
		if (tender.regionId == kWest)
			tenderId = id;
	CHECK(hosted.Run(kAda, kCancel, Cancel{tenderId}) == Result::Succeeded);
	hosted.FastForwardTo(360);
	CHECK(wests().size() == 1);
}


namespace
{
constexpr std::string_view kFar = "VenueDyflinn";


// The totes of freight the ship carries.
std::uint64_t Chartered(const entt::registry &registry, std::string_view shipId)
{
	std::uint64_t totes = 0;
	for (const World::Lot &lot : World::FreightAboard(registry, shipId))
		totes += lot.totes;
	return totes;
}

// Companies Company1 (Gil, the shipper, holding 12 tin at Jorvik), Company2 (Fay) and Company3 (Gus),
// each with a ship, Ship1 to Ship3, docked at Jorvik.
struct Shipping
{
	Shipping()
	{
		hosted.AddHauler("Gil", {});
		hosted.AddHauler("Fay", {});
		hosted.AddHauler("Gus", {});
		Stock().holdings = {{std::string{kGlaukos}, "ItemTin", 12, 0}};
	}


	World::Stock &Stock()
	{
		return hosted.world.Registry().get<World::Stock>(
		    hosted.identities.Find(Kind::Company, "Company1"));
	}


	std::uint64_t Held(std::string_view venue)
	{
		const World::Holding *pHolding = World::Find(Stock().holdings, venue, "ItemTin");
		return pHolding != nullptr ? pHolding->available + pHolding->reserved : 0;
	}


	std::uint64_t Hold()
	{
		return hosted.identities
		    .Hold(
		        hosted.Ship("Ship3"), hosted.world.Registry().try_get<World::Systems>(
		                                  hosted.identities.Find(Kind::Ship, "Ship3")))
		    .value();
	}


	// Each company's credits from freight, its bonds and their return or forfeit since the last call,
	// as the activity log has them: what the berth fees and the like leave out.
	std::map<std::string, std::int64_t> Flows()
	{
		std::map<std::string, std::int64_t> flows;
		for (const Jettison::Sim::SimEvent &raised : hosted.world.Events().Take())
			if (const auto *pActivity = raised.event.try_cast<const World::Activity>();
			    pActivity != nullptr &&
			    (pActivity->what == "freight" || pActivity->what.starts_with("bond")))
				flows[pActivity->companyId] += pActivity->credits;
		return flows;
	}


	// Gil's post of tin from Jorvik to Dyflinn, bids closing in a day, ten days to deliver; its ID.
	Result Posts(std::uint64_t totes, std::int64_t fee, std::string *pId = nullptr)
	{
		const Result result = hosted.Run(
		    kGil, Fr::kPost,
		    Fr::Post{
		        "Company1", "ItemTin", std::string{kGlaukos}, std::string{kFar}, totes, fee, 1, 10});
		if (pId != nullptr && result == Result::Succeeded)
			*pId = std::format("Freight{}", hosted.identities.LastIssued(Kind::Freight));
		return result;
	}


	Result BidsAt(
	    const std::string &id, const Actor &actor, const std::string &company, std::int64_t fee)
	{
		return hosted.Run(actor, Fr::kBid, Fr::Bid{id, company, fee, 0});
	}


	World::Freight FreightOf(const std::string &id) const
	{
		const entt::entity entity = hosted.identities.Find(Kind::Freight, id);
		REQUIRE(entity != entt::null);
		return hosted.world.Registry().get<World::Freight>(entity);
	}


	// Gus's bid of 600 wins Gil's post of tin for 1,000, after Fay's of 800: the contract awarded.
	std::string Awarded(std::uint64_t totes = 6)
	{
		std::string id;
		REQUIRE(Posts(totes, 1'000, &id) == Result::Succeeded);
		REQUIRE(BidsAt(id, kFay, "Company2", 800) == Result::Succeeded);
		REQUIRE(BidsAt(id, kGus, "Company3", 600) == Result::Succeeded);
		hosted.FastForwardTo(FreightOf(id).bidClose + 1);
		REQUIRE(FreightOf(id).state == TenderState::Awarded);
		return id;
	}


	Result Collects(const std::string &id, const std::string &ship, const Actor &actor = kGus)
	{
		return hosted.Run(actor, Fr::kCollect, Fr::Collect{id, ship});
	}


	Result Delivers(const std::string &id, const std::string &ship, const Actor &actor = kGus)
	{
		return hosted.Run(actor, Fr::kDeliver, Fr::Deliver{id, ship});
	}


	static inline const Actor kGil{ActorKind::Principal, "Gil"};
	static inline const Actor kFay{ActorKind::Principal, "Fay"};
	static inline const Actor kGus{ActorKind::Principal, "Gus"};
	Hosted hosted;
};
} // namespace


TEST_CASE("A posted load is carried by the winning bidder and paid on delivery")
{
	Shipping shipping;
	Hosted &hosted = shipping.hosted;
	REQUIRE(shipping.Hold() >= 6);
	(void)shipping.Flows();
	std::string id;
	REQUIRE(shipping.Posts(6, 1'000, &id) == Result::Succeeded);
	CHECK(id == "Freight1");

	// Posted, its goods and fee are the contract's.
	CHECK(shipping.Held(kGlaukos) == 6);
	CHECK(shipping.Flows() == std::map<std::string, std::int64_t>{{"Company1", -1'000}});
	CHECK(hosted.Balance(Kind::TenderAccount, id) == 1'000);
	const World::Freight posted = shipping.FreightOf(id);
	CHECK(posted.state == TenderState::Open);
	CHECK(posted.bidClose == posted.published + kDay);
	CHECK(posted.destinationId == kFar);

	// The lowest bid wins at the bid close and locks its bond; the fee beyond its price returns.
	CHECK(shipping.BidsAt(id, shipping.kFay, "Company2", 800) == Result::Succeeded);
	CHECK(shipping.BidsAt(id, shipping.kGus, "Company3", 600) == Result::Succeeded);
	hosted.FastForwardTo(posted.bidClose + 1);
	const World::Freight awarded = shipping.FreightOf(id);
	CHECK(awarded.state == TenderState::Awarded);
	CHECK(awarded.award == World::Award::Lowest);
	CHECK(awarded.carrierId == "Company3");
	CHECK(awarded.price == 600);
	CHECK(awarded.bond == 60);
	CHECK(awarded.deliveryClose == posted.bidClose + 10 * kDay);
	CHECK(
	    shipping.Flows() == std::map<std::string, std::int64_t>{{"Company1", 400}, {"Company3", -60}});
	CHECK(hosted.Balance(Kind::BondAccount, id) == 60);
	CHECK(hosted.Balance(Kind::TenderAccount, id) == 600);
	CHECK(shipping.BidsAt(id, shipping.kFay, "Company2", 1) == Result::Closed);

	// Only the carrier's ships carry it; the goods take the ship's hold and stay no one's cargo.
	CHECK(shipping.Collects(id, "Ship2", shipping.kFay) == Result::NotAuthorised);
	CHECK(shipping.Collects(id, "Ship3", shipping.kFay) == Result::NotAuthorised);
	hosted.Ship("Ship3").dockedAt = kFar;
	CHECK(shipping.Collects(id, "Ship3") == Result::WrongVenue);
	CHECK(shipping.Delivers(id, "Ship3") == Result::InsufficientStock);
	hosted.Ship("Ship3").dockedAt.clear();
	CHECK(shipping.Collects(id, "Ship3") == Result::NotDocked);
	hosted.Ship("Ship3").dockedAt = kGlaukos;
	const std::int64_t origin = hosted.Balance(Kind::VenueAccount, std::string{kGlaukos});
	const std::int64_t carrier = hosted.Balance(Kind::CompanyAccount, "Company3");
	CHECK(shipping.Collects(id, "Ship3") == Result::Succeeded);
	CHECK(shipping.FreightOf(id).collected == 6);
	CHECK(shipping.FreightOf(id).shipId == "Ship3");

	// The carrier pays each station's handling, once (L49), and the shipper none.
	const std::int64_t handled = Handling("ItemTin", 6);
	REQUIRE(handled > 0);
	CHECK(hosted.Balance(Kind::VenueAccount, std::string{kGlaukos}) == origin + handled);
	CHECK(hosted.Balance(Kind::CompanyAccount, "Company3") == carrier - handled);
	CHECK(Chartered(hosted.world.Registry(), "Ship3") == 6);
	CHECK(hosted.Cargo("Ship3").lots.empty());
	CHECK(shipping.Collects(id, "Ship3") == Result::Closed);
	CHECK(shipping.Delivers(id, "Ship3") == Result::WrongVenue);

	// Delivered docked at the destination, into the shipper's holding, paying the carrier and returning
	// its bond.
	hosted.Ship("Ship3").dockedAt = kFar;
	CHECK(shipping.Delivers(id, "Ship3", shipping.kFay) == Result::NotAuthorised);
	const std::int64_t destination = hosted.Balance(Kind::VenueAccount, std::string{kFar});
	CHECK(shipping.Delivers(id, "Ship3") == Result::Succeeded);
	CHECK(hosted.Balance(Kind::VenueAccount, std::string{kFar}) == destination + handled);
	const World::Freight done = shipping.FreightOf(id);
	CHECK(done.state == TenderState::Fulfilled);
	CHECK(done.delivered == 6);
	CHECK(shipping.Flows() == std::map<std::string, std::int64_t>{{"Company3", 660}});
	CHECK(shipping.Held(kFar) == 6);
	CHECK(shipping.Held(kGlaukos) == 6);
	CHECK(Chartered(hosted.world.Registry(), "Ship3") == 0);
	CHECK(hosted.identities.Find(Kind::TenderAccount, id) == entt::null);
	CHECK(hosted.identities.Find(Kind::BondAccount, id) == entt::null);
	CHECK(shipping.Delivers(id, "Ship3") == Result::Closed);

	// A fee of 600 is below the least a good mark is made for (L122).
	CHECK(MarksOf(hosted, "Company3").empty());
}


TEST_CASE("Freight marks its carrier's social score, but a company's own freight never does")
{
	Shipping shipping;
	Hosted &hosted = shipping.hosted;
	const auto carried = [&](const Actor &actor, const std::string &company, const std::string &ship)
	{
		std::string id;
		REQUIRE(shipping.Posts(6, 1'000, &id) == Result::Succeeded);
		REQUIRE(shipping.BidsAt(id, actor, company, 1'000) == Result::Succeeded);
		hosted.FastForwardTo(shipping.FreightOf(id).bidClose + 1);
		hosted.Ship(ship).dockedAt = kGlaukos;
		REQUIRE(shipping.Collects(id, ship, actor) == Result::Succeeded);
		hosted.Ship(ship).dockedAt = kFar;
		REQUIRE(shipping.Delivers(id, ship, actor) == Result::Succeeded);
		return shipping.FreightOf(id).closed;
	};
	const std::uint64_t closed = carried(shipping.kGus, "Company3", "Ship3");
	CHECK(
	    MarksOf(hosted, "Company3") ==
	    std::vector<World::Mark>{{World::Conduct::FreightDelivered, 10, closed, "Company1"}});
	carried(shipping.kGil, "Company1", "Ship1");
	CHECK(MarksOf(hosted, "Company1").empty());
}


TEST_CASE("A load bigger than the hold is carried in trips, each paid its share, the last the rest")
{
	Shipping shipping;
	Hosted &hosted = shipping.hosted;
	const std::uint64_t hold = shipping.Hold();
	REQUIRE(hold >= 2);
	shipping.Stock().holdings = {{std::string{kGlaukos}, "ItemTin", hold + 3, 0}};
	const std::string id = shipping.Awarded(hold + 3);
	(void)shipping.Flows();
	hosted.Cargo("Ship3").lots = {{"ItemCopper", 1}};

	// The cargo aboard takes the hold's room first; a ship full of freight takes no other load.
	CHECK(shipping.Collects(id, "Ship3") == Result::Succeeded);
	CHECK(shipping.FreightOf(id).collected == hold - 1);
	CHECK(shipping.Collects(id, "Ship3") == Result::CapacityExceeded);
	hosted.Cargo("Ship3").lots.clear();
	CHECK(shipping.Collects(id, "Ship3") == Result::Succeeded);
	CHECK(shipping.FreightOf(id).collected == hold);
	hosted.world.Registry()
	    .get<World::Stock>(hosted.identities.Find(Kind::Company, "Company3"))
	    .holdings = {{std::string{kGlaukos}, "ItemTin", 1, 0}};
	CHECK(
	    hosted.Run(
	        shipping.kGus, Manifest::Company::kLoad,
	        Manifest::Company::Move{"Ship3", std::string{kGlaukos}, "ItemTin", 1}) ==
	    Result::CapacityExceeded);

	// A trip's delivery is paid its share, rounded to the nearest credit.
	hosted.Ship("Ship3").dockedAt = kFar;
	CHECK(shipping.Delivers(id, "Ship3") == Result::Succeeded);
	const World::Freight trip = shipping.FreightOf(id);
	CHECK(trip.delivered == hold);
	CHECK(trip.state == TenderState::Awarded);
	const std::int64_t first = World::Owed(trip);
	CHECK(shipping.Flows() == std::map<std::string, std::int64_t>{{"Company3", first}});
	CHECK(Chartered(hosted.world.Registry(), "Ship3") == 0);

	hosted.Ship("Ship3").dockedAt = std::string{kGlaukos};
	CHECK(shipping.Collects(id, "Ship3") == Result::Succeeded);
	hosted.Ship("Ship3").dockedAt = kFar;
	CHECK(shipping.Delivers(id, "Ship3") == Result::Succeeded);
	CHECK(shipping.FreightOf(id).state == TenderState::Fulfilled);
	CHECK(shipping.Flows() == std::map<std::string, std::int64_t>{{"Company3", 600 - first + 60}});
	CHECK(shipping.Held(kFar) == hold + 3);
}


TEST_CASE("A contract short of its totes at its delivery close is in default, its goods returned")
{
	Shipping shipping;
	Hosted &hosted = shipping.hosted;
	const std::string id = shipping.Awarded();
	REQUIRE(shipping.Collects(id, "Ship3") == Result::Succeeded);

	// A warehouse with room for two of the six takes two; the rest stays aboard.
	hosted.Ship("Ship3").dockedAt = kFar;
	shipping.Stock().holdings.insert(
	    shipping.Stock().holdings.begin(),
	    {std::string{kFar}, "ItemTin", Manifest::Core::kMaxWarehouseTotes - 2, 0});
	CHECK(shipping.Delivers(id, "Ship3") == Result::Succeeded);
	CHECK(shipping.FreightOf(id).delivered == 2);
	CHECK(shipping.Delivers(id, "Ship3") == Result::CapacityExceeded);

	// At its delivery close: its 600 less the 200 paid, 400, back to the shipper, who is paid the
	// bond's share of the four missing, 40, and has the four back at the origin, the carrier's other 20
	// returned.
	const std::uint64_t close = shipping.FreightOf(id).deliveryClose;
	hosted.FastForwardTo(close);
	(void)shipping.Flows();
	const std::uint64_t origin = shipping.Held(kGlaukos);
	const std::uint64_t abandon = hosted.Queue(shipping.kGus, Fr::kAbandon, Fr::Abandon{id});
	const std::uint64_t collect = hosted.Queue(shipping.kGus, Fr::kCollect, Fr::Collect{id, "Ship3"});
	hosted.world.Step();
	CHECK(hosted.Outcome(shipping.kGus, abandon) == Result::Closed);
	CHECK(hosted.Outcome(shipping.kGus, collect) == Result::Closed);
	const World::Freight defaulted = shipping.FreightOf(id);
	CHECK(defaulted.state == TenderState::Defaulted);
	CHECK(defaulted.closed == close);
	CHECK(
	    shipping.Flows() ==
	    std::map<std::string, std::int64_t>{{"Company1", 400 + 40}, {"Company3", 20}});
	CHECK(shipping.Held(kGlaukos) == origin + 4);
	CHECK(Chartered(hosted.world.Registry(), "Ship3") == 0);
	CHECK(hosted.identities.Find(Kind::TenderAccount, id) == entt::null);
	CHECK(hosted.identities.Find(Kind::BondAccount, id) == entt::null);
}


TEST_CASE("The carrier may abandon its contract at once; the shipper cannot")
{
	Shipping shipping;
	Hosted &hosted = shipping.hosted;
	const std::string id = shipping.Awarded();
	(void)shipping.Flows();
	const std::int64_t shipper = hosted.Balance(Kind::CompanyAccount, "Company1");
	const std::int64_t carrier = hosted.Balance(Kind::CompanyAccount, "Company3");
	CHECK(hosted.Run(shipping.kGil, Fr::kAbandon, Fr::Abandon{id}) == Result::NotAuthorised);
	CHECK(hosted.Run(shipping.kFay, Fr::kAbandon, Fr::Abandon{id}) == Result::NotAuthorised);
	CHECK(hosted.Run(shipping.kGus, Fr::kAbandon, Fr::Abandon{"Freight99"}) == Result::UnknownTarget);
	CHECK(hosted.Run(shipping.kGus, Fr::kAbandon, Fr::Abandon{id}) == Result::Succeeded);
	CHECK(shipping.FreightOf(id).state == TenderState::Defaulted);

	// Nothing delivered: the whole bond, the whole fee and all six totes are the shipper's again.
	CHECK(
	    shipping.Flows() ==
	    std::map<std::string, std::int64_t>{{"Company1", 600 + 60}, {"Company3", 0}});
	CHECK(hosted.Balance(Kind::CompanyAccount, "Company1") == shipper + 600 + 60);
	CHECK(hosted.Balance(Kind::CompanyAccount, "Company3") == carrier);
	CHECK(shipping.Held(kGlaukos) == 12);
	CHECK(
	    MarksOf(hosted, "Company3") ==
	    std::vector<World::Mark>{
	        {World::Conduct::FreightFailed, -40, shipping.FreightOf(id).closed, "Company1"}});
	CHECK(MarksOf(hosted, "Company1").empty());
	CHECK(hosted.Run(shipping.kGus, Fr::kAbandon, Fr::Abandon{id}) == Result::Closed);
	CHECK(hosted.Run(shipping.kFay, Fr::kAbandon, Fr::Abandon{"Freight1"}) == Result::NotAuthorised);
}


TEST_CASE("A post is refused, writing nothing, for what the shipper cannot send")
{
	Shipping shipping;
	Hosted &hosted = shipping.hosted;
	const auto post = [&](const Actor &actor, Fr::Post terms)
	{ return hosted.Run(actor, Fr::kPost, terms); };
	const Fr::Post good{"Company1", "ItemTin", std::string{kGlaukos}, std::string{kFar}, 6, 1'000,
	                    1,          10};
	const auto changed = [&](auto change)
	{
		Fr::Post terms = good;
		change(terms);
		return terms;
	};
	CHECK(
	    post(shipping.kGil, changed([](Fr::Post &p) { p.companyId = "CompanyNowhere"; })) ==
	    Result::UnknownTarget);
	CHECK(post(shipping.kFay, good) == Result::NotAuthorised);
	CHECK(
	    post(shipping.kGil, changed([](Fr::Post &p) { p.originId = "VenueNowhere"; })) ==
	    Result::UnknownTarget);
	CHECK(
	    post(shipping.kGil, changed([](Fr::Post &p) { p.destinationId = p.originId; })) ==
	    Result::WrongVenue);
	CHECK(post(shipping.kGil, changed([](Fr::Post &p) { p.totes = 0; })) == Result::InvalidQuantity);
	CHECK(post(shipping.kGil, changed([](Fr::Post &p) { p.bidDays = 0; })) == Result::InvalidQuantity);
	CHECK(
	    post(shipping.kGil, changed([](Fr::Post &p) { p.deliveryDays = 61; })) ==
	    Result::InvalidQuantity);
	CHECK(post(shipping.kGil, changed([](Fr::Post &p) { p.fee = 0; })) == Result::InvalidPrice);
	CHECK(post(shipping.kGil, changed([](Fr::Post &p) { p.totes = 13; })) == Result::InsufficientStock);
	CHECK(
	    post(shipping.kGil, changed([](Fr::Post &p) { p.itemId = "ItemOats"; })) ==
	    Result::InsufficientStock);
	CHECK(
	    post(shipping.kGil, changed([](Fr::Post &p) { p.fee = Manifest::Core::kMaxCredits; })) ==
	    Result::InsufficientFunds);
	CHECK(hosted.identities.Find(Kind::Freight, "Freight1") == entt::null);
	CHECK(shipping.Held(kGlaukos) == 12);

	// A shipper has at most procurement.maxOpenTenders contracts open at once.
	shipping.Stock().holdings = {{std::string{kGlaukos}, "ItemTin", 100, 0}};
	const auto one = changed(
	    [](Fr::Post &p)
	    {
		    p.totes = 1;
		    p.fee = 1;
	    });
	for (int open = 0; open < 16; ++open)
		REQUIRE(post(shipping.kGil, one) == Result::Succeeded);
	CHECK(post(shipping.kGil, one) == Result::LimitReached);
}


TEST_CASE("A post nobody bids on, or whose bidders cannot bond, closes unawarded and is returned")
{
	Shipping shipping;
	Hosted &hosted = shipping.hosted;
	(void)shipping.Flows();
	std::string idle;
	REQUIRE(shipping.Posts(6, 1'000, &idle) == Result::Succeeded);
	hosted.FastForwardTo(shipping.FreightOf(idle).bidClose + 1);
	CHECK(shipping.FreightOf(idle).state == TenderState::Unawarded);
	CHECK(shipping.FreightOf(idle).award == World::Award::NoBids);
	CHECK(shipping.Flows() == std::map<std::string, std::int64_t>{{"Company1", 0}});
	CHECK(shipping.Held(kGlaukos) == 12);
	CHECK(hosted.identities.Find(Kind::TenderAccount, idle) == entt::null);

	// The lowest bid's company cannot fund its bond, so the next wins, and with only it, none does.
	std::string passed;
	REQUIRE(shipping.Posts(6, 1'000, &passed) == Result::Succeeded);
	hosted.world.Registry()
	    .get<World::Account>(hosted.identities.Find(Kind::CompanyAccount, "Company2"))
	    .balance = 0;
	CHECK(shipping.BidsAt(passed, shipping.kFay, "Company2", 100) == Result::Succeeded);
	CHECK(shipping.BidsAt(passed, shipping.kGus, "Company3", 200) == Result::Succeeded);
	hosted.FastForwardTo(shipping.FreightOf(passed).bidClose + 1);
	CHECK(shipping.FreightOf(passed).award == World::Award::PastUnbonded);
	CHECK(shipping.FreightOf(passed).carrierId == "Company3");
	std::string broke;
	REQUIRE(shipping.Posts(2, 1'000, &broke) == Result::Succeeded);
	CHECK(shipping.BidsAt(broke, shipping.kFay, "Company2", 100) == Result::Succeeded);
	hosted.FastForwardTo(shipping.FreightOf(broke).bidClose + 1);
	CHECK(shipping.FreightOf(broke).state == TenderState::Unawarded);
	CHECK(shipping.FreightOf(broke).award == World::Award::Unbonded);
	CHECK(hosted.identities.Find(Kind::Bid, World::BidId(broke, "Company2")) == entt::null);
}


TEST_CASE("Of equal fees the earlier accepted carries the goods, and a bid replaced is accepted anew")
{
	for (const bool replaced : {false, true})
	{
		CAPTURE(replaced);
		Shipping shipping;
		std::string id;
		REQUIRE(shipping.Posts(6, 1'000, &id) == Result::Succeeded);
		REQUIRE(shipping.BidsAt(id, shipping.kGus, "Company3", 450) == Result::Succeeded);
		REQUIRE(shipping.BidsAt(id, shipping.kFay, "Company2", 450) == Result::Succeeded);
		if (replaced)
			REQUIRE(
			    shipping.hosted.Run(shipping.kGus, Fr::kBid, Fr::Bid{id, "Company3", 450, 1}) ==
			    Result::Succeeded);
		shipping.hosted.FastForwardTo(shipping.FreightOf(id).bidClose + 1);
		CHECK(shipping.FreightOf(id).carrierId == (replaced ? "Company2" : "Company3"));
	}
}


TEST_CASE("A shipper cancels its open post before the bid close, and bids are bounded as a tender's")
{
	Shipping shipping;
	Hosted &hosted = shipping.hosted;
	std::string id;
	REQUIRE(shipping.Posts(6, 1'000, &id) == Result::Succeeded);
	const auto bid =
	    [&](const Actor &actor, const std::string &company, std::int64_t fee, std::uint64_t revision)
	{ return hosted.Run(actor, Fr::kBid, Fr::Bid{id, company, fee, revision}); };
	CHECK(bid(shipping.kFay, "Company2", 1'001, 0) == Result::InvalidPrice);
	CHECK(bid(shipping.kFay, "Company2", 0, 0) == Result::InvalidPrice);
	CHECK(bid(shipping.kGus, "Company2", 500, 0) == Result::NotAuthorised);
	CHECK(bid(shipping.kFay, "CompanyNowhere", 500, 0) == Result::UnknownTarget);
	CHECK(
	    hosted.Run(shipping.kFay, Fr::kBid, Fr::Bid{"Freight99", "Company2", 500, 0}) ==
	    Result::UnknownTarget);
	CHECK(bid(shipping.kFay, "Company2", 500, 0) == Result::Succeeded);
	CHECK(bid(shipping.kFay, "Company2", 400, 0) == Result::StaleRevision);
	CHECK(bid(shipping.kFay, "Company2", 400, 1) == Result::Succeeded);
	CHECK(
	    hosted.Run(shipping.kFay, Fr::kWithdraw, Fr::Withdraw{id, "Company3"}) ==
	    Result::NotAuthorised);
	CHECK(
	    hosted.Run(shipping.kGus, Fr::kWithdraw, Fr::Withdraw{id, "Company3"}) ==
	    Result::UnknownTarget);
	CHECK(
	    hosted.Run(shipping.kFay, Fr::kWithdraw, Fr::Withdraw{"Freight99", "Company2"}) ==
	    Result::UnknownTarget);
	CHECK(bid(shipping.kGus, "Company3", 450, 0) == Result::Succeeded);
	CHECK(hosted.Run(shipping.kFay, Fr::kWithdraw, Fr::Withdraw{id, "Company2"}) == Result::Succeeded);
	CHECK(bid(shipping.kFay, "Company2", 450, 0) == Result::Succeeded);
	(void)shipping.Flows();

	hosted.FastForwardTo(shipping.FreightOf(id).bidClose - 8);
	CHECK(hosted.Run(shipping.kGus, Fr::kCancel, Fr::Cancel{id}) == Result::NotAuthorised);
	CHECK(hosted.Run(shipping.kGil, Fr::kCancel, Fr::Cancel{"Freight99"}) == Result::UnknownTarget);

	// A warehouse the origin has no room in again cannot take the goods back.
	const std::uint64_t held = shipping.Held(kGlaukos);
	shipping.Stock().holdings = {
	    {std::string{kGlaukos}, "ItemTin", Manifest::Core::kMaxWarehouseTotes, 0}};
	CHECK(hosted.Run(shipping.kGil, Fr::kCancel, Fr::Cancel{id}) == Result::CapacityExceeded);
	shipping.Stock().holdings = {{std::string{kGlaukos}, "ItemTin", held, 0}};
	CHECK(hosted.Run(shipping.kGil, Fr::kCancel, Fr::Cancel{id}) == Result::Succeeded);
	CHECK(shipping.FreightOf(id).state == TenderState::Cancelled);
	CHECK(shipping.Held(kGlaukos) == 12);
	CHECK(shipping.Flows() == std::map<std::string, std::int64_t>{{"Company1", 1'000}});
	CHECK(hosted.identities.Find(Kind::Bid, World::BidId(id, "Company3")) == entt::null);
	CHECK(hosted.Run(shipping.kGil, Fr::kCancel, Fr::Cancel{id}) == Result::Closed);
	CHECK(bid(shipping.kFay, "Company2", 450, 0) == Result::Closed);
	CHECK(hosted.Run(shipping.kFay, Fr::kWithdraw, Fr::Withdraw{id, "Company2"}) == Result::Closed);
}


TEST_CASE(
    "A freight contract survives a save on either side of its award, and breaking saves are refused")
{
	Shipping shipping;
	Hosted &hosted = shipping.hosted;
	std::string id;
	REQUIRE(shipping.Posts(6, 1'000, &id) == Result::Succeeded);
	REQUIRE(shipping.BidsAt(id, shipping.kGus, "Company3", 600) == Result::Succeeded);
	const std::vector<std::byte> bidding = hosted.world.Save();
	const World::Freight open = shipping.FreightOf(id);
	hosted.FastForwardTo(open.bidClose + 1);
	REQUIRE(shipping.Collects(id, "Ship3") == Result::Succeeded);
	const std::vector<std::byte> awarded = hosted.world.Save();
	Shipping reopened;
	CHECK_NOTHROW(reopened.hosted.world.Load(bidding));
	CHECK(reopened.FreightOf(id) == open);
	Shipping loaded;
	CHECK_NOTHROW(loaded.hosted.world.Load(awarded));
	CHECK(Chartered(loaded.hosted.world.Registry(), "Ship3") == 6);
	hosted.world.Step();
	loaded.hosted.world.Step();
	CHECK(loaded.hosted.world.StateHash() == hosted.world.StateHash());

	const auto refused = [&](auto change)
	{
		Shipping broken;
		broken.hosted.world.Load(awarded);
		change(broken);
		CHECK_THROWS_AS(
		    hosted.world.Load(broken.hosted.world.Save()), Jettison::Serialise::FormatError);
	};
	const auto freight = [&](Shipping &broken) -> World::Freight &
	{
		return broken.hosted.world.Registry().get<World::Freight>(
		    broken.hosted.identities.Find(Kind::Freight, id));
	};
	refused([&](Shipping &broken) { freight(broken).delivered = 7; });
	refused([&](Shipping &broken) { freight(broken).collected = 7; });
	refused([&](Shipping &broken) { freight(broken).shipId = "Ship1"; });
	refused([&](Shipping &broken) { freight(broken).shipId.clear(); });
	refused([&](Shipping &broken) { freight(broken).destinationId = freight(broken).originId; });
	refused([&](Shipping &broken) { freight(broken).carrierId = "CompanyNowhere"; });
	refused(
	    [&](Shipping &broken)
	    {
		    broken.hosted.world.Registry()
		        .get<World::Account>(broken.hosted.identities.Find(Kind::BondAccount, id))
		        .balance = 1;
	    });
}
