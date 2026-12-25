#include "TestHelpers.h"

#include <manifest/host/ActivityLog.h>
#include <manifest/host/Locations.h>
#include <manifest/host/Start.h>
#include <manifest/host/WorldDirectory.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/core/File.h>
#include <jettison/host/Package.h>
#include <jettison/host/Session.h>
#include <jettison/host/WorldContent.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/trade/Trade.h>
#include <manifest/world/State.h>

using Jettison::Host::Phase;
using Jettison::Host::StartupError;

namespace
{
// A copy of the staged content, directory and pack, that a case may damage.
class Content
{
  public:
	Content()
	{
		std::filesystem::copy(
		    MANIFEST_MOD_DIRECTORY, Directory(), std::filesystem::copy_options::recursive);
		std::filesystem::copy_file(MANIFEST_MOD_PACK, Pack());
	}


	std::filesystem::path Directory() const
	{
		return m_scratch.Path("manifest");
	}


	std::filesystem::path Pack() const
	{
		return m_scratch.Path("manifest.pack");
	}


	void Put(const std::string &path, const std::string &text) const
	{
		std::ofstream{Directory() / path, std::ios::binary | std::ios::trunc} << text;
	}


	void Remove(const std::string &path) const
	{
		std::filesystem::remove(Directory() / path);
	}


	std::vector<char> PackBytes() const
	{
		std::ifstream in{Pack(), std::ios::binary};
		return {std::istreambuf_iterator<char>{in}, {}};
	}


	void PutPack(const std::vector<char> &bytes) const
	{
		std::ofstream{Pack(), std::ios::binary | std::ios::trunc}.write(
		    bytes.data(), static_cast<std::streamsize>(bytes.size()));
	}

  private:
	Jettison::Test::Scratch m_scratch{Manifest::Test::ScratchName("host")};
};


template <typename T> T ReadAt(const std::vector<char> &bytes, std::size_t at)
{
	T value{};
	std::memcpy(&value, bytes.data() + at, sizeof value);
	return value;
}


// Where a file's stored bytes are in a pack, from its index (vfs/Pack.h has the layout).
struct Stored
{
	std::uint8_t method{};
	std::uint64_t offset{};
	std::uint64_t size{};
};


Stored FindStored(const std::vector<char> &pack, std::string_view path)
{
	const auto count = ReadAt<std::uint32_t>(pack, 12);
	auto at = static_cast<std::size_t>(ReadAt<std::uint64_t>(pack, 16));
	for (std::uint32_t file = 0; file < count; ++file)
	{
		const auto length = ReadAt<std::uint32_t>(pack, at);
		const std::string_view name{pack.data() + at + 4, length};
		at += 4 + length;
		const Stored stored{
		    ReadAt<std::uint8_t>(pack, at), ReadAt<std::uint64_t>(pack, at + 1),
		    ReadAt<std::uint64_t>(pack, at + 9)};
		if (name == path)
			return stored;
		at += 25;
	}
	FAIL("the pack has no ", path);
	return {};
}


Manifest::Host::Options OptionsFor(
    const std::filesystem::path &content, std::vector<std::filesystem::path> overlays = {})
{
	return {content, std::move(overlays), "trading"};
}


// The host and the validator each fail in the phase, at the source, with the same report.
void CheckFails(
    const Manifest::Host::Options &options, Phase phase, const std::filesystem::path &source,
    std::string_view cause)
{
	std::string started;
	try
	{
		(void)Manifest::Host::Start(options);
		FAIL("started from ", options.content);
	}
	catch (const StartupError &error)
	{
		CHECK(error.FailedPhase() == phase);
		CHECK(error.Source() == source);
		MANIFEST_CHECK_CONTAINS(error.what(), cause);
		started = error.what();
	}
	try
	{
		(void)Manifest::Host::Validate(options);
		FAIL("validated ", options.content);
	}
	catch (const StartupError &error)
	{
		CHECK(error.FailedPhase() == phase);
		CHECK(error.Source() == source);
		CHECK(error.what() == started);
	}
}


void CheckFails(const std::filesystem::path &content, Phase phase, std::string_view cause)
{
	CheckFails(OptionsFor(content), phase, content, cause);
}


void CheckFailsDescribed(const std::string &description, Phase phase, std::string_view cause)
{
	const Content content;
	content.Put("mod.yaml", description);
	CheckFails(content.Directory(), phase, cause);
}
} // namespace


