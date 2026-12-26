#include "RemoteFixture.h"
#include "TestHelpers.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <glm/geometric.hpp>

#include <jettison/core/FileLock.h>
#include <jettison/core/Log.h>
#include <jettison/host/WorldContent.h>
#include <jettison/net/Client.h>
#include <jettison/net/Key.h>
#include <jettison/net/Token.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/Controller.h>
#include <jettison/test/LogCapture.h>
#include <jettison/time/FixedStep.h>

#include <manifest/command/Request.h>
#include <manifest/company/Company.h>
#include <manifest/host/Journal.h>
#include <manifest/host/Start.h>
#include <manifest/host/WorldDirectory.h>
#include <manifest/policy/Policy.h>
#include <manifest/remote/Client.h>
#include <manifest/remote/Keys.h>
#include <manifest/remote/Server.h>
#include <manifest/remote/Tokens.h>
#include <manifest/trade/Trade.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/State.h>

using namespace Manifest::Remote;
using Jettison::Net::Reason;
using Manifest::Command::ActorKind;
using Manifest::Command::Receipt;
using Manifest::Command::Result;
using Manifest::Test::Provision;
using Manifest::Test::Served;
namespace Company = Manifest::Company;

namespace
{
std::vector<std::byte> Load(std::uint32_t quantity)
{
	return Jettison::Serialise::BinaryArchive::Write(
	    Company::Move{"Ship1", "VenueJorvik", "ItemCopper", quantity},
	    Jettison::Serialise::FormatVersion{Company::kVersion});
}


// A helm command's payload, Fly asking for nothing but the assist.
template <typename T> std::vector<std::byte> Helmed(const T &command)
{
	return Jettison::Serialise::BinaryArchive::Write(
	    command, Jettison::Serialise::FormatVersion{Manifest::Travel::kHelmVersion});
}


// A client that is not Manifest's, pinning the key and presenting the token: it sends whatever the
// test makes it.
Jettison::Net::Client RawClient(std::uint16_t port, const std::string &key, const std::string &token)
{
	Jettison::Net::ClientConfig config;
	config.port = port;
	config.serverKey = key;
	config.protocol = {std::string{kProtocol}, kVersion};
	for (const char character : token)
		config.credential.push_back(static_cast<std::byte>(character));
	return Jettison::Net::Client{config};
}
} // namespace


TEST_CASE("an endpoint is a host and a port from 1 to 65535, split at the last colon")
{
	CHECK(ParseEndpoint("127.0.0.1:47720") == Endpoint{"127.0.0.1", 47720});
	CHECK(ParseEndpoint("[::1]:65535") == Endpoint{"[::1]", 65535});
	CHECK(ParseEndpoint("a:b:1") == Endpoint{"a:b", 1});
	for (const std::string refused :
	     {"127.0.0.1", ":47720", "127.0.0.1:", "127.0.0.1:0", "127.0.0.1:65536", "127.0.0.1:+1",
	      "127.0.0.1:1x", "127.0.0.1: 1"})
	{
		INFO(refused);
		CHECK_FALSE(ParseEndpoint(refused));
	}
}


