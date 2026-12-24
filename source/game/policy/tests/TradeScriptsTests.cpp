#include "Hosted.h"
#include "TestHelpers.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include <jettison/core/File.h>
#include <jettison/host/Session.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/test/Scratch.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/company/Company.h>
#include <manifest/host/Start.h>
#include <manifest/policy/Policy.h>
#include <manifest/policy/TradeScripts.h>
#include <manifest/world/World.h>

using namespace Manifest::Policy;
using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Result;
using Manifest::World::Kind;
namespace Host = Manifest::Host;
namespace World = Manifest::World;

namespace
{
const Actor kHost{ActorKind::Administrator, "Host"};
const Actor kAda{ActorKind::Principal, "Ada"};

// tests/scripts/ranks.c's exports, each a policy script of its own name.
constexpr std::array<std::string_view, 14> kRanks{"richest", "poorest",  "even",    "none", "bounded",
                                                  "half",    "trap",     "endless", "nan",  "infinite",
                                                  "over",    "negative", "prying",  "picky"};


// A mod of the suite's scripts, its ships on policies with no pauses, so each choice is seen at once.
class Ranks : public Jettison::Test::Scratch
{
  public:
	Ranks() : Scratch{Manifest::Test::ScratchName("ranks")}
	{
		Put("mod.yaml", "version: 1\nname: Ranks\nrelease: 0.0.1\nrequires: [manifest]\n");
		Put("defs/tuning/balance.patch.yaml",
		    "version: 1\nautopilot:\n  players: {dockedHours: 0, choosingHours: 0, biddingHours: 0}\n");
		for (const std::string_view name : kRanks)
			Put(std::format("defs/policy-scripts/{}.yaml", name),
			    std::format(
			        "version: 1\nmodule: scripts/ranks.wasm\ninputs:\n"
			        "  - {{input: manifest.trade.score, function: {}}}\n",
			        name));
		std::filesystem::create_directories(Path("scripts"));
		std::filesystem::copy_file(MANIFEST_POLICY_RANKS, Path("scripts/ranks.wasm"));
	}
};


Host::Options Sources(const Ranks &ranks)
{
	return {MANIFEST_MOD_DIRECTORY, {MANIFEST_STEADY_DIRECTORY, ranks.Directory()}, "trading"};
}


// The trading world with both mods over it, as a server starts it, and Ada's company.
struct Hosted
{
	explicit Hosted(const Ranks &ranks) : pSession{Host::Start(Sources(ranks))}
	{
		REQUIRE(
		    Run(kHost, Manifest::Company::kProvision, Manifest::Company::kVersion,
		        Manifest::Company::Provision{"Ada", "Ada", "Ada Co", "Kestrel"}) == Result::Succeeded);
	}


	template <typename T>
	Result Run(const Actor &actor, std::string_view command, std::uint32_t version, const T &payload)
	{
		return Manifest::Test::RunNext(world, services.requests, actor, command, version, payload);
	}


	Result SetScript(const std::string &script, std::int64_t target = 0)
	{
		return Run(
		    kAda, kSet, kVersion,
		    Set{.shipId = "Ship1", .enabled = true, .targetProfit = target, .script = script});
	}


	const World::Job &Job() const
	{
		return world.Registry().get<const World::Job>(services.identities.Require(Kind::Ship, "Ship1"));
	}

	std::unique_ptr<Jettison::Host::Session> pSession;
	Jettison::Sim::SimWorld &world{pSession->World()};
	const Host::Services services{Host::HostedServices(*pSession)};
};


using Trade = std::tuple<std::string, std::string, std::string, std::int64_t>;


Trade TradeOf(const World::Job &job)
{
	return {job.itemId, job.sourceId, job.destinationId, job.estimate};
}


// What Ada's ship chooses by the script, its policy set after that many steps more.
Trade ChosenBy(const Ranks &ranks, const std::string &script, int steps = 0, std::int64_t target = 0)
{
	Hosted hosted{ranks};
	for (int step = 0; step < steps; ++step)
		hosted.world.Step();
	REQUIRE(hosted.SetScript(script, target) == Result::Succeeded);
	CAPTURE(script);
	REQUIRE(hosted.Job().blockage == World::Blockage::None);
	REQUIRE_FALSE(hosted.Job().itemId.empty());
	return TradeOf(hosted.Job());
}
} // namespace