TEST_CASE("The staged directory and pack both start Manifest with the scenario's world, and shut down")
{
	for (const std::filesystem::path content : {MANIFEST_MOD_DIRECTORY, MANIFEST_MOD_PACK})
	{
		CAPTURE(content);
		const auto session = Manifest::Host::Start(OptionsFor(content));
		REQUIRE(session->Running());
		REQUIRE(session->Packages().size() == 1);
		REQUIRE(session->Packages().front().description);
		CHECK(session->Packages().front().description->name == "Manifest");
		const entt::registry &registry = session->World().Registry();
		CHECK(registry.view<const Manifest::World::Region>().size() == 10);

		// Each region's three, and each venue's broker's and its own, the yards among them.
		CHECK(registry.view<const Manifest::World::Account>().size() == 55);
		CHECK(registry.view<const Manifest::World::Broker>().size() == 12);
		session->Shutdown();
		CHECK_FALSE(session->Running());
		session->Shutdown();
	}
}


// A row added to the inventory (docs/world.md, "The state inventory") with the mechanic that adds
// authoritative state, and its name here.
TEST_CASE("A hosted world saves what the state inventory names, in its order, and nothing else")
{
	const auto session = Manifest::Host::Start(OptionsFor(MANIFEST_MOD_DIRECTORY));
	const Jettison::Sim::SimWorld &world = session->World();
	CHECK(
	    world.ComponentNames() ==
	    std::vector<std::string>{
	        "Manifest.World.Identity", "Manifest.World.Principal", "Manifest.World.Company",
	        "Manifest.World.Organisation", "Manifest.World.Region", "Manifest.World.Account",
	        "Manifest.World.Ship", "Manifest.World.Journey", "Manifest.World.Licences",
	        "Manifest.World.Claims", "Manifest.World.Debts", "Manifest.World.Fines",
	        "Manifest.World.Stock", "Manifest.World.Cargo", "Manifest.World.LifeSupport",
	        "Manifest.World.Fuel", "Manifest.World.Refuel", "Manifest.World.Insurance",
	        "Manifest.World.Systems", "Manifest.World.Broker", "Manifest.World.Order",
	        "Manifest.World.Production", "Manifest.World.Pantry", "Manifest.World.Sales",
	        "Manifest.World.Reports", "Manifest.World.BoughtReports", "Manifest.World.Fees",
	        "Manifest.World.Arrears", "Manifest.World.Policy", "Manifest.World.Development",
	        "Manifest.World.Job", "Manifest.World.Pricing", "Manifest.World.Paid",
	        "Manifest.World.Knowledge", "Manifest.World.Facilities", "Manifest.World.Grid",
	        "Manifest.World.Compute", "Manifest.World.Project", "Manifest.World.Tender",
	        "Manifest.World.Bid", "Manifest.World.GateFare", "Manifest.World.HelmLease",
	        "Manifest.World.Damage", "Manifest.World.Booking", "Manifest.World.Terms",
	        "Manifest.World.Construction", "Manifest.World.RunningClock", "Manifest.World.Deposits",
	        "Manifest.World.Concession", "Manifest.World.Extraction", "Manifest.World.Colony",
	        "Manifest.World.Puppet", "Manifest.World.Acquired", "Manifest.World.Lobbied",
	        "Manifest.World.Expedition", "Manifest.World.Operation", "Manifest.World.Freight",
	        "Manifest.World.Warrant", "Manifest.World.Forward", "Manifest.World.Auction",
	        "Manifest.World.Loan", "Manifest.World.Borrowing", "Manifest.World.SocialScore",
	        "Manifest.World.Bans", "Manifest.World.StandingRoute", "Manifest.World.Scouted",
	        "Manifest.World.Parties", "Manifest.World.Haulage",
	        // What Travel::Register attaches: a ship in space.
	        "Sim.Transform", "Sim.InFrame", "Sim.ControlledBy", "Sim.Helm", "Physics.Body",
	        "Physics.Velocity", "Physics.OnRails", "Physics.LocalFrame", "Physics.Handling",
	        "Physics.FlightControls", "Physics.Parts", "Ai.Steered", "Ai.Destination", "Dock.Vehicle",
	        "Dock.Platform", "Dock.Berth", "Dock.Docking", "Dock.LetGo", "Space.OnLane", "Transit.Link",
	        "Space.CruiseDrive", "Space.Cruising", "Space.CameOut", "Space.Gate", "Space.Transit",
	        "Physics.RunTimeFrame", "Space.GateSites", "Space.GeneratedSystem"});
	CHECK(
	    world.ServiceNames() ==
	    std::vector<std::string>{"Manifest.Identities", "Manifest.Requests", "physics", "parts"});
}


