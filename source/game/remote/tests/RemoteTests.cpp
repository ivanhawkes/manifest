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
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include <jettison/core/FileLock.h>
#include <jettison/host/WorldContent.h>
#include <jettison/net/Client.h>
#include <jettison/net/Key.h>
#include <jettison/net/Token.h>
#include <jettison/serialise/Archive.h>

#include <manifest/command/Request.h>
#include <manifest/company/Company.h>
#include <manifest/host/Journal.h>
#include <manifest/host/Start.h>
#include <manifest/host/WorldDirectory.h>
#include <manifest/remote/Client.h>
#include <manifest/remote/Keys.h>
#include <manifest/remote/Server.h>
#include <manifest/remote/Tokens.h>
#include <manifest/trade/Trade.h>
#include <manifest/world/State.h>

using namespace Manifest::Remote;
using Jettison::Net::Reason;
using Manifest::Command::ActorKind;
using Manifest::Command::Receipt;
using Manifest::Command::Result;
namespace Company = Manifest::Company;

namespace
{
std::vector<std::byte> Provision(const std::string &principal);


std::vector<std::byte> Load(std::uint32_t quantity)
{
	return Jettison::Serialise::BinaryArchive::Write(
	    Company::Move{"Ship1", "VenueJorvik", "ItemCopper", quantity},
	    Jettison::Serialise::FormatVersion{Company::kVersion});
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


// A hosted world, with a home region for each of two players, served on an ephemeral loopback port with
// the key its clients pin, its operator having issued a token to Ada, to Bea and to an administrator.
struct Served
{
	explicit Served(const std::string &scenario = "governance")
	    : pSession{Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, scenario})},
	      content{Jettison::Host::DescribeWorldContent(pSession->Files())}
	{
		Write();
		WriteServerKey(keyFile.Path(), key.secretKey);
		pServer = std::make_unique<Server>(*pSession, tokens.Path(), keyFile.Path());
	}


	void Write()
	{
		WriteTokens(
		    tokens.Path(),
		    {{{Jettison::Net::DigestToken(ada), ActorKind::Principal, "Ada"},
		      {Jettison::Net::DigestToken(bea), ActorKind::Principal, "Bea"},
		      {Jettison::Net::DigestToken(admin), ActorKind::Administrator, "Operator"}}});
	}


	Client Connect(const std::string &token) const
	{
		return {"127.0.0.1", pServer->Port(), key.publicKey, token};
	}


	// Both ends polled until done holds, for at most two seconds, the client holding the server's own
	// world content; the client's replies kept.
	bool Pump(Client &client, const std::function<bool()> &done)
	{
		client.Hold(content);
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
		while (!done())
		{
			if (std::chrono::steady_clock::now() > deadline)
				return false;
			pServer->Poll(std::chrono::milliseconds{1});
			for (Reply &reply : client.Poll())
				replies[&client].push_back(reply);
		}
		return true;
	}


	bool Welcome(Client &client)
	{
		return Pump(client, [&] { return client.Welcomed().has_value() || client.Closed(); }) &&
		       client.Welcomed().has_value();
	}


	// The reply to the sequence with the status, once it arrives.
	std::optional<Receipt> Await(Client &client, std::uint64_t sequence, Receipt::Status status)
	{
		std::optional<Receipt> found;
		Pump(
		    client,
		    [&]
		    {
			    for (const Reply &reply : replies[&client])
				    if (reply.sequence == sequence && reply.receipt.status == status)
					    found = reply.receipt;
			    return found.has_value();
		    });
		return found;
	}


	void Step()
	{
		if (pJournal)
			pJournal->Advance(pSession->World(), 1);
		else
			pSession->World().Step();
		pServer->Publish();
	}