TEST_CASE("A policy's script picks its trade, of those above its target, and ties go one way")
{
	const Ranks ranks;
	const Trade richest = ChosenBy(ranks, "richest");
	const Trade poorest = ChosenBy(ranks, "poorest");
	CHECK(richest != poorest);
	(void)ChosenBy(ranks, "steady");
	(void)ChosenBy(ranks, "bounded");

	// A target the poorest does not reach leaves it out, whatever a script would score it.
	const std::int64_t target = std::get<3>(poorest);
	CHECK(target > 0);
	CHECK(std::get<3>(ChosenBy(ranks, "poorest", 0, target)) > target);

	// Every trade scored the same, the one that makes the most an hour, whenever it is asked: with no
	// script the step draws among them.
	for (int steps = 0; steps < 4; ++steps)
		CHECK(ChosenBy(ranks, "even", steps) == ChosenBy(ranks, "richest", steps));

	// One that fails on all but one trade is still answered on that one.
	CHECK(ChosenBy(ranks, "picky") == richest);
}


TEST_CASE("A script that fails chooses nothing, its owner is told, and without it the ship trades")
{
	const Ranks ranks;
	Hosted hosted{ranks};
	const auto balance = [&hosted]
	{
		return hosted.world.Registry()
		    .get<const World::Account>(
		        hosted.services.identities.Require(Kind::CompanyAccount, "Company1"))
		    .balance;
	};
	const std::int64_t before = balance();
	const auto reasonOf = [&hosted](const std::string &script)
	{
		CAPTURE(script);
		REQUIRE(hosted.SetScript(script) == Result::Succeeded);
		Host::ForwardTo(hosted.world, hosted.Job().retry + 1);
		CHECK(hosted.Job().phase == World::Phase::Blocked);
		CHECK(hosted.Job().retry > hosted.world.Clock().Step());
		return hosted.Job().blockage;
	};
	for (const std::string script :
	     {"trap", "endless", "nan", "infinite", "over", "negative", "prying"})
		CHECK(reasonOf(script) == World::Blockage::ScriptFailed);

	// One that wants none of them has not failed.
	CHECK(reasonOf("none") == World::Blockage::NoTrade);
	CHECK(balance() == before);

	REQUIRE(hosted.SetScript({}) == Result::Succeeded);
	Host::ForwardTo(hosted.world, hosted.Job().retry + 1);
	CHECK(hosted.Job().blockage == World::Blockage::None);
	CHECK_FALSE(hosted.Job().itemId.empty());
}


TEST_CASE("A policy names a script the content has, and leaves none when set without one")
{
	const Ranks ranks;
	Hosted hosted{ranks};
	const auto script = [&hosted]
	{
		return hosted.world.Registry()
		    .get<const World::Policy>(hosted.services.identities.Require(Kind::Ship, "Ship1"))
		    .script;
	};
	REQUIRE(hosted.SetScript("steady") == Result::Succeeded);
	CHECK(script() == "steady");
	CHECK(hosted.SetScript("unheard-of") == Result::UnknownTarget);
	CHECK(script() == "steady");
	REQUIRE(hosted.SetScript({}) == Result::Succeeded);
	CHECK(script().empty());
}


TEST_CASE("A world with scripts keeps to one history on any number of workers and over a save")
{
	const Ranks ranks;
	constexpr std::uint64_t kEvery = 10 * 60 * 60;
	constexpr int kTimes = 36;
	const auto run = [&ranks](std::optional<std::size_t> workers)
	{
		Hosted hosted{ranks};
		if (workers)
		{
			hosted.world.SetWorkerThreads(*workers);
			hosted.world.SetParallelSystems(true);
		}
		REQUIRE(hosted.SetScript("steady") == Result::Succeeded);
		std::vector<std::uint64_t> hashes;
		std::set<Trade> chosen;
		for (int time = 0; time < kTimes; ++time)
		{
			Host::ForwardTo(hosted.world, hosted.world.Clock().Step() + kEvery);
			chosen.insert(TradeOf(hosted.Job()));
			hashes.push_back(hosted.world.StateHash());
		}
		CHECK(chosen.size() > 2);
		return hashes;
	};
	const std::vector<std::uint64_t> inOrder = run(std::nullopt);
	for (const std::size_t workers : {std::size_t{1}, std::size_t{3}, std::size_t{7}})
	{
		CAPTURE(workers);
		CHECK(run(workers) == inOrder);
	}

	// Saved between two rankings, a script failing and asked again each minute, then another chosen.
	Hosted hosted{ranks};
	REQUIRE(hosted.SetScript("trap") == Result::Succeeded);
	const std::vector<std::byte> save = hosted.world.Save();
	Hosted loaded{ranks};
	loaded.world.Load(save);
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
	for (Hosted *pEach : {&hosted, &loaded})
	{
		REQUIRE(pEach->Job().blockage == World::Blockage::ScriptFailed);
		Host::ForwardTo(pEach->world, pEach->Job().retry + 1);
		REQUIRE(pEach->Job().blockage == World::Blockage::ScriptFailed);
		REQUIRE(pEach->SetScript("steady") == Result::Succeeded);
		Host::ForwardTo(pEach->world, pEach->Job().retry + 1);
		REQUIRE(pEach->Job().blockage == World::Blockage::None);
	}
	CHECK(TradeOf(loaded.Job()) == TradeOf(hosted.Job()));
	CHECK(loaded.world.StateHash() == hosted.world.StateHash());
}