// As Jettison's shell starts it for the graphical client: its own session, the engine's assets first,
// and the package mounted as the shell mounts a game's content.
TEST_CASE("Manifest's game starts over the engine's assets, and its services are reached through it")
{
	const Content content;
	const std::filesystem::path engine = content.Directory().parent_path() / "engine";
	std::filesystem::create_directory(engine);
	std::unique_ptr<Jettison::Host::Game> game = Manifest::Host::MakeGame("trading");
	Jettison::Host::Game &held = *game;
	CHECK_THROWS_AS((void)Manifest::Host::HostedServices(held), std::logic_error);
	Jettison::Host::Session session{
	    {{{"engine", engine}, {"base", content.Directory()}}, 1.0 / 60.0, 0}, std::move(game)};
	const Manifest::Host::Services services = Manifest::Host::HostedServices(held);
	CHECK(&services.requests == &Manifest::Host::HostedServices(session).requests);
	CHECK(services.requests.NextSequence({Manifest::Command::ActorKind::Principal, "Ada"}) == 1);

	try
	{
		Jettison::Host::Session alone{
		    {{{"engine", engine}}, 1.0 / 60.0, 0}, Manifest::Host::MakeGame("trading")};
		FAIL("started with no content");
	}
	catch (const StartupError &error)
	{
		CHECK(error.FailedPhase() == Phase::Content);
		MANIFEST_CHECK_CONTAINS(error.what(), "no content over the engine's assets");
	}
}


TEST_CASE("A session starts after one that failed, and beside another")
{
	CheckFails("/nonexistent/manifest.pack", Phase::Mount, "");
	const auto first = Manifest::Host::Start(OptionsFor(MANIFEST_MOD_DIRECTORY));
	const auto second = Manifest::Host::Start(OptionsFor(MANIFEST_MOD_PACK));
	CHECK(first->Running());
	CHECK(second->Running());
}


TEST_CASE("A source that is not there, or a pack whose index is damaged, fails to mount")
{
	CheckFails("/nonexistent/manifest", Phase::Mount, "");

	const Content content;
	std::vector<char> pack = content.PackBytes();
	const std::uint64_t past = pack.size();
	std::memcpy(pack.data() + 16, &past, sizeof past);
	content.PutPack(pack);
	CheckFails(content.Pack(), Phase::Mount, "");
}


TEST_CASE("A damaged required file in the pack fails start-up as it is read")
{
	const Content content;
	std::vector<char> pack = content.PackBytes();
	const Stored stored = FindStored(pack, "defs/game-modes/manifest.yaml");

	// A stored file has no checksum; a compressed one has its frame's.
	REQUIRE(stored.method == 1);
	pack[stored.offset + stored.size / 2] ^= 0x5a;
	content.PutPack(pack);
	CheckFails(content.Pack(), Phase::Content, "");
}


TEST_CASE("A description that does not read, or is of another format version, fails")
{
	CheckFailsDescribed("version: 1\nname: [Manifest\n", Phase::Content, "");
	CheckFailsDescribed(
	    "version: 2\nname: Manifest\nrelease: 0.0.1\nengine: 0.1.0\n", Phase::Content, "version");
}


TEST_CASE("Manifest's description must name it and give its release and engine requirement")
{
	{
		const Content content;
		content.Remove("mod.yaml");
		CheckFails(content.Directory(), Phase::Content, "it has no mod.yaml");
	}
	CheckFailsDescribed("version: 1\nrelease: 0.0.1\nengine: 0.1.0\n", Phase::Content, "gives no name");
	CheckFailsDescribed(
	    "version: 1\nname: ''\nrelease: 0.0.1\nengine: 0.1.0\n", Phase::Content, "gives no name");
	CheckFailsDescribed(
	    "version: 1\nname: Elsewhere\nrelease: 0.0.1\nengine: 0.1.0\n", Phase::Content,
	    "the package 'Elsewhere', not Manifest");
	CheckFailsDescribed(
	    "version: 1\nname: Manifest\nengine: 0.1.0\n", Phase::Content, "gives no release");
	CheckFailsDescribed(
	    "version: 1\nname: Manifest\nrelease: 0.0.1\n", Phase::Content, "gives no engine requirement");
}


