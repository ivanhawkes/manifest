#include "TestHelpers.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/host/Session.h>
#include <jettison/host/WorldContent.h>
#include <jettison/net/Key.h>
#include <jettison/net/Token.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/client/ClientModel.h>
#include <manifest/host/Start.h>
#include <manifest/remote/Keys.h>
#include <manifest/remote/Server.h>
#include <manifest/remote/Tokens.h>

using Manifest::Client::ClientModel;
using Manifest::Command::Receipt;
using Manifest::Command::Result;

namespace
{
// The staged content with the Manifest mode's cruise taken out, so the ship cruises by the power law
// (D-088): Phestos to Briseis in minutes of simulation rather than days, as the console's slice does.
class CompressedContent
{
  public:
	CompressedContent()
	{
		std::filesystem::remove_all(m_directory);
		std::filesystem::copy(
		    MANIFEST_MOD_DIRECTORY, m_directory, std::filesystem::copy_options::recursive);
		const std::filesystem::path mode = m_directory / "defs" / "game-modes" / "manifest.yaml";
		std::ifstream in{mode};
		std::string kept;
		bool cruise = false;
		for (std::string line; std::getline(in, line);)
		{
			cruise = line.starts_with("cruise:") || (cruise && line.starts_with(' '));
			if (!cruise)
				kept += line + "\n";
		}
		in.close();
		std::ofstream{mode} << kept;
	}


	~CompressedContent()
	{
		std::error_code ignored;
		std::filesystem::remove_all(m_directory, ignored);
	}


	CompressedContent(const CompressedContent &) = delete;


	CompressedContent &operator=(const CompressedContent &) = delete;


	std::filesystem::path Path() const
	{
		return m_directory;
	}

  private:
	Manifest::Test::TempFile m_marker{""};
	std::filesystem::path m_directory{m_marker.Path() + "-content"};
};


// The request just sent run by the next step, and its answer.
Result Answer(ClientModel &model, Jettison::Sim::SimWorld &world, const Receipt &receipt)
{
	REQUIRE(receipt.status == Receipt::Status::Queued);
	CHECK(model.Waiting());
	world.Step();
	model.Refresh();
	REQUIRE_FALSE(model.Waiting());
	REQUIRE(model.LastResult());
	return *model.LastResult();
}
} // namespace