TEST_CASE("A score is whole, from 0 to 10,000, and anything else is a failure")
{
	const Ranks ranks;
	Jettison::Vfs::FileSystem files;
	files.AddMount({"ranks", ranks.Directory()});
	const Manifest::Content::PolicyScripts scripts = Manifest::Content::ReadPolicyScripts(files);
	CHECK(scripts.size() == kRanks.size());
	TradeScripts trades{files, scripts};
	CHECK(trades.Score("richest", {.rate = 1'234}) == 1'234u);
	CHECK(trades.Score("half", {.rate = 1'234}) == 1'234u);
	CHECK(trades.Score("none", {}) == 0u);
	CHECK(trades.Score("bounded", {}) == kFullScore);
	for (const std::string script :
	     {"trap", "endless", "nan", "infinite", "over", "negative", "prying", "unheard-of"})
		for (int time = 0; time < 2; ++time)
		{
			CAPTURE(script);
			CHECK_FALSE(trades.Score(script, {.rate = 1}));
		}
	CHECK_FALSE(trades.Score("half", {.rate = kFullScore}));
	CHECK(trades.Score("richest", {.rate = 1}) == 1u);
}


TEST_CASE("Content whose policy script does not load is refused, naming it")
{
	const auto refused = [](std::string_view path, std::string_view text, std::string_view expected)
	{
		const Ranks ranks;
		ranks.Put(std::string{path}, text);
		for (const bool started : {false, true})
			try
			{
				if (started)
					(void)Host::Start(Sources(ranks));
				else
					(void)Host::Validate(Sources(ranks));
				FAIL_CHECK("it was not refused: ", expected);
			}
			catch (const Jettison::Host::StartupError &error)
			{
				MANIFEST_CHECK_CONTAINS(std::string{error.what()}, expected);
			}
	};
	const auto even = [&refused](std::string_view rest, std::string_view expected)
	{ refused("defs/policy-scripts/even.yaml", std::format("version: 1\n{}\n", rest), expected); };
	refused("scripts/ranks.wasm", "no module", "Script 'bounded'");
	even(
	    "module: scripts/ranks.wasm\ninputs: [{input: manifest.trade.score, function: missing}]",
	    "Script 'even'");
	even(
	    "module: scripts/ranks.wasm\nfuel: 100001\n"
	    "inputs: [{input: manifest.trade.score, function: even}]",
	    "its fuel of 100001");
	even(
	    "module: scripts/ranks.wasm\ninputs: [{input: manifest.trade.price, function: even}]",
	    "defs/policy-scripts/even.yaml: a policy script answers the input manifest.trade.score");
	even(
	    "module: scripts/gone.wasm\ninputs: [{input: manifest.trade.score, function: even}]",
	    "defs/policy-scripts/even.yaml: there is no module 'scripts/gone.wasm'");
}


TEST_CASE("A script's module is the content's: changed, a world of the old one is refused by its name")
{
	const Ranks ranks;
	const std::vector<std::byte> was = Host::Validate(Sources(ranks)).identity.manifest;
	CHECK(Host::Validate(Sources(ranks)).identity.manifest == was);

	// The same functions in a module four bytes longer: an empty custom section named "x".
	std::string module = Jettison::Core::ReadTextFile(ranks.Path("scripts/ranks.wasm"));
	module += std::string_view{"\0\2\1x", 4};
	ranks.Put("scripts/ranks.wasm", module);
	const std::vector<std::byte> changed = Host::Validate(Sources(ranks)).identity.manifest;
	CHECK(changed != was);
	CHECK(Manifest::Content::FirstDifference(was, changed) == "Manifest.PolicyScript bounded");
}