TEST_CASE("A newer engine requirement, or a required package not given, fails")
{
	CheckFailsDescribed(
	    "version: 1\nname: Manifest\nrelease: 0.0.1\nengine: 99.0.0\n", Phase::Content,
	    "requires engine 99.0.0");
	CheckFailsDescribed(
	    "version: 1\nname: Manifest\nrelease: 0.0.1\nengine: 0.1.0\nrequires: [base]\n", Phase::Content,
	    "requires the package 'base'");
}


TEST_CASE("Content that is missing, cannot be read or breaks a rule fails")
{
	{
		const Content content;
		content.Remove("defs/game-modes/manifest.yaml");

		// The scenarios name it first.
		CheckFails(content.Directory(), Phase::Content, "gameMode 'manifest' names no game mode");
	}
	{
		const Content content;
		content.Put("defs/ages/age-stone.patch.yaml", "version: 1\ndisplayName: ''\n");
		CheckFails(
		    content.Directory(), Phase::Content,
		    "defs/ages/age-stone.yaml: Manifest.Age 'AgeStone': displayName is "
		    "required (from manifest, manifest (patch))");
	}

	const Content content;
	const std::filesystem::path file = content.Directory() / "defs/game-modes/manifest.yaml";
	std::filesystem::permissions(file, std::filesystem::perms::none);

	// Root reads it anyway, as a CI container may run the suite.
	if (std::ifstream{file}.is_open())
		MESSAGE("running as a user that reads a file without permissions; not checked");
	else
		CheckFails(content.Directory(), Phase::Content, "manifest.yaml");
}


TEST_CASE("The options are read the same way for the host and the validator")
{
	using Manifest::Host::ParseOptions;
	const auto parse = [](std::vector<std::string_view> arguments, std::vector<std::string_view> &rest)
	{ return ParseOptions(arguments, rest); };

	std::vector<std::string_view> rest;
	const auto options = parse(
	    {"--overlay", "a", "--content", "base", "--check-startup", "--scenario", "trading", "--overlay",
	     "b"},
	    rest);
	REQUIRE(options);
	CHECK(options->content == "base");
	CHECK(options->overlays == std::vector<std::filesystem::path>{"a", "b"});
	CHECK(options->scenario == "trading");
	CHECK(rest == std::vector<std::string_view>{"--check-startup"});

	// With no content named, the pack beside the executable.
	std::vector<std::string_view> none;
	const auto beside = parse({"--scenario", "trading"}, none);
	REQUIRE(beside);
	CHECK(beside->content == Manifest::Host::DefaultContent());
	CHECK(none.empty());

	for (const std::vector<std::string_view> &refused : std::vector<std::vector<std::string_view>>{
	         {},
	         {"--content", "base"},
	         {"--content", "base", "--scenario", "trading", "--content", "again"},
	         {"--content", "base", "--scenario", "trading", "--scenario", "again"},
	         {"--content", "base", "--scenario", "trading", "--overlay"},
	         {"--scenario", "trading", "--content"}})
	{
		CAPTURE(refused.size());
		std::vector<std::string_view> ignored;
		CHECK_FALSE(parse(refused, ignored));
	}
}


TEST_CASE("A default place's directories are made private, and one already there is left as it is")
{
	using std::filesystem::perms;
	const Jettison::Test::Scratch scratch{"host-private"};
	const std::filesystem::path &root = scratch.Directory();
	constexpr perms kShared = perms::owner_all | perms::group_read | perms::group_exec;
	std::filesystem::permissions(root, kShared);
	const auto mode = [](const std::filesystem::path &path)
	{ return std::filesystem::status(path).permissions() & perms::mask; };

	Manifest::Host::MakePrivateDirectories(root / "share" / "manifest");
	Manifest::Host::MakePrivateDirectories(root / "share" / "manifest");
	CHECK(mode(root) == kShared);
	CHECK(mode(root / "share") == perms::owner_all);
	CHECK(mode(root / "share" / "manifest") == perms::owner_all);

	// A path through a directory it makes and back out names one already there, which stays shared.
	Manifest::Host::MakePrivateDirectories(root / "new" / ".." / "made");
	CHECK(mode(root) == kShared);
	CHECK(mode(root / "new") == perms::owner_all);
	CHECK(mode(root / "made") == perms::owner_all);

	// Through a symlink and back out, what is made is under the link's target's parent, and private.
	std::filesystem::create_directories(root / "actual" / "sub");
	std::filesystem::permissions(root / "actual", kShared);
	std::filesystem::create_directory_symlink(root / "actual" / "sub", root / "link");
	Manifest::Host::MakePrivateDirectories(root / "link" / ".." / "manifest");
	CHECK(mode(root / "actual") == kShared);
	CHECK(mode(root / "actual" / "manifest") == perms::owner_all);
	CHECK_FALSE(std::filesystem::exists(root / "manifest"));

	// A world's directory is made so too.
	(void)Manifest::Host::OpenWorldDirectory(root / "fresh" / "..");
	CHECK(mode(root) == kShared);
}