TEST_CASE(
    "a snapshot crosses the wire whole, its policies, jobs, bids, tenders, freight, warehouse "
    "receipts, "
    "bought reports and fines with the rest")
{
	namespace World = Manifest::World;
	namespace Query = Manifest::Query;
	RegisterTypes();
	World::Job job;
	job.itemId = "ItemCopper";
	job.totes = 3;
	job.tenderId = "Tender1";
	Query::ShipView ship;
	ship.shipId = "Ship1";
	ship.displayName = "暁丸";
	ship.policy = World::Policy{true, 5, 6, 2'500, true};
	ship.job = job;
	World::Bid bid;
	bid.tenderId = "Tender1";
	bid.companyId = "Company1";
	bid.total = 100;
	bid.revision = 1;
	Query::CompanyView company;
	company.companyId = "Company1";
	company.ships = {ship};
	company.bids = {{"Tender1/Company1", bid}};
	company.marks = {{World::Conduct::LoanDefaulted, -50, 6, "Company2"}};
	World::Tender tender;
	tender.regionId = "RegionGlaukosEast";
	tender.itemId = "ItemCopper";
	tender.totes = 3;
	tender.budget = 500;
	World::Freight freight;
	freight.companyId = "Company1";
	freight.itemId = "ItemTin";
	freight.originId = "VenueJorvik";
	freight.destinationId = "VenueDyflinn";
	freight.totes = 6;
	freight.budget = 1'000;
	freight.state = World::TenderState::Awarded;
	freight.award = World::Award::Lowest;
	freight.carrierId = "Company2";
	freight.price = 600;
	freight.bond = 60;
	freight.shipId = "Ship2";
	freight.collected = 4;
	freight.delivered = 1;
	Query::Snapshot snapshot;
	snapshot.step = 7;
	snapshot.companies = {company};
	snapshot.tenders = {{"Tender1", tender}};
	snapshot.tendersAt = "VenueJorvik";
	snapshot.freight = {{"Freight1", freight}};
	snapshot.warrants = {{"Warrant1", World::Warrant{"Company2", "VenueJorvik", "ItemTin", 4, 900}}};
	snapshot.forwards = {
	    {"Forward1", World::Forward{"Company2", "", "VenueJorvik", "ItemTin", 4, 900, 180, 86'399}}};
	snapshot.auctions = {
	    {"Auction1",
	     World::Auction{
	         "Company2", "Ship2", "VenueJorvik", "ItemTin", 4, 0, "Company1", 450, 473, 86'399}}};

	snapshot.loans = {
	    {"Loan1", World::Loan{"Company2", "Company1", "Warrant2", 500, 14, 30, 86'399},
	     World::Warrant{"Company2", "VenueJorvik", "ItemTin", 2, 0, "Loan1"}}};

	// A report the company bought (L20), not live.
	snapshot.markets = {{World::Report{"VenueDyflinn", World::Source::Bought, 5, 1, {}}, false}};
	snapshot.names = {{"Company2", "Bea Co", 440}, {"Ship2", "Wren"}};
	Query::RegionView region;
	region.regionId = "RegionPhestosVale";
	region.overrideFineBps = 12'000;
	region.bans = {"ItemTin"};
	region.corruption = World::CorruptionBand::High;
	region.pardons = {{"Company2", 40, 9}};
	region.owed = {{"Company1", 80}};
	region.credit = {{"Company2", 5'000, 1'000, 1'200, 7, 60, 1'100, true}};
	region.restorable = true;
	region.knowledge = World::Knowledge{{{"SkillSmelting", 2, 0.75}}, {"RecipeBronze"}};
	region.facilities =
	    World::Facilities{{{"FacilityVale", Manifest::Content::FacilityKind::Smelter, true}}};
	snapshot.regions = {region};
	Manifest::Travel::Trip trip;
	trip.venueId = "VenueDyflinn";
	trip.customs = {{{"ItemTin", 3}}, 800, 900, {"ItemTin"}};
	snapshot.trips = {trip};
	const Jettison::Serialise::FormatVersion version{kVersion};
	CHECK(
	    Jettison::Serialise::BinaryArchive::Read<Query::Snapshot>(
	        Jettison::Serialise::BinaryArchive::Write(snapshot, version), version) == snapshot);
}


TEST_CASE("a token file keeps digests and resolves only the tokens it was issued")
{
	const std::string token = Jettison::Net::GenerateToken();
	const Manifest::Test::TempFile file{"", ".tokens.yaml"};
	WriteTokens(file.Path(), {{{Jettison::Net::DigestToken(token), ActorKind::Principal, "Ada"}}});
	const TokenFile read = ReadTokens(file.Path());
	REQUIRE(read.tokens.size() == 1);
	CHECK(read.tokens[0].digest != token);
	CHECK(Resolve(read, token).value().id == "Ada");
	CHECK_FALSE(Resolve(read, Jettison::Net::GenerateToken()).has_value());

	const Manifest::Test::TempFile broken{"tokens: [", ".tokens.yaml"};
	CHECK_THROWS_AS(ReadTokens(broken.Path()), std::runtime_error);
}


TEST_CASE(
    "the account commands make, change, lock and delete accounts, and a ban outlives the deletion")
{
	constexpr ActorKind kPlayer = ActorKind::Principal;
	TokenFile file;
	CHECK_THROWS_AS(Issue(file, kPlayer, "Ada"), std::invalid_argument);
	CHECK_THROWS_AS(Issue(file, kPlayer, "Ada", "not an email"), std::invalid_argument);
	CHECK_THROWS_AS(
	    Issue(file, ActorKind::Administrator, "Operator", "op@example.org"), std::invalid_argument);
	CHECK(file.tokens.empty());

	// A player's account: their email, a player's role, their token's digest alone.
	const std::string first = Issue(file, kPlayer, "Ada", "ada@example.org");
	REQUIRE(Resolve(file, first));
	CHECK(Resolve(file, first)->email == "ada@example.org");
	CHECK(Resolve(file, first)->role == Role::Player);
	CHECK(file.tokens[0].digest != first);
	CHECK_THROWS_AS(Issue(file, kPlayer, "Bea", " ADA@example.org"), std::invalid_argument);
	const std::string operatorToken = Issue(file, ActorKind::Administrator, "Operator");
	CHECK(Resolve(file, operatorToken)->kind == ActorKind::Administrator);

	// Issued again, a new token replaces hers, her account and email kept, her role as given.
	const std::string second = Issue(file, kPlayer, "Ada", std::nullopt, Role::Admin);
	CHECK_FALSE(Resolve(file, first));
	CHECK(Resolve(file, second)->email == "ada@example.org");
	CHECK(Resolve(file, second)->role == Role::Admin);

	// Revoked, her account stays with no token; locked and let back in; her role set.
	Revoke(file, kPlayer, "Ada");
	CHECK_FALSE(Resolve(file, second));
	REQUIRE(Find(file, kPlayer, "Ada") != nullptr);
	CHECK_THROWS_AS(Revoke(file, kPlayer, "Ada"), std::invalid_argument);
	Lock(file, "Ada", true);
	CHECK(Find(file, kPlayer, "Ada")->locked);
	Lock(file, "Ada", false);
	CHECK_FALSE(Find(file, kPlayer, "Ada")->locked);
	SetRole(file, "Ada", Role::Moderator);
	CHECK(Find(file, kPlayer, "Ada")->role == Role::Moderator);
	CHECK_THROWS_AS(Lock(file, "Nobody", true), std::invalid_argument);
	CHECK_THROWS_AS(SetRole(file, "Operator", Role::Admin), std::invalid_argument);

	// Revoked, and issued again: a new token for her account as it stands.
	const std::string renewed = Issue(file, kPlayer, "Ada");
	CHECK(Resolve(file, renewed)->email == "ada@example.org");

	// Deleted and banned: her account gone, her company the AI's to come, her username and email
	// banned by digest alone, however they are written.
	(void)Issue(file, kPlayer, "Bea", "bea@example.org");
	Delete(file, "Ada", true);
	CHECK(Find(file, kPlayer, "Ada") == nullptr);
	CHECK(file.retired == std::vector<std::string>{"Ada"});
	CHECK_FALSE(file.secret.empty());
	CHECK(file.banned.size() == 2);
	CHECK(
	    std::ranges::none_of(
	        file.banned,
	        [](const std::string &digest)
	        {
		        // "ada" is hex, so a digest may hold it by chance; the plain username or an email
		        // cannot be one.
		        return digest == "ada" || digest.find('@') != std::string::npos;
	        }));
	CHECK(Banned(file, " ADA "));
	CHECK(Banned(file, "Ada@Example.org"));
	CHECK_THROWS_AS(Issue(file, kPlayer, "Ada", "other@example.org"), std::invalid_argument);
	CHECK_THROWS_AS(Issue(file, kPlayer, "Cyd", "ada@example.org"), std::invalid_argument);

	// Deleted unbanned: no ban more.
	Delete(file, "Bea", false);
	CHECK(file.banned.size() == 2);
	CHECK(file.retired == std::vector<std::string>{"Ada", "Bea"});
	CHECK_THROWS_AS(Delete(file, "Bea", false), std::invalid_argument);

	// A player deleted is never made an account again, as the world has their company the AI's.
	CHECK_THROWS_AS(Issue(file, kPlayer, "Bea", "bea@example.org"), std::invalid_argument);
	CHECK(Find(file, kPlayer, "Bea") == nullptr);

	// Kept as written.
	const Manifest::Test::TempFile written{"", ".tokens.yaml"};
	WriteTokens(written.Path(), file);
	const TokenFile read = ReadTokens(written.Path());
	CHECK(read.secret == file.secret);
	CHECK(read.banned == file.banned);
	CHECK(read.retired == file.retired);
	CHECK(Resolve(read, operatorToken).has_value());
}


TEST_CASE("an edit of the token file is written whole, a refused one not at all, and one at a time")
{
	const Manifest::Test::TempFile tokens{"", ".tokens.yaml"};
	WriteTokens(tokens.Path(), {});
	std::string token;
	EditTokens(
	    tokens.Path(),
	    [&](TokenFile &file) { token = Issue(file, ActorKind::Principal, "Ada", "ada@example.org"); });
	CHECK(Resolve(ReadTokens(tokens.Path()), token).has_value());
	CHECK_THROWS_AS(
	    EditTokens(
	        tokens.Path(),
	        [](TokenFile &file)
	        {
		        Lock(file, "Ada", true);
		        Lock(file, "Nobody", true);
	        }),
	    std::invalid_argument);
	CHECK_FALSE(ReadTokens(tokens.Path()).tokens.at(0).locked);

	// While another holds the lock, an edit waits for it and then gives up.
	std::filesystem::path lockPath = tokens.Path();
	lockPath += ".lock";
	const std::optional<Jettison::Core::FileLock> held = Jettison::Core::FileLock::TryAcquire(lockPath);
	REQUIRE(held);
	CHECK_THROWS_AS(EditTokens(tokens.Path(), [](TokenFile &) {}), std::runtime_error);
}


TEST_CASE(
    "a server list pins each endpoint's key as written, the build's pins none, a player's is theirs")
{
	const std::string key = Jettison::Net::GenerateServerKey().publicKey;
	const Manifest::Test::TempFile file{
	    "version: 1\nservers:\n  - endpoint: 127.0.0.1:47720\n    key: " + key + "\n"};
	const ServerList list = ReadServers(file.Path());
	CHECK(PinnedKey(list, "127.0.0.1:47720") == key);
	CHECK_FALSE(PinnedKey(list, "localhost:47720").has_value());
	CHECK(ReadServers(MANIFEST_SERVERS).servers.empty());

	const Manifest::Test::TempFile broken{"servers: ["};
	CHECK_THROWS_AS(ReadServers(broken.Path()), std::runtime_error);
	CHECK_THROWS_AS(ReadServers(file.Path() + ".none"), std::runtime_error);

	// A player's list, which may hold tokens, is written its owner's alone and reads back as it was.
	const Manifest::Test::TempFile own{""};
	WriteServers(own.Path(), {{{"127.0.0.1:47720", key, "Home", Jettison::Net::GenerateToken()}}});
	CHECK(
	    std::filesystem::status(own.Path()).permissions() ==
	    (std::filesystem::perms::owner_read | std::filesystem::perms::owner_write));
	const ServerList written = ReadServers(own.Path());
	REQUIRE(written.servers.size() == 1);
	CHECK(written.servers[0].name == "Home");
	CHECK(written.servers[0].token.size() == key.size());
	CHECK(PinnedKey(written, "127.0.0.1:47720") == key);
}


TEST_CASE("a server's settings file sets what it names, and the rest keep their defaults")
{
	const Manifest::Test::TempFile file{
	    "version: 1\nport: 47720\nconnectionsPerAddress: 0\nlaunchRegions: 6\n"};
	const ServerSettings settings = ReadServerSettings(file.Path());
	CHECK(settings.port == 47720);
	CHECK(settings.connectionsPerAddress == 0);
	CHECK(settings.launchRegions == 6);
	CHECK(ServerSettings{}.launchRegions == 0);
	CHECK(settings.address == ServerSettings{}.address);
	CHECK(settings.sessions == ServerSettings{}.sessions);
	CHECK(settings.failedAttemptsPerMinute == ServerSettings{}.failedAttemptsPerMinute);

	const Manifest::Test::TempFile broken{"version: 1\nport: many\n"};
	CHECK_THROWS_AS(ReadServerSettings(broken.Path()), std::runtime_error);
	CHECK_THROWS_AS(ReadServerSettings(file.Path() + ".none"), std::runtime_error);
}


TEST_CASE("a client pinning another server's key is refused, and a server needs a key file with a key")
{
	Served served;
	Client elsewhere{
	    "127.0.0.1", served.pServer->Port(), Jettison::Net::GenerateServerKey().publicKey,
	    served.admin};
	CHECK_FALSE(served.Welcome(elsewhere));
	CHECK(elsewhere.Closed() == Reason::KeyMismatch);

	// The secret is its owner's alone, and reads back as it was written.
	using std::filesystem::perms;
	CHECK(
	    (std::filesystem::status(served.keyFile.Path()).permissions() & perms::mask) ==
	    (perms::owner_read | perms::owner_write));
	CHECK(ReadServerKey(served.keyFile.Path()) == served.key.secretKey);

	// No server starts on a key file missing or holding no key, and each names the file.
	const auto refusal = [&](const std::string &key)
	{
		try
		{
			Server server{*served.pSession, served.tokens.Path(), key};
		}
		catch (const std::runtime_error &error)
		{
			return std::string{error.what()};
		}
		return std::string{"started"};
	};
	const std::string missing = served.keyFile.Path() + ".none";
	CHECK(refusal(missing) == std::format("the server key file {} cannot be read", missing));
	const Manifest::Test::TempFile cut{served.key.secretKey.substr(1)};
	CHECK(refusal(cut.Path()) == std::format("the server key file {} holds no secret key", cut.Path()));
}


TEST_CASE("a remote player is welcomed as its token's actor and sees only its own company")
{
	Served served;

	Client impostor = served.Connect(Jettison::Net::GenerateToken());
	CHECK_FALSE(served.Welcome(impostor));
	CHECK(impostor.Closed() == Reason::BadCredential);

	Client admin = served.Connect(served.admin);
	REQUIRE(served.Welcome(admin));
	CHECK(admin.Welcomed()->actorKind == ActorKind::Administrator);
	CHECK(admin.Welcomed()->actorId == "Operator");
	const std::uint64_t ada =
	    admin.Submit(Company::kProvision, Company::kVersion, Provision("Ada")).value();
	const std::uint64_t bea =
	    admin.Submit(Company::kProvision, Company::kVersion, Provision("Bea")).value();
	CHECK(served.Await(admin, bea, Receipt::Status::Queued).has_value());
	served.Step();
	CHECK(served.Await(admin, ada, Receipt::Status::Completed).value().result == Result::Succeeded);
	CHECK(served.Await(admin, bea, Receipt::Status::Completed).value().result == Result::Succeeded);

	Client player = served.Connect(served.ada);
	REQUIRE(served.Welcome(player));
	CHECK(player.Welcomed()->actorId == "Ada");
	CHECK(player.Welcomed()->nextSequence == 1);

	// A command at a version the server does not have is refused at admission.
	const std::uint64_t refused =
	    player.Submit(Company::kProvision, Company::kVersion + 1, Provision("Cai")).value();
	CHECK(
	    served.Await(player, refused, Receipt::Status::Refused).value().result ==
	    Result::UnsupportedCommand);

	// The refusal consumed no sequence, so the player's next request is sent under it again.
	const std::vector<std::byte> move = Jettison::Serialise::BinaryArchive::Write(
	    Company::Move{"Ship1", "VenueJorvik", "ItemCopper", 1},
	    Jettison::Serialise::FormatVersion{Company::kVersion});
	CHECK(player.Submit(Company::kLoad, Company::kVersion, move) == refused);
	CHECK(served.Await(player, refused, Receipt::Status::Queued).has_value());

	served.Step();
	REQUIRE(served.Pump(player, [&] { return player.Latest().has_value(); }));
	CHECK(player.Latest()->step == served.pSession->World().Clock().Step());
	REQUIRE(player.Latest()->companies.size() == 1);
	CHECK(player.Latest()->companies[0].displayName == "Ada Freight");
	REQUIRE(player.Latest()->companies[0].ships.size() == 1);
	CHECK(player.Latest()->companies[0].ships[0].displayName == "Kestrel");
	REQUIRE(served.Pump(admin, [&] { return admin.Latest().has_value(); }));
	CHECK(admin.Latest()->companies.size() == 2);

	// A player provisions no one but themselves (D-122): admitted, and refused as it runs.
	const std::uint64_t other =
	    player.Submit(Company::kProvision, Company::kVersion, Provision("Cai")).value();
	CHECK(served.Await(player, other, Receipt::Status::Queued).has_value());
	served.Step();
	CHECK(
	    served.Await(player, other, Receipt::Status::Completed).value().result ==
	    Result::NotAuthorised);
}


TEST_CASE("a session's snapshots hold the tenders of the venue it watches, and no other session's do")
{
	Served served;
	served.ProvisionPlayers();
	Client ada = served.Connect(served.ada);
	Client bea = served.Connect(served.bea);

	// Before its welcome nothing is sent, and the venue named again after it is.
	ada.Watch("VenueJorvik");
	REQUIRE(served.Welcome(ada));
	REQUIRE(served.Welcome(bea));
	served.Step();
	REQUIRE(served.Current(ada) != nullptr);
	CHECK(ada.Latest()->tenders.empty());

	// Each session's next snapshot is a second after its last.
	const auto hears = [&served](Client &client, std::string_view venueId)
	{
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
		while (client.Latest()->tendersAt != venueId && std::chrono::steady_clock::now() < deadline)
		{
			served.Step();
			(void)served.Pump(client, [polls = 0]() mutable { return ++polls > 2; });
		}
		return client.Latest()->tendersAt == venueId;
	};
	ada.Watch("VenueJorvik");
	REQUIRE(hears(ada, "VenueJorvik"));
	CHECK(ada.Latest()->tenders.size() == 2);
	served.Step();
	REQUIRE(served.Pump(bea, [&] { return bea.Latest().has_value(); }));
	CHECK(bea.Latest()->tenders.empty());
	ada.Watch("");
	REQUIRE(hears(ada, ""));
	CHECK(ada.Latest()->tenders.empty());

	// And her ship's trips, at the burn asked for, while she asks.
	CHECK(ada.Latest()->trips.empty());
	const auto quoted = [&](bool any)
	{
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
		while (ada.Latest()->trips.empty() == any && std::chrono::steady_clock::now() < deadline)
		{
			served.Step();
			(void)served.Pump(ada, [polls = 0]() mutable { return ++polls > 2; });
		}
		return ada.Latest()->trips.empty() != any;
	};
	ada.Watch("", Manifest::Query::Burn{});
	REQUIRE(quoted(true));
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*served.pSession);
	CHECK(
	    ada.Latest()->trips.size() ==
	    Manifest::Travel::Trips(
	        served.pSession->World(), services.identities, services.fleet,
	        Manifest::Command::Actor{Manifest::Command::ActorKind::Principal, "Ada"},
	        Manifest::Travel::Travel{ada.Latest()->companies.at(0).ships.at(0).shipId, {}})
	        .size());
	CHECK(ada.Latest()->tripsOf == ada.Latest()->companies.at(0).ships.at(0).shipId);

	// None for a ship that is not hers.
	ada.Watch("", Manifest::Query::Burn{.shipId = "ShipNone"});
	CHECK(quoted(false));
	ada.Watch("", Manifest::Query::Burn{});
	REQUIRE(quoted(true));
	ada.Watch("");
	CHECK(quoted(false));

	// A venue ID no venue could have closes the session.
	ada.Watch(std::string(kMaxVenueIdBytes + 1, 'x'));
	REQUIRE(served.Pump(ada, [&] { return ada.Closed().has_value(); }));
	CHECK(ada.Closed() == Reason::BadMessage);
}


TEST_CASE("a client is welcomed on its server's world content alone, and refused naming the package")
{
	Served served;
	REQUIRE(served.content.packages.size() == 1);
	CHECK(served.content.packages.front().mount == "manifest");
	Client player = served.Connect(served.ada);
	REQUIRE(served.Welcome(player));
	CHECK_FALSE(player.Refused());
	CHECK(
	    Jettison::Host::DecodeWorldContent(std::as_bytes(std::span{player.Welcomed()->content})) ==
	    served.content);

	// Polled by hand, as Pump would hold the server's content.
	const auto refusal = [&](const std::optional<Jettison::Host::WorldContent> &held)
	{
		Client client = served.Connect(served.bea);
		if (held)
			client.Hold(*held);
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
		while (!client.Closed() && std::chrono::steady_clock::now() < deadline)
		{
			served.pServer->Poll(std::chrono::milliseconds{1});
			(void)client.Poll();
		}
		CHECK_FALSE(client.Welcomed());
		CHECK(client.Closed() == Reason::Closed);
		return client.Refused().value_or("welcomed");
	};
	Jettison::Host::WorldContent other = served.content;
	++other.packages.front().digest;
	CHECK(
	    refusal(other) ==
	    "This client's 'manifest' 0.0.1 is not the server's: its world content differs");
	other = served.content;
	other.packages.push_back({"mod:copper", "0.0.1", 1});
	CHECK(
	    refusal(other) == "This client holds 'mod:copper' 0.0.1, which changes the world and which the "
	                      "server does not run on");
	CHECK(
	    refusal(std::nullopt) ==
	    "This client was given no world content of its own to check the server's against");

	// The server serves on.
	Client again = served.Connect(served.admin);
	CHECK(served.Welcome(again));
}


TEST_CASE("no client connects as an NPC's principal, whatever token the file holds for it")
{
	Served served;
	served.ProvisionPlayers();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*served.pSession);
	served.pSession->World()
	    .Registry()
	    .get<Manifest::World::Principal>(
	        services.identities.Find(Manifest::World::Kind::Principal, "Ada"))
	    .npc = true;
	Client npc = served.Connect(served.ada);
	CHECK_FALSE(served.Welcome(npc));
	CHECK(npc.Closed() == Reason::BadCredential);
	Client player = served.Connect(served.bea);
	CHECK(served.Welcome(player));
}


TEST_CASE(
    "a player locked out is closed and refused, and one deleted has their company passed to the AI")
{
	Served served;
	served.ProvisionPlayers();
	Client player = served.Connect(served.ada);
	REQUIRE(served.Welcome(player));
	EditTokens(served.tokens.Path(), [](TokenFile &file) { Lock(file, "Ada", true); });
	CHECK(served.Pump(player, [&] { return player.Closed().has_value(); }));
	CHECK(player.Closed() == Reason::LockedOut);
	Client locked = served.Connect(served.ada);
	CHECK_FALSE(served.Welcome(locked));
	CHECK(locked.Closed() == Reason::LockedOut);
	EditTokens(served.tokens.Path(), [](TokenFile &file) { Lock(file, "Ada", false); });
	Client unlocked = served.Connect(served.ada);
	REQUIRE(served.Welcome(unlocked));

	// Deleted: closed, and as the next step runs she is the world's own, her ship on autopilot.
	EditTokens(served.tokens.Path(), [](TokenFile &file) { Delete(file, "Ada", false); });
	CHECK(served.Pump(unlocked, [&] { return unlocked.Closed().has_value(); }));
	CHECK(unlocked.Closed() == Reason::Revoked);
	served.Step();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*served.pSession);
	const entt::registry &registry = served.pSession->World().Registry();
	CHECK(registry
	          .get<Manifest::World::Principal>(
	              services.identities.Find(Manifest::World::Kind::Principal, "Ada"))
	          .npc);
	for (const auto [entity, ship, policy] :
	     registry.view<const Manifest::World::Ship, const Manifest::World::Policy>().each())
		CHECK(
		    policy.enabled == (registry
		                           .get<const Manifest::World::Company>(services.identities.Find(
		                               Manifest::World::Kind::Company, ship.companyId))
		                           .principalId == "Ada"));
	CHECK_FALSE(registry.view<const Manifest::World::Policy>().empty());
}


TEST_CASE("a deletion refused for the server's full queue is retired once it drains, with no edit")
{
	namespace Policy = Manifest::Policy;
	Served served;
	served.ProvisionPlayers();
	Jettison::Sim::SimWorld &world = served.pSession->World();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*served.pSession);
	const Manifest::Command::Actor host{ActorKind::Administrator, std::string{kServerActor}};
	const auto npc = [&]
	{
		return world.Registry()
		    .get<Manifest::World::Principal>(
		        services.identities.Find(Manifest::World::Kind::Principal, "Ada"))
		    .npc;
	};

	// The server's places in the queue all taken, Ada deleted: her retirement is refused for now.
	for (std::size_t queued = 0; queued < Manifest::Command::kPendingPerActor; ++queued)
		REQUIRE(
		    services.requests
		        .Submit(world, host, Policy::kRetire, Policy::kVersion, Policy::Retire{"Nobody"})
		        .receipt.status == Receipt::Status::Queued);
	EditTokens(served.tokens.Path(), [](TokenFile &file) { Delete(file, "Ada", false); });
	served.pServer->Poll(std::chrono::milliseconds{0});
	served.Step();
	CHECK_FALSE(npc());

	// The queue drained, the next poll sends it again, and the next step retires her.
	served.pServer->Poll(std::chrono::milliseconds{0});
	served.Step();
	CHECK(npc());
}


TEST_CASE("a player deleted as their company is founded has it retired once it is there")
{
	Served served;
	EditTokens(served.tokens.Path(), [](TokenFile &file) { Delete(file, "Ada", false); });
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*served.pSession);
	Jettison::Sim::SimWorld &world = served.pSession->World();

	// The founding queued before the deletion is seen, and run after.
	REQUIRE(
	    services.requests
	        .Submit(
	            world, {ActorKind::Administrator, "Operator"}, Company::kProvision, Company::kVersion,
	            Company::Provision{"Ada", "Ada", "Ada Freight", "Kestrel"})
	        .receipt.status == Receipt::Status::Queued);
	served.pServer->Poll(std::chrono::milliseconds{0});
	served.Step();
	const auto ada = [&]
	{
		return world.Registry().get<Manifest::World::Principal>(
		    services.identities.Find(Manifest::World::Kind::Principal, "Ada"));
	};
	CHECK_FALSE(ada().npc);
	served.pServer->Poll(std::chrono::milliseconds{0});
	served.Step();
	CHECK(ada().npc);
}


TEST_CASE("a session that cannot be sent its answer is closed, so its client dials again")
{
	Served served;
	TokenFile file;

	// More accounts than a message holds, few and long so that a sanitised build reads them in time.
	constexpr int kAccounts = 2'500;
	for (int account = 0; account < kAccounts; ++account)
		file.tokens.push_back(
		    {{},
		     ActorKind::Principal,
		     std::format("Player{:040}", account),
		     std::format("player{:0200}@example.org", account)});
	file.tokens.push_back(
	    {Jettison::Net::DigestToken(served.admin), ActorKind::Administrator, "Operator"});
	WriteTokens(served.tokens.Path(), file);
	Client client = served.Connect(served.admin);
	REQUIRE(served.Welcome(client));
	const Jettison::Test::LogCapture log{"server", Jettison::Core::Severity::Error};
	REQUIRE(client.Account(AccountRequest{0, "list", {}, {}, {}, false}));
	REQUIRE(served.Pump(client, [&] { return client.Closed().has_value(); }));
	CHECK(client.Closed() == Jettison::Net::Reason::Closed);
	CHECK(Redials(*client.Closed()));
	REQUIRE(log.Messages().size() == 1);
	MANIFEST_CHECK_CONTAINS(log.Messages()[0], "could not be sent its answer to an account command");
}


TEST_CASE("an admin's client runs the account commands on players alone, and a player's is refused")
{
	Served served;
	EditTokens(served.tokens.Path(), [](TokenFile &file) { SetRole(file, "Ada", Role::Admin); });
	Client admin = served.Connect(served.ada);
	REQUIRE(served.Welcome(admin));
	CHECK(admin.Welcomed()->role == Role::Admin);
	Client player = served.Connect(served.bea);
	REQUIRE(served.Welcome(player));
	CHECK(player.Welcomed()->role == Role::Player);
	const auto ask = [&](Client &client, const std::string &verb, const std::string &accountId = {},
	                     const std::optional<std::string> &email = {},
	                     const std::optional<Role> &role = {}, bool ban = false)
	{
		const std::optional<std::uint64_t> id =
		    client.Account(AccountRequest{0, verb, accountId, email, role, ban});
		REQUIRE(id);
		REQUIRE(served.Pump(client, [&] { return client.Accounts() && client.Accounts()->id == *id; }));
		return *client.Accounts();
	};

	// A player may not, and sees no accounts.
	const AccountReply refused = ask(player, "list");
	CHECK_FALSE(refused.refusal.empty());
	CHECK(refused.accounts.empty());

	// An admin lists, and makes a player's account, given its token once.
	CHECK(ask(admin, "list").accounts.size() == 2);
	const AccountReply made = ask(admin, "issue", "Cyd", "cyd@example.org");
	CHECK(made.refusal.empty());
	REQUIRE_FALSE(made.token.empty());
	CHECK(made.accounts.size() == 3);
	CHECK(made.accounts.at(2) == AccountView{"Cyd", "cyd@example.org", Role::Player, false, true});
	CHECK(Resolve(ReadTokens(served.tokens.Path()), made.token)->id == "Cyd");

	// Locks a player out, who is closed.
	CHECK(ask(admin, "lock", "Bea").refusal.empty());
	CHECK(served.Pump(player, [&] { return player.Closed().has_value(); }));

	// Never an admin's account, nor makes one.
	CHECK_FALSE(ask(admin, "lock", "Ada").refusal.empty());
	CHECK_FALSE(ask(admin, "role", "Cyd", std::nullopt, Role::Admin).refusal.empty());
	CHECK_FALSE(ask(admin, "issue", "Dee", "dee@example.org", Role::Admin).refusal.empty());
	TokenFile now = ReadTokens(served.tokens.Path());
	CHECK(Find(now, ActorKind::Principal, "Dee") == nullptr);

	// Deletes and bans one.
	CHECK(ask(admin, "delete", "Cyd", std::nullopt, std::nullopt, true).refusal.empty());
	const TokenFile after = ReadTokens(served.tokens.Path());
	CHECK(Banned(after, "cyd@example.org"));
	CHECK(after.retired == std::vector<std::string>{"Cyd"});

	// While another holds the file's lock, an edit is refused at once, the server's loop waiting for
	// none, and is done once the lock is let go.
	std::filesystem::path lockPath = served.tokens.Path();
	lockPath += ".lock";
	{
		const std::optional<Jettison::Core::FileLock> held =
		    Jettison::Core::FileLock::TryAcquire(lockPath);
		REQUIRE(held);
		const auto from = std::chrono::steady_clock::now();
		const AccountReply busy = ask(admin, "unlock", "Bea");
		CHECK(std::chrono::steady_clock::now() - from < kTokenLockWait / 2);
		CHECK(busy.refusal.find("is being changed") != std::string::npos);
	}
	CHECK(ask(admin, "unlock", "Bea").refusal.empty());
}


TEST_CASE("a remote session is closed for a revoked token, a bad message and the server stopping")
{
	Served served;
	Client player = served.Connect(served.ada);
	REQUIRE(served.Welcome(player));
	WriteTokens(served.tokens.Path(), {});
	CHECK(served.Pump(player, [&] { return player.Closed().has_value(); }));
	CHECK(player.Closed() == Reason::Revoked);
	Client again = served.Connect(served.ada);
	CHECK_FALSE(served.Welcome(again));
	CHECK(again.Closed() == Reason::BadCredential);

	// A client that is not Manifest's sends something that is not a request.
	served.Write();
	Jettison::Net::Client raw = RawClient(served.pServer->Port(), served.key.publicKey, served.admin);
	std::optional<Reason> closed;
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
	while (!closed && std::chrono::steady_clock::now() < deadline)
	{
		served.pServer->Poll(std::chrono::milliseconds{1});
		for (const Jettison::Net::ClientEvent &event : raw.Poll())
			if (event.type == Jettison::Net::ClientEvent::Type::Closed)
				closed = event.reason;
		if (raw.Admitted())
			(void)raw.Send(Jettison::Net::Channel::Reliable, 2, std::vector<std::byte>(3));
	}
	CHECK(closed == Reason::BadMessage);

	Client admin = served.Connect(served.admin);
	REQUIRE(served.Welcome(admin));
	served.pServer.reset();
	const auto stopping = std::chrono::steady_clock::now() + std::chrono::seconds{2};
	while (!admin.Closed() && std::chrono::steady_clock::now() < stopping)
		(void)admin.Poll(std::chrono::milliseconds{1});
	CHECK(admin.Closed() == Reason::Shutdown);
}


TEST_CASE("a clean stop's last replies arrive before its clients are closed, and it admits no one")
{
	Served served;
	Client admin = served.Connect(served.admin);
	REQUIRE(served.Welcome(admin));
	const std::uint64_t sequence =
	    admin.Submit(Company::kProvision, Company::kVersion, Provision("Ada")).value();
	REQUIRE(served.Await(admin, sequence, Receipt::Status::Queued));
	served.Step();
	served.pServer->Stop();
	CHECK(served.Pump(admin, [&] { return !served.pServer->Stopping() && admin.Closed(); }));
	CHECK(admin.Closed() == Reason::Shutdown);
	CHECK(
	    std::ranges::any_of(
	        served.replies[&admin],
	        [&](const Reply &reply)
	        {
		        return reply.sequence == sequence && reply.receipt.status == Receipt::Status::Completed;
	        }));

	Client late = served.Connect(served.bea);
	CHECK_FALSE(served.Welcome(late));
	CHECK(late.Closed() == Reason::Shutdown);
}


TEST_CASE("several players are served at once, and one actor holds at most three sessions")
{
	Served served;
	served.ProvisionPlayers();

	// Four places in all, so a fourth session of Ada's admitted, even for a moment, would fill the last
	// one as Bea dials beside it.
	ServerSettings settings;
	settings.sessions = 4;
	served.pServer = std::make_unique<Server>(
	    *served.pSession, served.tokens.Path(), served.keyFile.Path(), settings);
	Client first = served.Connect(served.ada);
	Client second = served.Connect(served.ada);
	Client third = served.Connect(served.ada);
	REQUIRE(served.Welcome(first));
	REQUIRE(served.Welcome(second));
	REQUIRE(served.Welcome(third));
	Client fourth = served.Connect(served.ada);
	Client bea = served.Connect(served.bea);
	fourth.Hold(served.content);
	REQUIRE(served.Pump(
	    bea,
	    [&]
	    {
		    (void)fourth.Poll();
		    return (bea.Welcomed() || bea.Closed()) && fourth.Closed();
	    }));
	CHECK_FALSE(fourth.Welcomed());
	CHECK(fourth.Closed() == Reason::ServerFull);

	// The cap is each actor's, not the server's.
	CHECK(bea.Welcomed());

	served.Step();
	for (Client *pAda : {&first, &second, &third})
	{
		const Manifest::Query::Snapshot *pSeen = served.Current(*pAda);
		REQUIRE(pSeen != nullptr);
		REQUIRE(pSeen->companies.size() == 1);
		CHECK(pSeen->companies[0].displayName == "Ada Freight");
	}
	const Manifest::Query::Snapshot *pBea = served.Current(bea);
	REQUIRE(pBea != nullptr);
	REQUIRE(pBea->companies.size() == 1);
	CHECK(pBea->companies[0].displayName == "Bea Freight");

	// Ada's sessions share her sequences: the second to send one with other content is refused, and
	// sends its next request under the sequence the refusal names.
	const std::uint64_t sequence = first.Submit(Company::kLoad, Company::kVersion, Load(1)).value();
	REQUIRE(served.Await(first, sequence, Receipt::Status::Queued));
	CHECK(second.Submit(Company::kLoad, Company::kVersion, Load(2)) == sequence);
	CHECK(
	    served.Await(second, sequence, Receipt::Status::Refused).value().result ==
	    Result::RequestConflict);
	CHECK(second.Submit(Company::kLoad, Company::kVersion, Load(2)) == sequence + 1);
	CHECK(served.Await(second, sequence + 1, Receipt::Status::Queued).has_value());

	// A session leaving frees its place, once the server has heard it go.
	third.Disconnect();
	std::unique_ptr<Client> pAgain;
	for (int attempt = 0; attempt < 20 && !(pAgain && pAgain->Welcomed()); ++attempt)
	{
		(void)third.Poll(std::chrono::milliseconds{10});
		pAgain = std::make_unique<Client>(
		    "127.0.0.1", served.pServer->Port(), served.key.publicKey, served.ada);
		(void)served.Welcome(*pAgain);
	}
	REQUIRE(pAgain->Welcomed().has_value());
}


TEST_CASE("a guild's sixty players, dialling at once, are all served")
{
	constexpr int kPlayers = 60;
	Served served;
	std::vector<std::string> issued;
	TokenFile file;
	for (int player = 0; player < kPlayers; ++player)
	{
		issued.push_back(Jettison::Net::GenerateToken());
		file.tokens.push_back(
		    {Jettison::Net::DigestToken(issued.back()), ActorKind::Principal,
		     "Player" + std::to_string(player)});
	}
	WriteTokens(served.tokens.Path(), file);

	// All from this one machine, where a public host bounds each address.
	ServerSettings settings;
	settings.connectionsPerAddress = 0;
	served.pServer = std::make_unique<Server>(
	    *served.pSession, served.tokens.Path(), served.keyFile.Path(), settings);

	std::vector<std::unique_ptr<Client>> players;
	for (const std::string &token : issued)
	{
		players.push_back(
		    std::make_unique<Client>("127.0.0.1", served.pServer->Port(), served.key.publicKey, token));
		players.back()->Hold(served.content);
	}
	const auto welcomed = [&]
	{
		for (const std::unique_ptr<Client> &pPlayer : players)
			(void)pPlayer->Poll();
		return std::ranges::all_of(
		    players,
		    [](const std::unique_ptr<Client> &pPlayer) { return pPlayer->Welcomed().has_value(); });
	};
	REQUIRE(served.Pump(*players.front(), welcomed));
	CHECK(served.pServer->SessionCount() == kPlayers);
}


TEST_CASE("the world steps with no session, and a reconnect retries the request it never heard of")
{
	Served served;
	Client admin = served.Connect(served.admin);
	REQUIRE(served.Welcome(admin));
	const std::uint64_t sequence =
	    admin.Submit(Company::kProvision, Company::kVersion, Provision("Ada")).value();
	REQUIRE(served.Await(admin, sequence, Receipt::Status::Queued));
	admin.Disconnect();
	(void)admin.Poll(std::chrono::milliseconds{10});

	// No one is connected: the world steps, and its requests run, all the same.
	const std::uint64_t left = served.pSession->World().Clock().Step();
	for (int step = 0; step < 5; ++step)
	{
		served.pServer->Poll(std::chrono::milliseconds{1});
		served.Step();
	}
	CHECK(served.pSession->World().Clock().Step() == left + 5);

	Client again = served.Connect(served.admin);
	REQUIRE(served.Welcome(again));
	CHECK(again.Welcomed()->nextSequence == sequence + 1);
	REQUIRE(again.Retry(sequence, Company::kProvision, Company::kVersion, Provision("Ada")));
	CHECK(
	    served.Await(again, sequence, Receipt::Status::Completed).value().result == Result::Succeeded);
	served.Step();
	const Manifest::Query::Snapshot *pSeen = served.Current(again);
	REQUIRE(pSeen != nullptr);
	CHECK(pSeen->step == left + 6);

	// Provisioned once, though asked twice.
	CHECK(pSeen->companies.size() == 1);

	// The regions as the world has them, the governors' figures the administrator's (D-110).
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*served.pSession);
	CHECK_FALSE(pSeen->regions.empty());
	CHECK(
	    pSeen->regions ==
	    Manifest::Query::Observe(
	        served.pSession->World(), services.identities, {ActorKind::Administrator, "Host"})
	        .regions);
}


TEST_CASE(
    "a server restarted from its journal answers each client's retry once, and loses what it had not "
    "flushed")
{
	const Jettison::Test::Scratch scratch{"remote-world"};
	Served served;
	served.Serve(scratch.Directory());
	served.ProvisionPlayers();
	Client ada = served.Connect(served.ada);
	Client bea = served.Connect(served.bea);
	REQUIRE(served.Welcome(ada));
	REQUIRE(served.Welcome(bea));

	// A bid for copper at the highport, at a credit a tote, which crosses no ask and rests.
	const auto bid = [](Client &client, std::uint64_t sequence, std::uint32_t totes)
	{
		return client.Retry(
		    sequence, Manifest::Trade::kPlace, Manifest::Trade::kVersion,
		    Jettison::Serialise::BinaryArchive::Write(
		        Manifest::Trade::Place{
		            "VenueJorvik", "ItemCopper", Manifest::World::Side::Buy, totes, 1'000'000},
		        Jettison::Serialise::FormatVersion{Manifest::Trade::kVersion}));
	};

	// A bid each, run and flushed, as the flush interval writes them.
	const std::uint64_t kept = ada.Welcomed()->nextSequence;
	const std::uint64_t beaKept = bea.Welcomed()->nextSequence;
	REQUIRE(bid(ada, kept, 1));
	REQUIRE(bid(bea, beaKept, 1));
	REQUIRE(served.Await(ada, kept, Receipt::Status::Queued));
	REQUIRE(served.Await(bea, beaKept, Receipt::Status::Queued));
	served.Step();
	const Receipt ran = served.Await(ada, kept, Receipt::Status::Completed).value();
	REQUIRE(ran.result == Result::Succeeded);
	REQUIRE(served.Await(bea, beaKept, Receipt::Status::Completed).value().result == Result::Succeeded);
	served.pJournal->Flush();
	const std::uint64_t flushed = served.pSession->World().Clock().Step();

	// Since the flush, a second session of Ada's heard a bid complete and queued another, and Bea
	// queued one: the server then crashes.
	Client adaToo = served.Connect(served.ada);
	REQUIRE(served.Welcome(adaToo));
	REQUIRE(bid(adaToo, kept + 1, 2));
	REQUIRE(served.Await(adaToo, kept + 1, Receipt::Status::Queued));
	served.Step();
	REQUIRE(
	    served.Await(adaToo, kept + 1, Receipt::Status::Completed).value().result == Result::Succeeded);
	REQUIRE(bid(adaToo, kept + 2, 3));
	REQUIRE(bid(bea, beaKept + 1, 1));
	REQUIRE(served.Await(adaToo, kept + 2, Receipt::Status::Queued));
	REQUIRE(served.Await(bea, beaKept + 1, Receipt::Status::Queued));
	served.Serve(scratch.Directory());
	CHECK(served.pSession->World().Clock().Step() == flushed);

	// Each reconnects and is told the sequence after the last the journal kept.
	Client adaAgain = served.Connect(served.ada);
	Client adaAlso = served.Connect(served.ada);
	Client beaAgain = served.Connect(served.bea);
	REQUIRE(served.Welcome(adaAgain));
	REQUIRE(served.Welcome(adaAlso));
	REQUIRE(served.Welcome(beaAgain));
	CHECK(adaAgain.Welcomed()->nextSequence == kept + 1);
	CHECK(beaAgain.Welcomed()->nextSequence == beaKept + 1);

	// The bid the journal kept is answered as it ran, at its step, and not run again.
	REQUIRE(bid(adaAgain, kept, 1));
	const Receipt answered = served.Await(adaAgain, kept, Receipt::Status::Completed).value();
	CHECK(answered.result == Result::Succeeded);
	CHECK(answered.step == ran.step);
	CHECK(answered.order == ran.order);

	// What it lost is sent again in Ada's order, whichever session sent it: a later one first is a gap.
	REQUIRE(bid(adaAlso, kept + 2, 3));
	CHECK(
	    served.Await(adaAlso, kept + 2, Receipt::Status::Refused).value().result ==
	    Result::SequenceGap);
	REQUIRE(bid(adaAgain, kept + 1, 2));
	REQUIRE(served.Await(adaAgain, kept + 1, Receipt::Status::Queued));
	REQUIRE(bid(adaAlso, kept + 2, 3));
	REQUIRE(bid(beaAgain, beaKept + 1, 1));
	REQUIRE(served.Await(adaAlso, kept + 2, Receipt::Status::Queued));
	REQUIRE(served.Await(beaAgain, beaKept + 1, Receipt::Status::Queued));
	served.Step();
	CHECK(
	    served.Await(adaAgain, kept + 1, Receipt::Status::Completed).value().result ==
	    Result::Succeeded);
	CHECK(
	    served.Await(adaAlso, kept + 2, Receipt::Status::Completed).value().result ==
	    Result::Succeeded);
	CHECK(
	    served.Await(beaAgain, beaKept + 1, Receipt::Status::Completed).value().result ==
	    Result::Succeeded);

	// Each bid ran once, and each session sees its actor's world as it is.
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*served.pSession);
	for (Client *pClient : {&adaAgain, &adaAlso, &beaAgain})
	{
		const Manifest::Query::Snapshot *pSeen = served.Current(*pClient);
		REQUIRE(pSeen != nullptr);
		CHECK(
		    *pSeen == Manifest::Query::Observe(
		                  served.pSession->World(), services.identities,
		                  {ActorKind::Principal, pClient->Welcomed()->actorId}));
		CHECK(pSeen->companies.at(0).orders.size() == (pClient == &beaAgain ? 2U : 3U));
	}
}


TEST_CASE("a full queue answers QueueFull, and a flood past the inbound bound closes its session")
{
	Served served;
	Client admin = served.Connect(served.admin);
	REQUIRE(served.Welcome(admin));
	std::uint64_t last = 0;
	for (std::size_t request = 0; request <= Manifest::Command::kPendingPerActor; ++request)
		last = admin.Submit(Company::kProvision, Company::kVersion, Provision("Ada")).value();
	CHECK(served.Await(admin, last, Receipt::Status::Refused).value().result == Result::QueueFull);
	CHECK(served.Await(admin, last - 1, Receipt::Status::Queued).has_value());

	// Far more than a session may have waiting, sent before the server takes in any.
	Jettison::Net::Client flood = RawClient(served.pServer->Port(), served.key.publicKey, served.ada);
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
	while (!flood.Admitted() && std::chrono::steady_clock::now() < deadline)
	{
		served.pServer->Poll(std::chrono::milliseconds{1});
		(void)flood.Poll();
	}
	REQUIRE(flood.Admitted());
	for (int message = 0; message < 1000; ++message)
		(void)flood.Send(Jettison::Net::Channel::Reliable, 2, std::vector<std::byte>(3));
	(void)flood.Poll(std::chrono::milliseconds{50});
	std::optional<Reason> closed;
	while (!closed && std::chrono::steady_clock::now() < deadline + std::chrono::seconds{2})
	{
		served.pServer->Poll(std::chrono::milliseconds{1});
		for (const Jettison::Net::ClientEvent &event : flood.Poll())
			if (event.type == Jettison::Net::ClientEvent::Type::Closed)
				closed = event.reason;
	}
	CHECK(closed == Reason::InboundOverflow);
}


TEST_CASE("a view longer than the engine's default message arrives whole")
{
	using Jettison::Serialise::BinaryArchive;
	using Jettison::Serialise::FormatVersion;
	namespace Trade = Manifest::Trade;
	Served served{"trading"};
	served.ProvisionPlayers();
	Client ada = served.Connect(served.ada);
	REQUIRE(served.Welcome(ada));

	// Each bid rests, a credit a tote crossing no ask, and is a row of its company's view.
	constexpr std::size_t kBids = 24;
	std::uint64_t last = 0;
	for (std::size_t bid = 0; bid < kBids; ++bid)
		last = ada.Submit(
		              Trade::kPlace, Trade::kVersion,
		              BinaryArchive::Write(
		                  Trade::Place{
		                      "VenueKaupangr", "ItemFurs", Manifest::World::Side::Buy, 1, 1'000'000},
		                  FormatVersion{Trade::kVersion}))
		           .value();
	REQUIRE(served.Await(ada, last, Receipt::Status::Queued));
	served.Step();

	const Manifest::Query::Snapshot *pSeen = served.Current(ada);
	REQUIRE(pSeen != nullptr);
	REQUIRE(pSeen->companies.size() == 1);
	CHECK(pSeen->companies[0].orders.size() == kBids);
	CHECK(
	    BinaryArchive::Write(*pSeen, FormatVersion{kVersion}).size() >
	    Jettison::Net::Limits{}.maxMessageBytes);
}


TEST_CASE(
    "an outbox keeps what it sent until heard, and sends it again under its sequence on a reconnect")
{
	Served served;
	Outbox outbox;
	const auto hear = [&](Client &client)
	{
		for (const Reply &reply : served.replies[&client])
			outbox.Hear(reply);
		served.replies[&client].clear();
	};
	Client first = served.Connect(served.admin);
	CHECK_FALSE(outbox.Send(first, Company::kProvision, Company::kVersion, Provision("Ada")));
	CHECK(outbox.Kept().empty());
	REQUIRE(served.Welcome(first));
	CHECK(outbox.Welcome(first).empty());
	REQUIRE(outbox.Next() == 1);

	// A refusal is not kept, and the next request takes its sequence.
	const std::optional<Outbox::Sent> refused =
	    outbox.Send(first, "Manifest.Nothing", Company::kVersion, Provision("Ada"));
	REQUIRE(refused);
	CHECK(refused->sent);
	REQUIRE(served.Await(first, refused->sequence, Receipt::Status::Refused));
	hear(first);
	CHECK(outbox.Kept().empty());
	CHECK(outbox.Next() == refused->sequence);

	// Queued, and the connection lost before its completion is heard: kept, and dialled again.
	const std::optional<Outbox::Sent> provision =
	    outbox.Send(first, Company::kProvision, Company::kVersion, Provision("Ada"));
	REQUIRE(provision);
	CHECK(provision->sequence == 1);
	REQUIRE(served.Await(first, 1, Receipt::Status::Queued));
	hear(first);
	CHECK(outbox.Kept() == std::vector<std::uint64_t>{1});
	first.Disconnect();
	REQUIRE(served.Pump(first, [&] { return first.Closed().has_value(); }));
	CHECK(outbox.Redials(first));

	// On the next welcome it goes again under its own sequence, is answered as it ran, and the next
	// request follows it.
	Client second = served.Connect(served.admin);
	REQUIRE(served.Welcome(second));
	const std::vector<Outbox::Resent> resent = outbox.Welcome(second);
	REQUIRE(resent.size() == 1);
	CHECK(resent[0].sequence == 1);
	CHECK(resent[0].again);
	CHECK(outbox.Next() == 2);
	served.Step();
	REQUIRE(served.Await(second, 1, Receipt::Status::Completed));
	hear(second);
	CHECK(outbox.Kept().empty());

	// Given up, what it kept is dropped and nothing more is sent.
	REQUIRE(outbox.Send(second, Company::kProvision, Company::kVersion, Provision("Bea")));
	CHECK(outbox.Abandon() == std::vector<std::uint64_t>{2});
	CHECK_FALSE(outbox.Next());
	CHECK_FALSE(outbox.Send(second, Company::kProvision, Company::kVersion, Provision("Bea")));
}


TEST_CASE("an outbox refused with a later request in flight keeps the new ones that take its sequences")
{
	Served served;
	Outbox outbox;
	Client first = served.Connect(served.admin);
	REQUIRE(served.Welcome(first));
	(void)outbox.Welcome(first);
	std::vector<Reply> &heard = served.replies[&first];

	// 1 refused, and 2 sent before its refusal is heard, which the server then refuses as a gap.
	REQUIRE(outbox.Send(first, "Manifest.Nothing", Company::kVersion, Provision("Ada")));
	REQUIRE(outbox.Send(first, Company::kProvision, Company::kVersion, Provision("Cai")));
	REQUIRE(served.Await(first, 2, Receipt::Status::Refused));
	REQUIRE(heard.size() == 2);
	const Reply gap = heard[1];
	CHECK(gap.receipt.result == Result::SequenceGap);

	// The first refusal heard alone: two new requests take its sequence and the next.
	CHECK(outbox.Hear(heard[0]));
	heard.clear();
	const std::optional<Outbox::Sent> ada =
	    outbox.Send(first, Company::kProvision, Company::kVersion, Provision("Ada"));
	const std::optional<Outbox::Sent> bea =
	    outbox.Send(first, Company::kProvision, Company::kVersion, Provision("Bea"));
	REQUIRE(ada);
	REQUIRE(bea);
	CHECK(ada->sequence == 1);
	CHECK(bea->sequence == 2);

	// The late refusal answers the request refused as a gap, not the new one under its sequence, and
	// gives back no sequence.
	CHECK_FALSE(outbox.Hear(gap));
	CHECK(outbox.Kept() == std::vector<std::uint64_t>{1, 2});
	CHECK(outbox.Next() == 3);
	REQUIRE(served.Await(first, 2, Receipt::Status::Queued));
	for (const Reply &reply : heard)
	{
		CHECK(reply.receipt.status == Receipt::Status::Queued);
		CHECK(outbox.Hear(reply));
	}
	CHECK(outbox.Kept() == std::vector<std::uint64_t>{1, 2});

	// The connection lost before they run: both go again on the next and are heard complete.
	first.Disconnect();
	REQUIRE(served.Pump(first, [&] { return first.Closed().has_value(); }));
	Client second = served.Connect(served.admin);
	REQUIRE(served.Welcome(second));
	CHECK(outbox.Welcome(second).size() == 2);
	CHECK(outbox.Next() == 3);
	served.Step();
	REQUIRE(served.Await(second, 1, Receipt::Status::Completed));
	REQUIRE(served.Await(second, 2, Receipt::Status::Completed));
	for (const Reply &reply : served.replies[&second])
	{
		(void)outbox.Hear(reply);
		if (reply.receipt.status == Receipt::Status::Completed)
			CHECK(reply.receipt.result == Result::Succeeded);
	}
	CHECK(outbox.Kept().empty());
}


TEST_CASE("two sessions trading at once: a request after a conflict keeps the sequence it ran under")
{
	Served served;
	Client other = served.Connect(served.admin);
	Client own = served.Connect(served.admin);
	REQUIRE(served.Welcome(other));
	REQUIRE(served.Welcome(own));
	Outbox outbox;
	(void)outbox.Welcome(own);
	const auto provision = [](const std::string &principal) { return Provision(principal); };

	// The other session takes 1; this one sends two under 1 and 2 before it hears of it.
	REQUIRE(other.Submit(Company::kProvision, Company::kVersion, provision("Ada")) == 1);
	REQUIRE(served.Await(other, 1, Receipt::Status::Queued));
	REQUIRE(outbox.Send(own, Company::kProvision, Company::kVersion, provision("Bea")));
	REQUIRE(outbox.Send(own, Company::kProvision, Company::kVersion, provision("Cai")));
	const std::optional<Receipt> queued = served.Await(own, 2, Receipt::Status::Queued);
	REQUIRE(queued);
	std::vector<Reply> &heard = served.replies[&own];
	REQUIRE(heard.size() == 2);
	CHECK(heard[0].receipt.result == Result::RequestConflict);
	for (const Reply &reply : heard)
	{
		(void)outbox.Hear(reply);
		CHECK(outbox.Next() == 3);
	}

	// The same request again is another, not the first's answer.
	REQUIRE(outbox.Send(own, Company::kProvision, Company::kVersion, provision("Cai")));
	const std::optional<Receipt> again = served.Await(own, 3, Receipt::Status::Queued);
	REQUIRE(again);
	CHECK(again->order != queued->order);

	// And a client's own count the same: two conflicts, then one admitted, all sent unheard.
	CHECK(other.Submit(Company::kProvision, Company::kVersion, provision("Dee")) == 2);
	CHECK(other.Submit(Company::kProvision, Company::kVersion, provision("Eli")) == 3);
	CHECK(other.Submit(Company::kProvision, Company::kVersion, provision("Fay")) == 4);
	REQUIRE(served.Await(other, 4, Receipt::Status::Queued));
	CHECK(other.Submit(Company::kProvision, Company::kVersion, provision("Gus")) == 5);
	CHECK(served.Await(other, 5, Receipt::Status::Queued));
}


TEST_CASE("one of an actor's sessions steers its ship, and is sent its flight while it holds the helm")
{
	namespace Travel = Manifest::Travel;
	Served served{"trading"};
	served.ProvisionPlayers();
	Client first = served.Connect(served.ada);
	Client second = served.Connect(served.ada);
	REQUIRE(served.Welcome(first));
	REQUIRE(served.Welcome(second));
	CHECK(first.Welcomed()->scenario == "trading");
	served.Step();
	const Manifest::Query::Snapshot *pSeen = served.Current(first);
	REQUIRE(pSeen != nullptr);
	const std::string ship = pSeen->companies.at(0).ships.at(0).shipId;

	// A request sent from the session given, run by the next step: its answer.
	const auto answer =
	    [&](Client &client, std::string_view command, const std::vector<std::byte> &payload)
	{
		// Ada's sessions share her sequences, so one the other has used is answered as the other's
		// request, run already for the same content or RequestConflict, and the next is sent; a refusal
		// consumes none, so the last one's reply goes first.
		std::uint64_t sequence = 0;
		std::optional<Receipt> admitted;
		do
		{
			served.replies[&client].clear();
			sequence = client.Submit(command, Travel::kHelmVersion, payload).value();
			const auto heard = [&]() -> std::optional<Receipt>
			{
				for (const Reply &reply : served.replies[&client])
					if (reply.sequence == sequence)
						return reply.receipt;
				return std::nullopt;
			};
			REQUIRE(served.Pump(client, [&] { return heard().has_value(); }));
			admitted = heard();
		} while (admitted->status == Receipt::Status::Completed ||
		         admitted->result == Result::RequestConflict);
		if (admitted->status == Receipt::Status::Refused)
			return admitted->result;
		served.Step();
		return served.Await(client, sequence, Receipt::Status::Completed).value().result;
	};
	const Travel::Fly ahead{ship, {0, 0, -127}, {}, true, "VenueKaupangr"};

	// No session flies a ship whose helm no one holds, and none is sent its flight.
	CHECK(answer(first, Travel::kFly, Helmed(ahead)) == Result::NotAuthorised);
	CHECK(first.TakeFlights().empty());

	// The first takes the helm and steers; the second still watches, and is refused what steers.
	CHECK(answer(first, Travel::kHelm, Helmed(Travel::Helm{ship, true})) == Result::Succeeded);
	CHECK(answer(second, Travel::kFly, Helmed(ahead)) == Result::NotAuthorised);
	CHECK(answer(second, Travel::kUndock, Helmed(Travel::Undock{ship})) == Result::NotAuthorised);
	CHECK(answer(second, Travel::kGear, Helmed(Travel::Gear{ship, false})) == Result::NotAuthorised);
	CHECK(answer(second, Travel::kHelm, Helmed(Travel::Helm{ship, false})) == Result::NotAuthorised);
	CHECK(answer(first, Travel::kFly, Helmed(ahead)) == Result::Succeeded);

	// Its flight at the step, by its ship's ID: docked at Phestos, in its station's frame, its controls
	// as the server took them, and the ships about it nearest first, its own not among them.
	// One is due once a twentieth of a second has passed since the last.
	std::this_thread::sleep_for(std::chrono::milliseconds{60});
	served.Step();
	const std::uint64_t step = served.pSession->World().Clock().Step();
	std::optional<Flight> newest;
	REQUIRE(served.Pump(
	    first,
	    [&]
	    {
		    for (Flight &each : first.TakeFlights())
			    newest = std::move(each);
		    return newest && newest->step == step;
	    }));
	const Flight &flight = *newest;
	CHECK(flight.steers);
	CHECK(flight.ship.shipId == ship);
	CHECK(flight.frame == "VenueKaupangr");
	REQUIRE(flight.docking);
	CHECK(flight.docking->stage == Jettison::Dock::Stage::Docked);
	CHECK(flight.docking->berth > 0);
	CHECK(flight.docking->state == Jettison::Dock::BerthState::Holding);
	CHECK(flight.linear.z == doctest::Approx(-1.0));
	CHECK(flight.assist);
	CHECK(flight.referenceVenueId == "VenueKaupangr");
	const entt::registry &registry = served.pSession->World().Registry();
	for (const auto [station, platform, rails] :
	     registry.view<const Jettison::Dock::Platform, const Jettison::Physics::OnRails>().each())
		if (rails.body == flight.frame)
		{
			REQUIRE(flight.berths.size() == platform.berths.size());
			for (std::size_t index = 0; index < platform.berths.size(); ++index)
				CHECK(
				    flight.berths[index] ==
				    registry.get<Jettison::Dock::Berth>(platform.berths[index]).state);
		}
	REQUIRE(flight.docking->berth <= flight.berths.size());
	CHECK(flight.berths[flight.docking->berth - 1] == Jettison::Dock::BerthState::Holding);
	CHECK(std::ranges::count(flight.berths, Jettison::Dock::BerthState::Free) > 0);
	REQUIRE_FALSE(flight.near.empty());
	CHECK(flight.near.size() <= kMostNearShips);
	double nearer = 0.0;
	for (const ShipMotion &other : flight.near)
	{
		CHECK(other.shipId != ship);
		const double metres = glm::distance(other.transform.position, flight.ship.transform.position);
		CHECK(metres <= kNearMetres);
		CHECK(metres >= nearer);
		nearer = metres;
	}

	// The second, watching, is sent the same flights, each saying another session steers.
	const auto newestOf = [&](Client &client, std::uint64_t from)
	{
		std::optional<Flight> found;
		REQUIRE(served.Pump(
		    client,
		    [&]
		    {
			    for (Flight &each : client.TakeFlights())
				    if (each.step >= from)
					    found = std::move(each);
			    return found.has_value();
		    }));
		return *found;
	};
	CHECK_FALSE(newestOf(second, step).steers);

	// A take that fails as it runs takes nothing from the first.
	CHECK(
	    answer(second, Travel::kHelm, Helmed(Travel::Helm{"ShipNone", true})) == Result::UnknownTarget);
	CHECK(answer(first, Travel::kFly, Helmed(ahead)) == Result::Succeeded);
	std::this_thread::sleep_for(std::chrono::milliseconds{60});
	served.Step();
	const std::uint64_t failed = served.pSession->World().Clock().Step();
	CHECK(newestOf(first, failed).steers);
	CHECK_FALSE(newestOf(second, failed).steers);

	// Flights a client does not take go with the next poll.
	for (int ignored = 0; ignored < 3; ++ignored)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds{60});
		served.Step();
		served.pServer->Poll(std::chrono::milliseconds{5});
		(void)second.Poll(std::chrono::milliseconds{20});
	}
	while (!second.TakeFlights().empty())
		(void)second.Poll(std::chrono::milliseconds{20});
	served.Step();
	std::this_thread::sleep_for(std::chrono::milliseconds{60});
	served.Step();
	served.pServer->Poll(std::chrono::milliseconds{5});
	(void)second.Poll(std::chrono::milliseconds{20});
	(void)second.Poll();
	CHECK(second.TakeFlights().empty());

	// Taking the helm again from the second makes it the one that steers, and the first watches.
	CHECK(answer(second, Travel::kHelm, Helmed(Travel::Helm{ship, true})) == Result::Succeeded);
	CHECK(answer(first, Travel::kFly, Helmed(ahead)) == Result::NotAuthorised);
	CHECK(answer(second, Travel::kFly, Helmed(ahead)) == Result::Succeeded);
	std::this_thread::sleep_for(std::chrono::milliseconds{60});
	served.Step();
	const std::uint64_t handed = served.pSession->World().Clock().Step();
	CHECK_FALSE(newestOf(first, handed).steers);
	CHECK(newestOf(second, handed).steers);

	// Sold from under its pilot at a dry dock (L48), it is flown and streamed no more, and the
	// company's next ship is the one both sessions are shown and fly.
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*served.pSession);
	entt::registry &world = served.pSession->World().Registry();
	using Manifest::World::Kind;
	world.get<Manifest::World::Systems>(services.identities.Find(Kind::Market, "VenueKaupangr"))
	    .fitted.push_back({"SkillYardDrydock", 1});
	world.get<Manifest::World::Account>(services.identities.Find(Kind::CompanyAccount, "Company1"))
	    .balance = 60'000;
	CHECK(
	    answer(
	        second, Company::kBuyShip,
	        Helmed(Company::BuyShip{"VenueKaupangr", "HullLoneTraderStarter", 60'000})) ==
	    Result::Succeeded);
	CHECK(answer(second, Company::kSellShip, Helmed(Company::SellShip{ship})) == Result::Succeeded);
	const std::uint64_t sold = served.pSession->World().Clock().Step();
	CHECK(answer(second, Travel::kFly, Helmed(ahead)) != Result::Succeeded);
	const auto shown = [&first] { return first.Latest()->companies.at(0).ships; };
	REQUIRE(served.Pump(
	    first,
	    [&]
	    {
		    served.Step();
		    return shown().size() == 1 && shown().front().shipId != ship;
	    }));
	const std::string next = shown().front().shipId;
	for (const Flight &flown : first.TakeFlights())
		CHECK(flown.step < sold);
	CHECK(answer(first, Travel::kHelm, Helmed(Travel::Helm{next, true})) == Result::Succeeded);
	std::this_thread::sleep_for(std::chrono::milliseconds{60});
	served.Step();
	CHECK(newestOf(first, served.pSession->World().Clock().Step()).ship.shipId == next);
}


TEST_CASE("a steering request retried after another session took the helm is answered as it ran")
{
	namespace Travel = Manifest::Travel;
	Served served{"trading"};
	served.ProvisionPlayers();
	Client first = served.Connect(served.ada);
	REQUIRE(served.Welcome(first));
	served.Step();
	const Manifest::Query::Snapshot *pSeen = served.Current(first);
	REQUIRE(pSeen != nullptr);
	const std::string ship = pSeen->companies.at(0).ships.at(0).shipId;

	// A request sent from the session given and run by the next step: its sequence and result.
	const auto run =
	    [&](Client &client, std::string_view command, const std::vector<std::byte> &payload)
	{
		const std::uint64_t sequence = client.Submit(command, Travel::kHelmVersion, payload).value();
		REQUIRE(served.Await(client, sequence, Receipt::Status::Queued));
		served.Step();
		return std::pair{sequence, served.Await(client, sequence, Receipt::Status::Completed)->result};
	};
	REQUIRE(run(first, Travel::kHelm, Helmed(Travel::Helm{ship, true})).second == Result::Succeeded);
	const std::vector<std::byte> undock = Helmed(Travel::Undock{ship});
	const auto [undocked, result] = run(first, Travel::kUndock, undock);

	// The first lost as if before it heard the Undock complete, and the second takes the helm.
	first.Disconnect();
	REQUIRE(served.Pump(first, [&] { return first.Closed().has_value(); }));
	Client second = served.Connect(served.ada);
	REQUIRE(served.Welcome(second));
	REQUIRE(run(second, Travel::kHelm, Helmed(Travel::Helm{ship, true})).second == Result::Succeeded);

	// The first back: its Undock sent again is answered as it ran, not refused for the steering.
	Client third = served.Connect(served.ada);
	REQUIRE(served.Welcome(third));
	REQUIRE(third.Retry(undocked, Travel::kUndock, Travel::kHelmVersion, undock));
	const std::optional<Receipt> again = served.Await(third, undocked, Receipt::Status::Completed);
	REQUIRE(again);
	CHECK(again->result == result);

	// A retry of the second's queued Fly is answered queued and takes no steering: a new Fly from the
	// third is refused, and the second's next is not.
	const std::vector<std::byte> ahead =
	    Helmed(Travel::Fly{ship, {0, 0, -127}, {}, true, "VenueKaupangr"});
	const std::uint64_t flown = second.Submit(Travel::kFly, Travel::kHelmVersion, ahead).value();
	REQUIRE(served.Await(second, flown, Receipt::Status::Queued));
	REQUIRE(third.Retry(flown, Travel::kFly, Travel::kHelmVersion, ahead));
	CHECK(served.Await(third, flown, Receipt::Status::Queued));
	REQUIRE(third.Retry(flown + 1, Travel::kFly, Travel::kHelmVersion, ahead));
	const std::optional<Receipt> refused = served.Await(third, flown + 1, Receipt::Status::Refused);
	REQUIRE(refused);
	CHECK(refused->result == Result::NotAuthorised);
	CHECK(run(second, Travel::kFly, ahead).second == Result::Succeeded);
}


TEST_CASE("a pilot silent or late never holds back the server's steps")
{
	namespace Travel = Manifest::Travel;
	using namespace std::chrono_literals;
	Served served{"trading"};
	served.ProvisionPlayers();
	Jettison::Sim::SimWorld &world = served.pSession->World();

	// Ada's client 150 ms from the server each way.
	Client lagging{
	    "127.0.0.1", served.pServer->Port(), served.key.publicKey, served.ada,
	    Jettison::Net::SimulatedConditions{150ms, 0ms, 0.0, 1}};
	REQUIRE(served.Welcome(lagging));
	served.Step();
	const Manifest::Query::Snapshot *pSeen = served.Current(lagging);
	REQUIRE(pSeen != nullptr);
	const std::string ship = pSeen->companies.at(0).ships.at(0).shipId;

	// The server steps every sixtieth of a second, as its loop does, until the reply arrives: the step
	// its request ran at, and the steps it took.
	const auto stepped = [&](std::string_view command, const std::vector<std::byte> &payload)
	{
		const std::uint64_t sequence = lagging.Submit(command, Travel::kHelmVersion, payload).value();
		const std::uint64_t from = world.Clock().Step();
		std::uint64_t steps = 0;
		std::optional<Receipt> completed;
		for (; !completed && steps < 120; ++steps)
		{
			served.pServer->Poll(0ms);
			served.Step();
			for (const Reply &reply : lagging.Poll())
				if (reply.sequence == sequence && reply.receipt.status == Receipt::Status::Completed)
					completed = reply.receipt;
			std::this_thread::sleep_for(16ms);
		}
		REQUIRE(completed);
		CHECK(world.Clock().Step() == from + steps);
		return std::pair{completed->step - from, completed->result};
	};
	CHECK(stepped(Travel::kHelm, Helmed(Travel::Helm{ship, true})).second == Result::Succeeded);

	// A Fly runs at the step it arrives, never back-dated: 150 ms on, nine steps or more.
	const auto [late, result] =
	    stepped(Travel::kFly, Helmed(Travel::Fly{ship, {0, 1, 0}, {}, true, "VenueKaupangr"}));
	CHECK(result == Result::Succeeded);
	CHECK(late >= 9);

	// Silent, the pilot holds nothing: the world steps on, and the helm's lease runs out.
	const std::uint64_t lease =
	    Jettison::Time::StepsFor(
	        Travel::kHelmLeaseSeconds, world.FixedStep(), Jettison::Time::StepRounding::Up)
	        .value();
	const std::uint64_t from = world.Clock().Step();
	for (std::uint64_t step = 0; step <= lease; ++step)
	{
		served.pServer->Poll(0ms);
		served.Step();
	}
	CHECK(world.Clock().Step() == from + lease + 1);
	CHECK(world.Registry().view<Jettison::Sim::Helm>().empty());
}