TEST_CASE(
    "The client's model plays the first loop: furs bought at Phestos, flown to Briseis and sold there")
{
	const CompressedContent content;
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({content.Path(), {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	ClientModel model{world, Manifest::Host::HostedServices(*session)};
	CHECK_FALSE(model.View().provisioned);
	CHECK(model.View().day == 1);
	CHECK(model.View().minutes == 0);

	// The start screen's provisioning names the player and the ship, a nameless ship refused as it
	// runs, and a second is refused before it is sent.
	CHECK(Answer(model, world, model.Provision("Ada", "Ada Co", " ")) == Result::NameEmpty);
	CHECK_FALSE(model.View().provisioned);
	CHECK(Answer(model, world, model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	CHECK(model.Principal() == "Ada");
	CHECK(model.Provision("Ada", "Ada Co", "Kestrel").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::AlreadyProvisioned);
	const Manifest::Client::Screen &view = model.View();
	REQUIRE(view.provisioned);
	CHECK(view.companyName == "Ada Co");
	REQUIRE(view.ships.size() == 1);
	CHECK(view.ships.front().displayName == "Kestrel");
	CHECK(view.ships.front().dockedAt == "VenueKaupangr");
	CHECK(view.venueId == "VenueKaupangr");
	CHECK(view.live);
	const auto knows = [&view](std::string_view venue)
	{ return std::ranges::find(view.destinations, venue) != view.destinations.end(); };
	CHECK(knows("VenueBreidablik"));
	CHECK_FALSE(knows("VenueKaupangr"));
	const std::int64_t starting = view.credits;

	// Two totes bought at the asks the market screen shows, then loaded.
	const auto furs = [&model]
	{
		const auto &goods = model.View().goods;
		const auto good = std::ranges::find(goods, "ItemFurs", &Manifest::Client::GoodRow::itemId);
		REQUIRE(good != goods.end());
		return *good;
	};
	CHECK(furs().ask > 0.0);
	const std::int64_t ask = furs().askRaw;
	CHECK(Answer(model, world, model.Buy("ItemFurs")) == Result::Succeeded);
	CHECK(Answer(model, world, model.Buy("ItemFurs")) == Result::Succeeded);
	CHECK(furs().held == 2);
	CHECK(view.credits < starting - 2 * (ask / 1'000'000));
	CHECK(Answer(model, world, model.Load("ItemFurs")) == Result::Succeeded);
	CHECK(furs().held == 0);
	CHECK(furs().aboard == 2);
	CHECK(view.ships.front().aboard == 2);
	const std::int64_t bought = view.credits;

	// The journey's settings are kept within their bounds; with fast-forward off nothing is passed.
	model.SetThrust(0);
	CHECK(view.thrustPercent == 1);
	model.SetThrust(100);
	model.SetAcceleration(0);
	CHECK(view.accelerationTenths == 1);
	model.SetAcceleration(10);
	CHECK(Answer(model, world, model.Travel("VenueBreidablik")) == Result::Succeeded);
	CHECK(model.UnderWay());
	CHECK(view.ships.front().underWay);
	CHECK(view.ships.front().destination == "VenueBreidablik");
	model.SetFastForward(false);
	CHECK(model.FastForward(std::chrono::seconds{1}) == 0);

	// Fast-forward passes the journey's steps a budget at a time, to its end.
	model.SetFastForward(true);
	std::uint64_t passed = 0;
	for (int frame = 0; frame < 10'000 && model.UnderWay(); ++frame)
		passed += model.FastForward(std::chrono::milliseconds{50});
	CHECK_FALSE(model.UnderWay());
	CHECK(passed > 0);
	model.Refresh();
	CHECK(view.ships.front().dockedAt == "VenueBreidablik");
	CHECK(view.ships.front().leg == "Arrived");
	CHECK(view.venueId == "VenueBreidablik");
	CHECK(view.live);
	CHECK(knows("VenueKaupangr"));
	CHECK_FALSE(knows("VenueBreidablik"));
	CHECK(model.FastForward(std::chrono::seconds{1}) == 0);

	// Unloaded and sold a tote at a time at the bid, for more than they cost.
	CHECK(Answer(model, world, model.Unload("ItemFurs")) == Result::Succeeded);
	CHECK(furs().held == 2);
	CHECK(Answer(model, world, model.Sell("ItemFurs")) == Result::Succeeded);
	CHECK(Answer(model, world, model.Sell("ItemFurs")) == Result::Succeeded);
	CHECK(furs().held == 0);
	CHECK(view.credits > bought);

	// An order that is not there is answered as the world answers it; the service is answered too.
	CHECK(Answer(model, world, model.Cancel("Order999999")) == Result::UnknownTarget);
	CHECK(view.orders.empty());
	CHECK(Answer(model, world, model.SetRefuel(true)) == Result::Succeeded);
	CHECK(Answer(model, world, model.SetAutopilot(true)) == Result::Succeeded);
	CHECK(model.Snapshot().companies.at(0).ships.at(0).policy.value().enabled);
	CHECK(Answer(model, world, model.SetAutopilot(false)) == Result::Succeeded);
	(void)Answer(model, world, model.Refill());
	(void)Answer(model, world, model.Replace());
	CHECK(view.ships.front().oxygen > 0);
	CHECK(view.ships.front().reactionMassMost >= view.ships.front().reactionMass);

	// A save's section restores the player and the journey's settings into a model of the same world.
	model.SetThrust(40);
	model.SetAcceleration(5);
	model.SetFastForward(false);
	const Manifest::Client::ClientState state = model.State();
	CHECK(Manifest::Client::ReadState(Manifest::Client::WriteState(state)) == state);
	ClientModel restored{world, Manifest::Host::HostedServices(*session)};
	restored.Restore(state);
	CHECK(restored.View() == model.View());
	CHECK_THROWS_AS(
	    (void)Manifest::Client::ReadState(std::vector<std::byte>{std::byte{1}}),
	    Jettison::Serialise::FormatError);
}


TEST_CASE("The client's model shows a market's open tenders while its screen is shown")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "governance"});
	Jettison::Sim::SimWorld &world = session->World();
	ClientModel model{world, Manifest::Host::HostedServices(*session)};
	CHECK(Answer(model, world, model.Provision("Ada", "Ada Co", "Kestrel")) == Result::Succeeded);
	const Manifest::Client::Screen &view = model.View();
	CHECK(view.venueId == "VenueJorvik");
	CHECK_FALSE(view.tendersKnown);
	CHECK(view.tenders.empty());

	// Glaukos East's AI tendered its project's copper and tin as the world started, a day to bid.
	model.WatchMarket(true);
	model.Refresh();
	CHECK(view.tendersKnown);
	REQUIRE(view.tenders.size() == 2);
	CHECK(view.tenders[0].itemId == "ItemCopper");
	CHECK(view.tenders[0].totes == 9);
	CHECK(view.tenders[0].budget > 0);
	CHECK(view.tenders[0].hoursLeft == 24);
	CHECK(view.tenders[0].deliveryDays == 14);
	model.WatchMarket(false);
	model.Refresh();
	CHECK(view.tenders.empty());
}


TEST_CASE("The client's model refuses an action with nothing to act on before it is sent")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	ClientModel model{session->World(), Manifest::Host::HostedServices(*session)};
	CHECK(model.Buy("ItemFurs").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::NotDocked);
	CHECK(model.Travel("VenueBreidablik").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::UnknownTarget);
	CHECK_FALSE(model.UnderWay());

	// A name the world does not have sends nothing it admits.
	model.SetPrincipal("Nobody");
	CHECK_FALSE(model.View().provisioned);
	CHECK(model.Cancel("Order1").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::NotAuthorised);
}


TEST_CASE("The client's model plays on a server: the player founds their company and buys a tote")
{
	const std::string token = Jettison::Net::GenerateToken();
	const Manifest::Test::TempFile tokens{"", ".tokens.yaml"};
	Manifest::Remote::WriteTokens(
	    tokens.Path(),
	    {{{Jettison::Net::DigestToken(token), Manifest::Command::ActorKind::Principal, "Ada"}}});
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	const Jettison::Net::ServerKey key = Jettison::Net::GenerateServerKey();
	const Manifest::Test::TempFile keyFile{"", ".key"};
	Manifest::Remote::WriteServerKey(keyFile.Path(), key.secretKey);
	std::optional<Manifest::Remote::Server> server;
	server.emplace(*session, tokens.Path(), keyFile.Path());
	Manifest::Remote::Client remote{"127.0.0.1", server->Port(), key.publicKey, token};
	remote.Hold(Jettison::Host::DescribeWorldContent(session->Files()));
	ClientModel model{remote};
	CHECK(model.View().connected);

	// Before the welcome nothing is sent.
	CHECK(model.Provision("Ada", "Ada Freight", "Kestrel").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::NotAuthorised);

	// Both ends polled and the server's world stepped, as its loop does, until it holds.
	const auto until = [&](auto done)
	{
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
		while (!done() && std::chrono::steady_clock::now() < deadline)
		{
			server->Poll(std::chrono::milliseconds{1});
			session->World().Step();
			server->Publish();
			model.Refresh();
		}
		return done();
	};
	REQUIRE(until([&] { return model.Principal() == "Ada"; }));

	// The principal is the token's, whatever the start screen names; the ship's name crosses the
	// network as it was typed, a Japanese one included.
	CHECK(model.Provision("Someone", "Ada Freight", "暁丸").status == Receipt::Status::Queued);
	REQUIRE(until([&] { return !model.Waiting(); }));
	CHECK(model.LastResult() == Result::Succeeded);
	REQUIRE(until([&] { return model.View().provisioned; }));
	CHECK(model.View().companyName == "Ada Freight");
	REQUIRE(model.View().ships.size() == 1);
	CHECK(model.View().ships.front().displayName == "暁丸");
	CHECK(model.View().venueId == "VenueKaupangr");
	CHECK(model.Provision("Ada", "Again", "Kestrel").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::AlreadyProvisioned);

	// A tote bought at the ask is held once a snapshot holds it; the server steps its own world.
	const auto furs = [&model]
	{
		const auto &goods = model.View().goods;
		const auto good = std::ranges::find(goods, "ItemFurs", &Manifest::Client::GoodRow::itemId);
		return good == goods.end() ? Manifest::Client::GoodRow{} : *good;
	};
	CHECK(furs().askRaw > 0);
	CHECK(model.Buy("ItemFurs").status == Receipt::Status::Queued);
	REQUIRE(until([&] { return !model.Waiting(); }));
	CHECK(model.LastResult() == Result::Succeeded);
	CHECK(until([&] { return furs().held == 1; }));
	CHECK(model.FastForward(std::chrono::seconds{1}) == 0);
	CHECK_FALSE(model.Closed());

	// The server gone, the closing says why and nothing more is sent.
	server.reset();
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
	while (!model.Closed() && std::chrono::steady_clock::now() < deadline)
		model.Refresh();
	CHECK(model.Closed() == Jettison::Net::Reason::Shutdown);
	CHECK(model.Buy("ItemFurs").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::NotAuthorised);
}


TEST_CASE("An admin's client model runs the account commands; a player's has no admin panel")
{
	const std::string adminToken = Jettison::Net::GenerateToken();
	const std::string playerToken = Jettison::Net::GenerateToken();
	const Manifest::Test::TempFile tokens{"", ".tokens.yaml"};
	using Manifest::Command::ActorKind;
	Manifest::Remote::WriteTokens(
	    tokens.Path(),
	    {{{Jettison::Net::DigestToken(adminToken), ActorKind::Principal, "Ada", "ada@example.org",
	       Manifest::Remote::Role::Admin},
	      {Jettison::Net::DigestToken(playerToken), ActorKind::Principal, "Bea", "bea@example.org"}}});
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	const Jettison::Net::ServerKey key = Jettison::Net::GenerateServerKey();
	const Manifest::Test::TempFile keyFile{"", ".key"};
	Manifest::Remote::WriteServerKey(keyFile.Path(), key.secretKey);
	Manifest::Remote::Server server{*session, tokens.Path(), keyFile.Path()};
	const auto connect = [&](const std::string &token)
	{
		auto pRemote = std::make_unique<Manifest::Remote::Client>(
		    "127.0.0.1", server.Port(), key.publicKey, token);
		pRemote->Hold(Jettison::Host::DescribeWorldContent(session->Files()));
		return pRemote;
	};
	const auto pAdmin = connect(adminToken);
	const auto pPlayer = connect(playerToken);
	ClientModel admin{*pAdmin};
	ClientModel player{*pPlayer};
	const auto until = [&](auto done)
	{
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
		while (!done() && std::chrono::steady_clock::now() < deadline)
		{
			server.Poll(std::chrono::milliseconds{1});
			admin.Refresh();
			player.Refresh();
		}
		return done();
	};
	REQUIRE(until([&] { return admin.Principal() == "Ada" && player.Principal() == "Bea"; }));
	CHECK(admin.View().admin);
	CHECK_FALSE(player.View().admin);

	// The accounts listed; one made, its token shown once; a player locked out.
	admin.Accounts("list");
	REQUIRE(until([&] { return admin.View().accounts.size() == 2; }));
	CHECK(
	    admin.View().accounts.at(1) ==
	    Manifest::Client::AccountRow{"Bea", "bea@example.org", "player", false, true});
	admin.Accounts("issue", "Cyd", "cyd@example.org");
	REQUIRE(until([&] { return admin.View().accounts.size() == 3; }));
	CHECK(admin.View().issuedToken.size() == 64);
	admin.Accounts("lock", "Bea");
	REQUIRE(until([&] { return admin.View().accounts.at(1).locked; }));

	// Never an admin's own account.
	admin.Accounts("lock", "Ada");
	CHECK(until([&] { return !admin.View().accountStatus.empty(); }));
	CHECK(admin.View().issuedToken.empty());

	// A player's commands are not sent.
	player.Accounts("list");
	CHECK(player.View().accounts.empty());
}


TEST_CASE("The client's model is refused a server whose world content is not the client's")
{
	const std::string token = Jettison::Net::GenerateToken();
	const Manifest::Test::TempFile tokens{"", ".tokens.yaml"};
	Manifest::Remote::WriteTokens(
	    tokens.Path(),
	    {{{Jettison::Net::DigestToken(token), Manifest::Command::ActorKind::Principal, "Ada"}}});
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	const Jettison::Net::ServerKey key = Jettison::Net::GenerateServerKey();
	const Manifest::Test::TempFile keyFile{"", ".key"};
	Manifest::Remote::WriteServerKey(keyFile.Path(), key.secretKey);
	Manifest::Remote::Server server{*session, tokens.Path(), keyFile.Path()};

	// The client's content is the compressed copy, its game mode's cruise taken out.
	const CompressedContent content;
	Jettison::Vfs::FileSystem files;
	for (const Jettison::Vfs::Mount &mount : Manifest::Host::Mounts({content.Path(), {}, "trading"}))
		files.AddMount(mount);
	Manifest::Remote::Client remote{"127.0.0.1", server.Port(), key.publicKey, token};
	remote.Hold(Jettison::Host::DescribeWorldContent(files));
	ClientModel model{remote};
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{5};
	while (!model.Closed() && std::chrono::steady_clock::now() < deadline)
	{
		server.Poll(std::chrono::milliseconds{1});
		model.Refresh();
	}
	CHECK(
	    model.Refused() ==
	    "This client's 'manifest' 0.0.1 is not the server's: its world content differs");
	CHECK(model.Closed() == Jettison::Net::Reason::Closed);
	CHECK(model.Principal().empty());
	CHECK(model.Provision("Ada", "Ada Freight", "Kestrel").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::NotAuthorised);
}

TEST_CASE("The client's model reconnects to a server restarted on its port and resends what it kept")
{
	using Manifest::Command::ActorKind;
	const std::string token = Jettison::Net::GenerateToken();
	const Manifest::Test::TempFile tokens{"", ".tokens.yaml"};
	Manifest::Remote::WriteTokens(
	    tokens.Path(), {{{Jettison::Net::DigestToken(token), ActorKind::Principal, "Ada"}}});
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	const Jettison::Net::ServerKey key = Jettison::Net::GenerateServerKey();
	const Manifest::Test::TempFile keyFile{"", ".key"};
	Manifest::Remote::WriteServerKey(keyFile.Path(), key.secretKey);
	std::optional<Manifest::Remote::Server> server;
	server.emplace(*session, tokens.Path(), keyFile.Path());
	const std::uint16_t port = server->Port();
	const Jettison::Host::WorldContent content = Jettison::Host::DescribeWorldContent(session->Files());
	const auto dial = [&]
	{
		auto pRemote =
		    std::make_unique<Manifest::Remote::Client>("127.0.0.1", port, key.publicKey, token);
		pRemote->Hold(content);
		return pRemote;
	};
	const std::unique_ptr<Manifest::Remote::Client> pFirst = dial();
	ClientModel model{*pFirst, dial};

	// Both ends polled, and the server's world stepped as its loop does unless the step is held back,
	// until it holds.
	const auto until = [&](auto done, bool step = true)
	{
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{15};
		while (!done() && std::chrono::steady_clock::now() < deadline)
		{
			if (server)
			{
				server->Poll(std::chrono::milliseconds{1});
				if (step)
				{
					session->World().Step();
					server->Publish();
				}
			}
			model.Refresh();
		}
		return done();
	};
	REQUIRE(until([&] { return model.Principal() == "Ada"; }));

	// A request the server refuses is dropped, not kept: Ada has no company yet. Its sequence is the
	// founding's.
	CHECK(model.Cancel("Order1").status == Receipt::Status::Queued);
	CHECK(model.Kept() == std::vector<std::uint64_t>{1});
	REQUIRE(until([&] { return !model.Waiting(); }));
	CHECK(model.LastResult() == Result::NotAuthorised);
	CHECK(model.Kept().empty());
	CHECK(model.Provision("Ada", "Ada Freight", "Kestrel").status == Receipt::Status::Queued);
	REQUIRE(until([&] { return model.View().provisioned && !model.Waiting(); }));
	CHECK(model.LastResult() == Result::Succeeded);

	// A tote bought at the ask, admitted and run by a step whose completion the client never hears.
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	const Manifest::Command::Actor ada{ActorKind::Principal, "Ada"};
	REQUIRE(services.requests.NextSequence(ada) == 2);
	CHECK(model.Buy("ItemFurs").status == Receipt::Status::Queued);
	CHECK(model.Kept() == std::vector<std::uint64_t>{2});
	REQUIRE(until([&] { return services.requests.NextSequence(ada) == 3; }, false));
	session->World().Step();
	const auto company = [&]
	{ return Manifest::Query::Observe(session->World(), services.identities, ada).companies.at(0); };
	const auto held = [](const Manifest::Query::CompanyView &view)
	{
		std::uint64_t totes = 0;
		for (const Manifest::World::Holding &holding : view.holdings)
			if (holding.itemId == "ItemFurs")
				totes += holding.available + holding.reserved;
		return totes;
	};
	const Manifest::Query::CompanyView bought = company();
	const std::uint64_t heldThen = held(bought);
	CHECK(heldThen + bought.orders.size() == 1);
	server.reset();
	REQUIRE(until([&] { return model.Reconnecting(); }));
	CHECK(model.Waiting());
	CHECK_FALSE(model.LastResult());

	// One made while the connection is lost is kept, and sent once it is back.
	CHECK(model.SetRefuel(true).status == Receipt::Status::Queued);
	CHECK(model.Kept() == std::vector<std::uint64_t>{2, 3});
	server.emplace(
	    *session, tokens.Path(), keyFile.Path(), Manifest::Remote::ServerSettings{.port = port});
	REQUIRE(until([&] { return !model.Reconnecting() && model.Kept().empty(); }));
	CHECK(model.Connection() != pFirst.get());
	CHECK(model.LastResult() == Result::Succeeded);
	CHECK_FALSE(model.Closed());

	// The buy ran once: what it bought held once, its credits paid once, and the ledger at the request
	// after the refuelling, the refused one never sent again.
	CHECK(held(company()) == heldThen);
	CHECK(company().orders.size() == bought.orders.size());
	CHECK(company().credits == bought.credits);
	CHECK(services.requests.NextSequence(ada) == 4);

	// A server that no longer takes the token is not dialled again: the closing says why, and nothing
	// more is sent.
	server.reset();
	const Manifest::Test::TempFile others{"", ".tokens.yaml"};
	Manifest::Remote::WriteTokens(
	    others.Path(),
	    {{{Jettison::Net::DigestToken(Jettison::Net::GenerateToken()), ActorKind::Principal, "Bo"}}});
	server.emplace(
	    *session, others.Path(), keyFile.Path(), Manifest::Remote::ServerSettings{.port = port});
	REQUIRE(until([&] { return model.Closed() == Jettison::Net::Reason::BadCredential; }));
	CHECK_FALSE(model.Reconnecting());
	CHECK(model.Buy("ItemFurs").status == Receipt::Status::Refused);
	CHECK(model.LastResult() == Result::NotAuthorised);
}