TEST_CASE("The validator loads what the host loads, the scenario selected in its identity")
{
	for (const std::filesystem::path content : {MANIFEST_MOD_DIRECTORY, MANIFEST_MOD_PACK})
	{
		CAPTURE(content);
		const Manifest::Content::ContentSet validated = Manifest::Host::Validate(OptionsFor(content));
		CHECK(validated.scenario == "trading");
		const auto session = Manifest::Host::Start(OptionsFor(content));
		CHECK(
		    validated.identity.manifest ==
		    Manifest::Content::BuildContentIdentity(session->Definitions(), "trading").manifest);
	}

	Manifest::Host::Options governance = OptionsFor(MANIFEST_MOD_DIRECTORY);
	governance.scenario = "governance";
	CHECK(
	    Manifest::Host::Validate(governance).identity.manifest !=
	    Manifest::Host::Validate(OptionsFor(MANIFEST_MOD_DIRECTORY)).identity.manifest);

	governance.scenario = "elsewhere";
	CheckFails(governance, Phase::Content, MANIFEST_MOD_DIRECTORY, "there is no scenario 'elsewhere'");
}


// Manifest's world is under the engine's world directories: what a client's content check covers, and
// what a dedicated server's pack keeps, its presentation left out.
TEST_CASE("Manifest's package is world content, which the server's pack keeps alone")
{
	const auto session = Manifest::Host::Start(OptionsFor(MANIFEST_MOD_DIRECTORY));
	const Jettison::Host::WorldContent world = Jettison::Host::DescribeWorldContent(session->Files());
	REQUIRE(world.packages.size() == 1);
	CHECK(world.packages.front().mount == "manifest");
	CHECK(world.packages.front().release == "0.0.1");
	CHECK(Manifest::Host::DescribeContent(OptionsFor(MANIFEST_MOD_DIRECTORY)) == world);

	const Content content;
	const std::filesystem::path server = content.Directory().parent_path() / "server.pack";
	(void)Jettison::Host::WriteServerPack(MANIFEST_MOD_DIRECTORY, server);
	Jettison::Vfs::FileSystem packed;
	packed.AddMount({"manifest", server});
	Jettison::Vfs::FileSystem staged;
	staged.AddMount({"manifest", MANIFEST_MOD_DIRECTORY});
	CHECK(packed.Enumerate("defs") == staged.Enumerate("defs"));
	CHECK(packed.Enumerate("defs/scenarios") == staged.Enumerate("defs/scenarios"));
	CHECK(packed.Exists("mod.yaml"));
	CHECK(packed.Enumerate("ui").empty());
	CHECK(packed.Enumerate("scene").empty());
	CHECK(Jettison::Host::DescribeWorldContent(packed) == world);
	CHECK(Manifest::Host::Start(OptionsFor(server))->Running());
}