	// Serves the world in the directory through its journal, as the dedicated server does: made there,
	// or recovered from what the journal holds. What served before goes as a crash leaves it, nothing
	// flushed or stopped, and the replies its clients heard with it.
	void Serve(const std::filesystem::path &root)
	{
		pServer.reset();
		pJournal.reset();
		directory.reset();
		replies.clear();
		pSession = Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "governance"});
		directory.emplace(Manifest::Host::OpenWorldDirectory(root));
		pJournal = std::make_unique<Manifest::Host::Journal>(
		    *directory, Manifest::Host::RunningIdentity(*pSession));
		pJournal->Recover(pSession->World());
		pServer = std::make_unique<Server>(*pSession, tokens.Path(), keyFile.Path());
	}


	// The client's snapshot of the world as it now is, once it arrives.
	const Manifest::Query::Snapshot *Current(Client &client)
	{
		const std::uint64_t step = pSession->World().Clock().Step();
		const bool arrived =
		    Pump(client, [&] { return client.Latest().has_value() && client.Latest()->step == step; });
		return arrived ? &*client.Latest() : nullptr;
	}


	// The administrator provisions Ada's and Bea's companies.
	void ProvisionPlayers()
	{
		Client operatorClient = Connect(admin);
		REQUIRE(Welcome(operatorClient));
		const std::uint64_t forAda =
		    operatorClient.Submit(Company::kProvision, Company::kVersion, Provision("Ada")).value();
		const std::uint64_t forBea =
		    operatorClient.Submit(Company::kProvision, Company::kVersion, Provision("Bea")).value();
		REQUIRE(Await(operatorClient, forBea, Receipt::Status::Queued));
		Step();
		REQUIRE(Await(operatorClient, forAda, Receipt::Status::Completed));
		REQUIRE(Await(operatorClient, forBea, Receipt::Status::Completed));
		replies.clear();
	}

	std::string ada = Jettison::Net::GenerateToken();
	std::string bea = Jettison::Net::GenerateToken();
	std::string admin = Jettison::Net::GenerateToken();
	Manifest::Test::TempFile tokens{"", ".tokens.yaml"};
	Jettison::Net::ServerKey key = Jettison::Net::GenerateServerKey();
	Manifest::Test::TempFile keyFile{"", ".key"};
	std::unique_ptr<Jettison::Host::Session> pSession;
	Jettison::Host::WorldContent content;
	std::optional<Manifest::Host::WorldDirectory> directory;
	std::unique_ptr<Manifest::Host::Journal> pJournal;
	std::unique_ptr<Server> pServer;

	// Each client's, as they arrived.
	std::map<const Client *, std::vector<Reply>> replies;
};


std::vector<std::byte> Provision(const std::string &principal)
{
	return Jettison::Serialise::BinaryArchive::Write(
	    Company::Provision{principal, principal, principal + " Freight", "Kestrel"},
	    Jettison::Serialise::FormatVersion{Company::kVersion});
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


TEST_CASE("a snapshot crosses the wire whole, its policies, jobs, bids and tenders with the rest")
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
	World::Tender tender;
	tender.regionId = "RegionGlaukosEast";
	tender.itemId = "ItemCopper";
	tender.totes = 3;
	tender.budget = 500;
	Query::Snapshot snapshot;
	snapshot.step = 7;
	snapshot.companies = {company};
	snapshot.tenders = {{"Tender1", tender}};
	snapshot.tendersAt = "VenueJorvik";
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
	        [](const std::string &digest) { return digest.find("ada") != std::string::npos; }));
	CHECK(Banned(file, " ADA "));
	CHECK(Banned(file, "Ada@Example.org"));
	CHECK_THROWS_AS(Issue(file, kPlayer, "Ada", "other@example.org"), std::invalid_argument);
	CHECK_THROWS_AS(Issue(file, kPlayer, "Cyd", "ada@example.org"), std::invalid_argument);

	// Deleted unbanned: no ban more.
	Delete(file, "Bea", false);
	CHECK(file.banned.size() == 2);
	CHECK(file.retired == std::vector<std::string>{"Ada", "Bea"});
	CHECK_THROWS_AS(Delete(file, "Bea", false), std::invalid_argument);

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
	const Manifest::Test::TempFile file{"version: 1\nport: 47720\nconnectionsPerAddress: 0\n"};
	const ServerSettings settings = ReadServerSettings(file.Path());
	CHECK(settings.port == 47720);
	CHECK(settings.connectionsPerAddress == 0);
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
	CHECK(player.Closed() == Reason::Revoked);
	Client locked = served.Connect(served.ada);
	CHECK_FALSE(served.Welcome(locked));
	CHECK(locked.Closed() == Reason::BadCredential);
	EditTokens(served.tokens.Path(), [](TokenFile &file) { Lock(file, "Ada", false); });
	Client unlocked = served.Connect(served.ada);
	REQUIRE(served.Welcome(unlocked));

	// Deleted: closed, and as the next step runs she is the world's own, her ship on autopilot.
	EditTokens(served.tokens.Path(), [](TokenFile &file) { Delete(file, "Ada", false); });
	CHECK(served.Pump(unlocked, [&] { return unlocked.Closed().has_value(); }));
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

	Client first = served.Connect(served.ada);
	Client second = served.Connect(served.ada);
	Client third = served.Connect(served.ada);
	REQUIRE(served.Welcome(first));
	REQUIRE(served.Welcome(second));
	REQUIRE(served.Welcome(third));
	Client fourth = served.Connect(served.ada);
	CHECK_FALSE(served.Welcome(fourth));
	CHECK(fourth.Closed() == Reason::ServerFull);

	// The cap is each actor's, not the server's.
	Client bea = served.Connect(served.bea);
	REQUIRE(served.Welcome(bea));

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
	struct Scratch
	{
		std::filesystem::path root{
		    std::filesystem::temp_directory_path() /
		    std::format("manifest-remote-world-{}", std::random_device{}())};

		~Scratch()
		{
			std::error_code ignored;
			std::filesystem::remove_all(root, ignored);
		}
	} const scratch;
	Served served;
	served.Serve(scratch.root);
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
	served.Serve(scratch.root);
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