// The graphical client's check is of the files its session runs on, not of a pack on the disk since.
TEST_CASE("A hosted game describes its session's own files, though its pack be replaced since")
{
	const Content content;
	const auto session = Manifest::Host::Start(OptionsFor(content.Pack()));
	const Jettison::Host::WorldContent started = Manifest::Host::HostedContent(session->GetGame());
	CHECK(started == Jettison::Host::DescribeWorldContent(session->Files()));
	REQUIRE(started.packages.size() == 1);
	CHECK(started.packages.front().release == "0.0.1");

	std::string description;
	{
		std::ifstream in{content.Directory() / "mod.yaml"};
		description.assign(std::istreambuf_iterator<char>{in}, {});
	}
	const auto release = description.find("release: 0.0.1");
	REQUIRE(release != std::string::npos);
	content.Put("mod.yaml", description.replace(release, 14, "release: 0.0.2"));
	const std::filesystem::path replacement = content.Pack().parent_path() / "replacement.pack";
	(void)Jettison::Host::WriteServerPack(content.Directory(), replacement);
	std::filesystem::rename(replacement, content.Pack());

	CHECK(
	    Manifest::Host::DescribeContent(OptionsFor(content.Pack())).packages.front().release ==
	    "0.0.2");
	CHECK(Manifest::Host::HostedContent(session->GetGame()) == started);
	CHECK_THROWS_AS(
	    Manifest::Host::HostedContent(*Manifest::Host::MakeGame("trading")), std::logic_error);
}


TEST_CASE(
    "The validator holds the market's cadence to the host's steps as the world's registration does")
{
	// A far report delay that is not a whole number of report delays: the world refuses it.
	const Jettison::Test::Scratch cadence{Manifest::Test::ScratchName("host")};
	cadence.Put(
	    "defs/tuning/balance.patch.yaml", "version: 1\nmarket: {farReportDelaySeconds: 1500}\n");
	const Manifest::Host::Options options = OptionsFor(MANIFEST_MOD_DIRECTORY, {cadence.Directory()});
	CheckFails(
	    options, Phase::World, {},
	    "market.farReportDelaySeconds, 1500, is not a whole number of market.reportDelaySeconds, 600");

	// Reports twice as often make it one.
	cadence.Put(
	    "defs/tuning/balance.patch.yaml",
	    "version: 1\nmarket: {farReportDelaySeconds: 1500, reportDelaySeconds: 300}\n");
	CHECK_NOTHROW((void)Manifest::Host::Validate(options));
	CHECK_NOTHROW((void)Manifest::Host::Start(options));
}


TEST_CASE(
    "The validator holds a company's consignment share within the market's, and a fee not below 0")
{
	const Jettison::Test::Scratch consignment{Manifest::Test::ScratchName("host")};
	consignment.Put(
	    "defs/tuning/balance.patch.yaml",
	    "version: 1\nmarket: {consignmentMarketTotes: 10, consignmentCompanyTotes: 11}\n");
	const Manifest::Host::Options options =
	    OptionsFor(MANIFEST_MOD_DIRECTORY, {consignment.Directory()});
	CheckFails(
	    options, Phase::Content, MANIFEST_MOD_DIRECTORY,
	    "market.consignmentMarketTotes must be at least market.consignmentCompanyTotes");
	consignment.Put(
	    "defs/tuning/balance.patch.yaml", "version: 1\nmarket: {consignmentFeePerToteDay: -1}\n");
	CheckFails(
	    options, Phase::Content, MANIFEST_MOD_DIRECTORY,
	    "market.consignmentFeePerToteDay must not be below 0");
	consignment.Put(
	    "defs/tuning/balance.patch.yaml",
	    "version: 1\nmarket: {consignmentMarketTotes: 10, consignmentCompanyTotes: 10}\n");
	CHECK_NOTHROW((void)Manifest::Host::Validate(options));
}


TEST_CASE("Overlays mount over the package in order, each as the shell mounts a mod")
{
	const std::filesystem::path overlays = MANIFEST_HOST_OVERLAYS;
	const Manifest::Host::Options options = OptionsFor(MANIFEST_MOD_DIRECTORY, {overlays / "copper"});
	const auto session = Manifest::Host::Start(options);
	REQUIRE(session->Files().Mounts().size() == 2);
	CHECK(session->Files().Mounts()[0].name == "manifest");
	CHECK(session->Files().Mounts()[1].name == "mod:copper");
	const Manifest::Content::ContentSet validated = Manifest::Host::Validate(options);
	CHECK(
	    validated.identity.manifest ==
	    Manifest::Content::BuildContentIdentity(session->Definitions(), "trading").manifest);
	CHECK(
	    validated.identity.manifest !=
	    Manifest::Host::Validate(OptionsFor(MANIFEST_MOD_DIRECTORY)).identity.manifest);

	// Two overlays patch copper's price: the later mount's patch applies last, whichever it is.
	const auto copperPrice = [&](std::vector<std::filesystem::path> order)
	{
		const Manifest::Content::ContentSet content =
		    Manifest::Host::Validate(OptionsFor(MANIFEST_MOD_DIRECTORY, std::move(order)));
		for (const Manifest::Core::ItemNode &item : content.gameMode.items)
			if (item.itemId == "ItemCopper")
				return item.basePrice;
		FAIL("no ItemCopper");
		return std::string{};
	};
	CHECK(copperPrice({overlays / "copper", overlays / "brass"}) == "11");
	CHECK(copperPrice({overlays / "brass", overlays / "copper"}) == "10.5");

	// A rule an overlay breaks names the overlay among the layers read.
	CheckFails(
	    OptionsFor(MANIFEST_MOD_DIRECTORY, {overlays / "blank-age"}), Phase::Content,
	    MANIFEST_MOD_DIRECTORY,
	    "age-stone.yaml: Manifest.Age 'AgeStone': displayName is required (from manifest, "
	    "mod:blank-age "
	    "(patch))");
	CheckFails(
	    OptionsFor(MANIFEST_MOD_DIRECTORY, {overlays / "copper", overlays / "copper"}), Phase::Mount,
	    overlays / "copper", "'mod:copper' is already mounted");

	// Named by its directory or its pack, not its mod.yaml, which it need not have.
	const Content bare;
	bare.Remove("mod.yaml");
	const auto named = Manifest::Host::Mounts(OptionsFor(MANIFEST_MOD_DIRECTORY, {bare.Pack()}));
	CHECK(named.back().name == "mod:manifest");
	CHECK(
	    Manifest::Host::Validate(OptionsFor(MANIFEST_MOD_DIRECTORY, {bare.Directory()})).scenario ==
	    "trading");

	// An overlay's requires names an overlay before it by its identifier, not its mount name.
	const Content needy;
	needy.Put("mod.yaml", "version: 1\nname: Needy\nrequires: [copper]\n");
	CheckFails(
	    OptionsFor(MANIFEST_MOD_DIRECTORY, {needy.Directory(), overlays / "copper"}), Phase::Content,
	    needy.Directory(), "requires the package 'copper'");
	CHECK(
	    Manifest::Host::Validate(
	        OptionsFor(MANIFEST_MOD_DIRECTORY, {overlays / "copper", needy.Directory()}))
	        .scenario == "trading");
	const Content mounted;
	mounted.Put("mod.yaml", "version: 1\nname: Mounted\nrequires: [mod:copper]\n");
	CheckFails(
	    OptionsFor(MANIFEST_MOD_DIRECTORY, {overlays / "copper", mounted.Directory()}), Phase::Content,
	    mounted.Directory(), "a mod is required by its identifier, 'copper'");
}


TEST_CASE("A server leaves out a cosmetic overlay, whose requirement a client's start needs met")
{
	const std::filesystem::path costume = std::filesystem::path{MANIFEST_HOST_OVERLAYS} / "costume";
	Manifest::Host::Options options = OptionsFor(MANIFEST_MOD_DIRECTORY, {costume});
	CheckFails(options, Phase::Content, costume, "requires the package 'absent'");
	options.server = true;
	const auto session = Manifest::Host::Start(options);
	REQUIRE(session->Files().Mounts().size() == 1);
	CHECK(session->Files().Mounts()[0].name == "manifest");
}


TEST_CASE("A world's directory is made private, and held by one opener at a time")
{
	using std::filesystem::perms;
	const Jettison::Test::Scratch scratch{"host-world"};
	const std::filesystem::path root = scratch.Path("worlds/first");
	{
		const Manifest::Host::WorldDirectory held = Manifest::Host::OpenWorldDirectory(root);
		CHECK(held.root == root);
		CHECK(std::filesystem::status(root).permissions() == perms::owner_all);
		try
		{
			(void)Manifest::Host::OpenWorldDirectory(root);
			FAIL("a held world opened twice");
		}
		catch (const std::runtime_error &error)
		{
			CHECK(std::string_view{error.what()}.find(root.string()) != std::string_view::npos);
		}
	}

	// One that was there keeps the permissions its owner gave it.
	std::filesystem::permissions(root, perms::owner_all | perms::group_read);
	const Manifest::Host::WorldDirectory again = Manifest::Host::OpenWorldDirectory(root);
	CHECK(std::filesystem::status(root).permissions() == (perms::owner_all | perms::group_read));

	CHECK_THROWS_AS(
	    (void)Manifest::Host::OpenWorldDirectory(scratch.Put("file", "x")), std::runtime_error);
}


TEST_CASE("The activity log writes only what the journal has, and each game day's goods as it ends")
{
	const Jettison::Test::Scratch scratch{"host-activity"};
	const std::filesystem::path root = scratch.Path("activity");
	const auto written = [&root]
	{
		std::string text;
		if (std::filesystem::exists(root))
			for (const auto &entry : std::filesystem::directory_iterator{root})
				text += Jettison::Core::ReadTextFile(entry.path());
		return text;
	};
	const auto at = [](std::uint64_t step, auto event)
	{ return Jettison::Sim::SimEvent{step, entt::meta_any{std::move(event)}}; };

	// A day of 24 steps.
	Manifest::Host::ActivityLog log{root, 3'600.0};
	const entt::registry registry;
	using Manifest::Trade::Consumed;
	using Manifest::Trade::Produced;
	using Manifest::World::Activity;
	std::vector<Jettison::Sim::SimEvent> events{
	    at(1, Produced{"ItemSalt", 5, "VenueA"}),
	    at(2,
	       Activity{
	           .what = "sell",
	           .companyId = "Company1",
	           .placeId = "VenueA",
	           .itemId = "ItemSalt",
	           .totes = 3,
	           .credits = 40}),
	    at(3, Produced{"ItemSalt", 2, "VenueA"}),
	    at(4, Activity{.what = "dock", .companyId = "Company1", .shipId = "Ship1", .seconds = 90.0})};
	log.Add(registry, events, 5);

	// The activities are taken; what else was raised is left for the scripts.
	CHECK(events.size() == 2);
	log.Write(2);
	CHECK(written().empty());
	log.Write(4);
	const std::string first = "step,what,company,ship,place,to,item,totes,credits,seconds\n"
	                          "2,sell,Company1,,VenueA,,ItemSalt,3,40,0\n";
	CHECK(written() == first);

	// Into the next day, whose own goods wait for its end or a stop.
	events = {at(24, Consumed{"ItemSalt", 1, "VenueA"})};
	log.Add(registry, events, 25);
	log.Write(25);
	const std::string second =
	    first + "4,dock,Company1,Ship1,,,,0,0,90\n23,produced,,,VenueA,,ItemSalt,7,0,0\n";
	CHECK(written() == second);
	log.CloseDay(24);
	log.Write(25);
	CHECK(written() == second + "24,consumed,,,VenueA,,ItemSalt,1,0,0\n");
}


TEST_CASE(
    "A world forwarded to a step stands as stepping leaves it, its events handed on or left queued")
{
	const auto stepped = Manifest::Host::Start(OptionsFor(MANIFEST_MOD_DIRECTORY));
	const auto forwarded = Manifest::Host::Start(OptionsFor(MANIFEST_MOD_DIRECTORY));
	constexpr std::uint64_t kMinute = 3'600;
	for (std::uint64_t step = 0; step < kMinute; ++step)
		stepped->World().Step();
	std::vector<Jettison::Sim::SimEvent> taken;
	const std::uint64_t single = Manifest::Host::ForwardTo(
	    forwarded->World(), kMinute, [&taken](std::vector<Jettison::Sim::SimEvent> events)
	    { taken.insert(taken.end(), events.begin(), events.end()); });
	CHECK(forwarded->World().Clock().Step() == kMinute);
	CHECK(forwarded->World().Save() == stepped->World().Save());
	CHECK(single > 0);
	CHECK(single <= kMinute);
	CHECK(taken.size() == stepped->World().Events().Take().size());
	CHECK(forwarded->World().Events().Pending().empty());

	// Without onEvents, what it raised waits for the caller; a step reached already runs nothing.
	for (std::uint64_t step = kMinute; step < 2 * kMinute; ++step)
		stepped->World().Step();
	Manifest::Host::ForwardTo(forwarded->World(), 2 * kMinute);
	CHECK(forwarded->World().Save() == stepped->World().Save());
	CHECK(forwarded->World().Events().Pending().size() == stepped->World().Events().Pending().size());
	CHECK(Manifest::Host::ForwardTo(forwarded->World(), kMinute) == 0);
	CHECK(forwarded->World().Clock().Step() == 2 * kMinute);
}
