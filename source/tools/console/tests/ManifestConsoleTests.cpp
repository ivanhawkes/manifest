#include "ManifestConsole.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/core/File.h>
#include <jettison/core/Log.h>
#include <jettison/host/Session.h>
#include <jettison/net/Key.h>
#include <jettison/net/Token.h>
#include <jettison/sim/SimWorld.h>

#include <manifest/host/Start.h>
#include <manifest/query/Query.h>
#include <manifest/remote/Keys.h>
#include <manifest/remote/Server.h>
#include <manifest/remote/Tokens.h>
#include <manifest/world/State.h>

#include "RemoteFixture.h"
#include "TestHelpers.h"

using Jettison::Console::ConsoleLine;
using Manifest::Test::CompressedContent;
using Manifest::Test::Served;
using Manifest::Tools::ManifestConsole;

namespace
{
// A run of steps the command started is carried to its end, as a frontend polling would.
ConsoleLine Execute(ManifestConsole &session, std::string_view command)
{
	session.GetConsole().Execute(command);
	while (session.Stepping())
		for (std::string &line : session.Poll())
			session.GetConsole().Print(std::move(line));
	const auto lines = session.GetConsole().Lines();
	REQUIRE_FALSE(lines.empty());
	return lines.back();
}

} // namespace


TEST_CASE("Manifest console: help, completion, history and clear use the shell's console")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	auto &console = session.GetConsole();
	CHECK(
	    console.Complete("s") ==
	    std::vector<std::string>{"service", "ship", "show", "skills", "status", "step", "stop"});
	CHECK(console.CompleteLine("gen") == "generate ");
	CHECK(console.CompleteLine("generate 2") == "generate 2");
	CHECK(Execute(session, "help generate").text.find("generate [count] [seed]") != std::string::npos);
	CHECK(Execute(session, "vars").kind == ConsoleLine::Kind::Input);

	Execute(session, "status");
	Execute(session, "status");
	CHECK(console.History() == std::vector<std::string>{"help generate", "vars", "status"});
	console.Execute("clear");
	CHECK(console.Lines().empty());
	CHECK(console.History().back() == "clear");
	CHECK(Execute(session, "version").kind == ConsoleLine::Kind::Output);
}


TEST_CASE(
    "Manifest console: malformed and unavailable commands are errors and leave the session usable")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	for (const std::string command :
	     {"unknown", "load \"unfinished", "generate", "tick", "list", "skills", "show", "upgrade",
	      "status extra", "quit extra"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
		CHECK_FALSE(session.IsQuitRequested());
	}
	CHECK(Execute(session, "load").kind == ConsoleLine::Kind::Output);
	CHECK(session.IsConfigurationLoaded());
}


TEST_CASE("Manifest console: quoted paths and civilisation names reach the command as one argument")
{
	const Jettison::Test::Scratch directory{Manifest::Test::ScratchName("console config with spaces")};
	std::filesystem::copy(
	    MANIFEST_MOD_DIRECTORY, directory.Directory(), std::filesystem::copy_options::recursive);

	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	CHECK(
	    Execute(session, std::format("  load \"{}\"  ", directory.Directory().string())).kind ==
	    ConsoleLine::Kind::Output);
	CHECK(session.ContentSource() == directory.Directory().string());
	REQUIRE(Execute(session, "generate 3 42").kind == ConsoleLine::Kind::Output);
	const auto civilisation = session.GetSimulation().GetCivilisations().front();
	const auto shown = Execute(session, std::format("show \"{}\"", civilisation.name));
	CHECK(shown.kind == ConsoleLine::Kind::Output);
	for (const std::string &expected :
	     {civilisation.id + " " + civilisation.name,
	      "[" + civilisation.pool + "] age " + civilisation.ageId, std::string{"population"},
	      std::string{"specialties"}, std::string{"needs not produced"}, std::string{"shortages"}})
		MANIFEST_CHECK_CONTAINS(shown.text, expected);
	MANIFEST_CHECK_CONTAINS(Execute(session, "status").text, "tick 0, 3 worlds");
	CHECK(Execute(session, "show nonexistent").kind == ConsoleLine::Kind::Error);
}


TEST_CASE("Manifest console: the directory and the pack load the same content")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	const std::string directory = Execute(session, "load").text;
	const std::string pack = Execute(session, std::format("load \"{}\"", MANIFEST_MOD_PACK)).text;
	CHECK(pack.substr(pack.find(": ")) == directory.substr(directory.find(": ")));
}


TEST_CASE("Manifest console: invalid numeric arguments never silently advance or regenerate")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	REQUIRE(Execute(session, "load").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "generate 2 0").kind == ConsoleLine::Kind::Output);
	for (const std::string command :
	     {"tick -1", "tick 0", "tick 2junk", "tick 1 2", "tick 1001", "tick 99999999999999999999",
	      "tick \"\"", "generate 0", "generate 501", "generate 3 -1", "generate 3 4294967296",
	      "generate 3 1 extra", "prices nope", "plan 101"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
		CHECK(session.GetSimulation().GetTick() == 0);
		CHECK(session.GetSimulation().GetCivilisations().size() == 2);
	}
	CHECK(Execute(session, "tick 2").kind == ConsoleLine::Kind::Output);
	CHECK(session.GetSimulation().GetTick() == 2);
}


TEST_CASE(
    "Manifest console: the development workflow reports output and rejected upgrades report errors")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	for (const std::string command :
	     {"load", "generate", "list", "show Civ-01", "prices 3", "tick", "plan 3", "skills",
	      "upgrade SkillMining"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Output);
	}
	CHECK(Execute(session, "upgrade unknown").kind == ConsoleLine::Kind::Error);
	CHECK(Execute(session, "status").text.find("resources 19") != std::string::npos);
}


TEST_CASE(
    "Manifest console: a failed reload preserves the session and a successful reload resets its world")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	REQUIRE(Execute(session, "load").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "generate 2 42").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "tick").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "upgrade SkillMining").kind == ConsoleLine::Kind::Output);
	const auto status = Execute(session, "status").text;

	// A late type fails: the ages, categories, items and skills before it read.
	const Jettison::Test::Scratch broken{Manifest::Test::ScratchName("console config with spaces")};
	std::filesystem::copy(
	    MANIFEST_MOD_DIRECTORY, broken.Directory(), std::filesystem::copy_options::recursive);
	std::ofstream{broken.Directory() / "defs/game-modes/manifest.yaml", std::ios::trunc}
	    << "version: 1\nitems: [{itemId: ItemNowhere}]\n";
	const ConsoleLine failed =
	    Execute(session, std::format("load \"{}\"", broken.Directory().string()));
	CHECK(failed.kind == ConsoleLine::Kind::Error);
	MANIFEST_CHECK_CONTAINS(failed.text, "'ItemNowhere' names nothing");
	CHECK(session.IsConfigurationLoaded());
	CHECK(session.ContentSource() == MANIFEST_MOD_DIRECTORY);
	CHECK(Execute(session, "status").text == status);
	CHECK(session.GetSimulation().GetTick() == 1);

	CHECK(Execute(session, "load").kind == ConsoleLine::Kind::Output);
	CHECK_FALSE(session.GetSimulation().IsGenerated());
	CHECK(Execute(session, "tick").kind == ConsoleLine::Kind::Error);
	CHECK(Execute(session, "generate").kind == ConsoleLine::Kind::Output);
}


TEST_CASE(
    "Manifest console: engine logs enter the shared scrollback and both exit names end the session")
{
	for (const std::string command : {"quit", "exit"})
	{
		ManifestConsole session{MANIFEST_MOD_DIRECTORY};
		constexpr Jettison::Core::Category kTest{"manifest_console"};
		Jettison::Core::Log(Jettison::Core::Severity::Warning, kTest, "test warning");
		const auto lines = session.GetConsole().Lines();
		REQUIRE(lines.size() == 1);
		CHECK(lines[0].kind == ConsoleLine::Kind::Log);
		CHECK(lines[0].severity == Jettison::Core::Severity::Warning);
		CHECK(lines[0].category == "manifest_console");
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Output);
		CHECK(session.IsQuitRequested());
	}
}


TEST_CASE("Manifest console: hosted commands go through admission and queries, apart from the sandbox")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	for (const std::string command :
	     {"observe", "provision Ada Co", "cargo load Ada Ship1 VenueKaupangr ItemCopper 1", "step"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}
	CHECK_FALSE(session.HostedStep());
	REQUIRE(Execute(session, "load").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "generate 2 0").kind == ConsoleLine::Kind::Output);

	REQUIRE(Execute(session, "host trading").kind == ConsoleLine::Kind::Output);
	CHECK(session.HostedStep() == 0);
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "provision Ada \"Ada Co\" \"Kestrel\"").text, "Host's request 1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, "no company");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.Provision: Succeeded at step 0");
	const std::string adas = Execute(session, "observe Ada").text;
	MANIFEST_CHECK_CONTAINS(adas, "Company1 'Ada Co': 25000 credits");

	// A region's corruption as its band, with its other fields: the scenario's 0.6 and 0.8.
	MANIFEST_CHECK_CONTAINS(adas, "RegionPhestosDeeps on PlanetPhestos");
	MANIFEST_CHECK_CONTAINS(adas, "corruption High, quota");
	MANIFEST_CHECK_CONTAINS(adas, "corruption Rampant, quota");
	MANIFEST_CHECK_CONTAINS(adas, "Ship1 'Kestrel' HullLoneTraderStarter, docked at VenueKaupangr");

	// The hosted command's own rules answer: the company has no copper at the venue.
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "cargo load Ada Ship1 VenueKaupangr ItemCopper 3").text, "Ada's request 1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "InsufficientStock at step 1");

	// A principal the world does not have is refused at admission and queues nothing.
	CHECK(
	    Execute(session, "cargo load Bea Ship1 VenueKaupangr ItemCopper 3").text ==
	    "Refused: NotAuthorised.");
	CHECK(Execute(session, "step").text == "Hosted world at step 3.");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Bea").text, "no company");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe").text, "Company1 'Ada Co'");

	// The sandbox's tick and the hosted step move only their own clocks.
	REQUIRE(Execute(session, "tick 2").kind == ConsoleLine::Kind::Output);
	CHECK(session.HostedStep() == 3);
	CHECK(session.GetSimulation().GetTick() == 2);
	MANIFEST_CHECK_CONTAINS(Execute(session, "status").text, "hosted: step 3");
}


TEST_CASE("Manifest console: account runs the account commands on the token file named")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	const Manifest::Test::TempFile tokens{"version: 1\ntokens: []\n", ".tokens.yaml"};
	const std::string file = tokens.Path();
	const ConsoleLine issued = Execute(
	    session, std::format("account --tokens {} issue principal Ada --email ada@example.org", file));
	REQUIRE(issued.kind == ConsoleLine::Kind::Output);
	CHECK(
	    Manifest::Remote::Resolve(
	        Manifest::Remote::ReadTokens(file), issued.text.substr(0, issued.text.find('\n')))
	        .has_value());
	REQUIRE(
	    Execute(session, std::format("account --tokens {} lock Ada", file)).kind ==
	    ConsoleLine::Kind::Output);
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, std::format("account --tokens {} list", file)).text,
	    "principal Ada player ada@example.org (locked)");
	const ConsoleLine refused = Execute(session, std::format("account --tokens {} lock Bea", file));
	CHECK(refused.kind == ConsoleLine::Kind::Error);
	MANIFEST_CHECK_CONTAINS(refused.text, "no player Bea has an account");
	CHECK(
	    Execute(session, std::format("account --tokens {} wave", file)).kind ==
	    ConsoleLine::Kind::Error);
}


TEST_CASE("Manifest console: provision names the ship, the company's name and 1 by default")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	REQUIRE(Execute(session, "host trading").kind == ConsoleLine::Kind::Output);
	CHECK(Execute(session, "provision Ada Co Kestrel extra").kind == ConsoleLine::Kind::Error);
	REQUIRE(Execute(session, "provision Bea \"Bea Co\" \"   \"").kind == ConsoleLine::Kind::Output);
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Company.Provision: NameEmpty");
	REQUIRE(Execute(session, "provision Cy \"Cy Co\"").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "step").kind == ConsoleLine::Kind::Output);
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Cy").text, "Ship1 'Cy Co 1' HullLoneTraderStarter");
}


TEST_CASE("Manifest console: host replaces the one hosted world, and a failed host keeps it")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	CHECK(Execute(session, "host nowhere").kind == ConsoleLine::Kind::Error);
	CHECK_FALSE(session.HostedStep());
	REQUIRE(Execute(session, "host trading").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Ada Co").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "step").kind == ConsoleLine::Kind::Output);
	for (const std::string command :
	     {"host nowhere", "cargo carry Ada Ship1 VenueKaupangr ItemCopper 1",
	      "cargo load Ada Ship1 VenueKaupangr ItemCopper lots", "step 0", "observe Ada extra"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
		CHECK(session.HostedStep() == 1);
	}
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, "Company1");

	// The replaced world's queued request goes with it: the new one runs nothing.
	REQUIRE(Execute(session, "provision Bea Co").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "host trading").kind == ConsoleLine::Kind::Output);
	CHECK(session.HostedStep() == 0);
	CHECK(Execute(session, "step").text == "Hosted world at step 1.");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe").text, "no company");
}


TEST_CASE("Manifest console: a long step goes on beside the console, which stop ends")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	REQUIRE(Execute(session, "host trading").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Ada \"Ada Co\"").kind == ConsoleLine::Kind::Output);
	Execute(session, "step");
	CHECK(Execute(session, "stop").kind == ConsoleLine::Kind::Error);

	// A line as a frontend runs it, the run it starts left to go on.
	const auto run = [&](std::string_view command)
	{
		session.GetConsole().Execute(command);
		return session.GetConsole().Lines().back();
	};

	// Sixty days are far more than a slice: the command answers at once and the run goes on.
	CHECK(run("step 60d").text.starts_with("Stepping from step 1 to step 311040001"));
	REQUIRE(session.Stepping());
	CHECK(session.Stepping()->second == 311040000);
	(void)session.Poll();
	const std::uint64_t taken = session.Stepping()->first;
	CHECK(taken > 0);
	CHECK(session.HostedStep() == 1 + taken);

	// The console takes commands between slices; a request queued now runs in the next slice.
	MANIFEST_CHECK_CONTAINS(run("observe Ada").text, "Company1 'Ada Co'");
	run("cargo load Ada Ship1 VenueKaupangr ItemCopper 1");
	(void)session.Poll();
	for (const std::string command : {"step", "host trading", "connect 127.0.0.1:1 token"})
	{
		CAPTURE(command);
		CHECK(run(command).kind == ConsoleLine::Kind::Error);
	}
	const ConsoleLine stopped = run("stop");
	CHECK(stopped.text.starts_with(
	    std::format("Stopped: hosted world at step {}.", *session.HostedStep())));
	MANIFEST_CHECK_CONTAINS(stopped.text, "Manifest.Company.Load: InsufficientStock");
	CHECK_FALSE(session.Stepping());
	CHECK(run("stop").kind == ConsoleLine::Kind::Error);
	CHECK(
	    Execute(session, "step").text ==
	    std::format("Hosted world at step {}.", *session.HostedStep()));
}


TEST_CASE("Manifest console: connect plays on a server as the token's actor, and disconnect leaves it")
{
	using Manifest::Command::ActorKind;
	Served served{"trading"};
	const std::string endpoint = served.Endpoint();

	// The same server by another name, pinned to another server's key.
	const std::string impostor = std::format("localhost:{}", served.pServer->Port());
	const Manifest::Test::TempFile servers{std::format(
	    "version: 1\nservers:\n  - endpoint: {}\n    key: {}\n  - endpoint: {}\n    key: {}\n",
	    endpoint, served.key.publicKey, impostor, Jettison::Net::GenerateServerKey().publicKey)};

	// Both ends polled, the world stepped when asked, until the console prints the line.
	ManifestConsole session{MANIFEST_MOD_DIRECTORY, servers.Path()};
	const auto await = [&](std::string_view expected, bool step = false)
	{
		if (step)
		{
			served.pSession->World().Step();
			served.pServer->Publish();
		}
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
		while (std::chrono::steady_clock::now() < deadline)
		{
			served.pServer->Poll(std::chrono::milliseconds{1});
			for (const std::string &line : session.Poll())
				if (line.find(expected) != std::string::npos)
					return line;
		}
		return std::string{"nothing like: "} + std::string{expected};
	};

	CHECK(
	    Execute(session, "connect " + endpoint + " " + Jettison::Net::GenerateToken()).text ==
	    "Connecting to " + endpoint + ".");
	CHECK(await("Disconnected") == "Disconnected from " + endpoint + ": bad credential.");

	// A server the list does not name is not connected to, and one pinned to another key is left.
	CHECK(
	    Execute(session, "connect 127.0.0.1:1 " + served.admin).text ==
	    std::format("connect: The server list {} pins no key for 127.0.0.1:1.", servers.Path()));
	CHECK(session.Connected() == nullptr);
	Execute(session, "connect " + impostor + " " + served.admin);
	CHECK(await("Disconnected") == "Disconnected from " + impostor + ": key mismatch.");

	// A console whose content is not the server's world is refused, the package named.
	const Jettison::Test::Scratch modded{Manifest::Test::ScratchName("console config with spaces")};
	std::filesystem::copy(
	    MANIFEST_MOD_DIRECTORY, modded.Directory(), std::filesystem::copy_options::recursive);
	std::ofstream{modded.Directory() / "defs" / "items" / "item-copper.patch.yaml"}
	    << "version: 1\nbasePrice: \"12.25\"\n";
	ManifestConsole elsewhere{modded.Directory().string(), servers.Path()};
	Execute(elsewhere, "connect " + endpoint + " " + served.ada);
	std::string refused = "nothing";
	for (const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
	     refused == "nothing" && std::chrono::steady_clock::now() < deadline;)
	{
		served.pServer->Poll(std::chrono::milliseconds{1});
		for (const std::string &line : elsewhere.Poll())
			refused = line;
	}
	CHECK(
	    refused ==
	    "Disconnected from " + endpoint +
	        ": This client's 'manifest' 0.0.1 is not the server's: its world content differs.");
	CHECK(elsewhere.Connected() == nullptr);

	Execute(session, "connect " + endpoint + " " + served.admin);
	CHECK(await("Connected") == "Connected to " + endpoint + " as Operator; your next request is 1.");

	// The server steps its own world: no one connected steps it, an administrator included.
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "the server steps its own world");
	CHECK(Execute(session, "provision Ada \"Ada Freight\"").text == "Sent request 1 to the server.");
	CHECK(await("queued").starts_with("Request 1 queued in order 1"));
	CHECK(await("Request 1:", true) == "Request 1: Succeeded at step 0.");

	// A player's connection replaces the administrator's: cargo needs no principal, and observe
	// shows the server's view of the player, never another's.
	Execute(session, "connect " + endpoint + " " + served.ada);
	CHECK(await("Connected") == "Connected to " + endpoint + " as Ada; your next request is 1.");
	CHECK(
	    Execute(session, "cargo load Ada Ship1 VenueKaupangr ItemCopper 1").kind ==
	    ConsoleLine::Kind::Error);
	CHECK(Execute(session, "observe Bea").kind == ConsoleLine::Kind::Error);
	Execute(session, "cargo load Ship1 VenueKaupangr ItemCopper 1");
	CHECK(await("queued").starts_with("Request 1 queued in order 2"));
	CHECK(await("Request 1:", true) == "Request 1: InsufficientStock at step 1.");
	Execute(session, "trade buy VenueKaupangr ItemFurs 1 0.5");
	CHECK(await("queued").starts_with("Request 2 queued"));
	CHECK(await("Request 2:", true) == "Request 2: Succeeded at step 2.");
	CHECK(Execute(session, "book VenueKaupangr").kind == ConsoleLine::Kind::Error);

	// Snapshots go out at most once an interval, so the step's may follow its reply.
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
	while ((!session.Connected()->Latest() || session.Connected()->Latest()->step != 3) &&
	       std::chrono::steady_clock::now() < deadline)
	{
		served.pServer->Publish();
		served.pServer->Poll(std::chrono::milliseconds{1});
		(void)session.Poll();
	}
	const std::string seen = Execute(session, "observe").text;
	CHECK(seen.starts_with("step 3, as Ada\nCompany1 'Ada Freight'"));
	MANIFEST_CHECK_CONTAINS(seen, ": buy ItemFurs at VenueKaupangr, 1 of 1 totes left at 0.5");
	CHECK(
	    Execute(session, "status").text.find("connected: to " + endpoint + " as Ada") !=
	    std::string::npos);

	// The new commands send as the token's actor too, with no principal.
	CHECK(Execute(session, "refuel Ada Ship1 off").kind == ConsoleLine::Kind::Error);
	CHECK(Execute(session, "refuel Ship1 off").text == "Sent request 3 to the server.");
	CHECK(await("queued").starts_with("Request 3 queued"));
	CHECK(await("Request 3:", true) == "Request 3: Succeeded at step 3.");
	CHECK(Execute(session, "policy Ship1 on 0 0 50 on").text == "Sent request 4 to the server.");
	CHECK(Execute(session, "tender bid T Company1").kind == ConsoleLine::Kind::Error);

	// The last request was not heard complete: it is named as it is dropped.
	CHECK(
	    Execute(session, "disconnect").text ==
	    "Disconnected from " + endpoint + ". Requests not heard complete: 4.");
	CHECK(session.Connected() == nullptr);
	CHECK(Execute(session, "disconnect").kind == ConsoleLine::Kind::Error);

	// Back to the local harness: observe needs a hosted world again.
	CHECK(Execute(session, "observe").kind == ConsoleLine::Kind::Error);
}


TEST_CASE(
    "Manifest console: a request not heard complete is sent again once reconnected, and runs once")
{
	using Manifest::Command::ActorKind;
	Served served{"trading"};
	const std::uint16_t port = served.pServer->Port();
	const std::string endpoint = served.Endpoint();
	const Manifest::Test::TempFile servers{std::format(
	    "version: 1\nservers:\n  - endpoint: {}\n    key: {}\n", endpoint, served.key.publicKey)};

	// Both ends polled until the console prints the line, every line it printed kept and read in order.
	ManifestConsole session{MANIFEST_MOD_DIRECTORY, servers.Path()};
	std::vector<std::string> printed;
	std::size_t read = 0;
	const auto await = [&](std::string_view expected, bool step = false)
	{
		if (step)
		{
			served.pSession->World().Step();
			served.pServer->Publish();
		}
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
		do
		{
			for (; read < printed.size(); ++read)
				if (printed[read].find(expected) != std::string::npos)
					return printed[read++];
			if (served.pServer)
				served.pServer->Poll(std::chrono::milliseconds{1});
			std::ranges::move(session.Poll(), std::back_inserter(printed));
		} while (std::chrono::steady_clock::now() < deadline);
		return std::string{"nothing like: "} + std::string{expected};
	};

	// A request the server refuses is dropped: Ada has no company yet.
	Execute(session, "connect " + endpoint + " " + served.ada);
	CHECK(await("Connected") == "Connected to " + endpoint + " as Ada; your next request is 1.");
	CHECK(
	    Execute(session, "cargo load Ship1 VenueKaupangr ItemCopper 1").text ==
	    "Sent request 1 to the server.");
	CHECK(await("refused") == "Request 1 refused: NotAuthorised.");
	Execute(session, "provision Ada \"Ada Freight\"");
	CHECK(await("queued").starts_with("Request 1 queued in order 1"));
	CHECK(await("Request 1:", true) == "Request 1: Succeeded at step 0.");

	// A buy that has run and one still queued, neither heard complete when the server goes.
	CHECK(
	    Execute(session, "trade buy VenueKaupangr ItemFurs 1 0.5").text ==
	    "Sent request 2 to the server.");
	CHECK(await("queued").starts_with("Request 2 queued in order 2"));
	served.pSession->World().Step();
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*served.pSession);
	const auto company = [&]
	{
		return Manifest::Query::Observe(
		           served.pSession->World(), services.identities, {ActorKind::Principal, "Ada"})
		    .companies.at(0);
	};
	const Manifest::Query::CompanyView bought = company();
	REQUIRE(bought.orders.size() == 1);
	Execute(session, "refuel Ship1 off");
	CHECK(await("queued").starts_with("Request 3 queued in order 3"));
	served.pServer.reset();
	CHECK(await("Lost") == "Lost the connection to " + endpoint + ": shutdown; reconnecting.");
	CHECK(session.Connected() != nullptr);
	MANIFEST_CHECK_CONTAINS(Execute(session, "status").text, "connected: reconnecting to " + endpoint);

	// One made while the connection is lost is kept, and sent once it is back.
	CHECK(Execute(session, "refuel Ship1 on").text == "Kept request 4: it is sent once reconnected.");
	served.pServer = std::make_unique<Manifest::Remote::Server>(
	    *served.pSession, served.tokens.Path(), served.keyFile.Path(),
	    Manifest::Remote::ServerSettings{.port = port});
	const std::size_t before = printed.size();
	CHECK(await("Connected") == "Connected to " + endpoint + " as Ada; your next request is 5.");
	CHECK(await("Request 2:") == "Request 2: Succeeded at step 1.");
	CHECK(await("Request 4 queued").starts_with("Request 4 queued in order 4"));
	CHECK(await("Request 4:", true) == "Request 4: Succeeded at step 2.");
	const std::vector<std::string> after{
	    printed.begin() + static_cast<std::ptrdiff_t>(before), printed.end()};
	CHECK(std::ranges::count(after, "Sent request 2 to the server again.") == 1);
	CHECK(std::ranges::count(after, "Sent request 3 to the server again.") == 1);
	CHECK(std::ranges::count(after, "Sent request 4 to the server.") == 1);
	CHECK(std::ranges::count(after, "Request 3: Succeeded at step 2.") == 1);
	CHECK(
	    std::ranges::none_of(
	        after, [](const std::string &line) { return line.find("refused") != std::string::npos; }));

	// A venue's tenders are printed once a snapshot holds them.
	CHECK(
	    Execute(session, "tenders VenueKaupangr").text ==
	    "Asked the server for the tenders at VenueKaupangr.");
	std::vector<std::string> heard;
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
	while (heard.empty() && std::chrono::steady_clock::now() < deadline)
	{
		heard = session.Poll();
		served.pServer->Poll(std::chrono::milliseconds{1});
		served.pSession->World().Step();
		served.pServer->Publish();
	}
	CHECK(heard == std::vector<std::string>{"No tenders at VenueKaupangr."});

	// The buy ran once: one order resting, its credits held once, and the ledger at the next request.
	CHECK(company().orders.size() == 1);
	CHECK(company().credits == bought.credits);
	CHECK(services.requests.NextSequence({ActorKind::Principal, "Ada"}) == 5);
	CHECK(Execute(session, "disconnect").text == "Disconnected from " + endpoint + ".");
}


namespace
{
// The price of the book's best order on a side, as book prints it.
std::string BestPrice(const std::string &book, std::string_view side)
{
	const std::size_t line = book.find(std::format(" {} ", side));
	REQUIRE(line != std::string::npos);
	const std::size_t at = book.find(" at ", line) + 4;
	return book.substr(at, book.find(',', at) - at);
}


// The best price on a side of a good in the player's report of a venue, as observe shows it.
std::string Reported(
    const std::string &view, std::string_view venue, std::string_view item, std::string_view side)
{
	const std::size_t report = view.find(std::format("\n  {}: ", venue));
	REQUIRE(report != std::string::npos);
	const std::size_t line = view.find(std::format("\n    {}: ", item), report);
	REQUIRE(line != std::string::npos);
	const std::size_t at = view.find(std::format(" {} ", side), line) + side.size() + 2;
	return view.substr(at, view.find(' ', at) - at);
}
} // namespace


TEST_CASE(
    "Manifest console: the vertical slice, furs bought at Phestos, flown to Briseis and sold there")
{
	const CompressedContent content;
	ManifestConsole session{content.Path()};
	REQUIRE(Execute(session, "host trading").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Ada \"Ada Co\"").kind == ConsoleLine::Kind::Output);
	Execute(session, "step");
	for (const std::string command : {"step 0", "step 61d", "step 6x", "step d", "step -1"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}
	CHECK(Execute(session, "book VenueNowhere").kind == ConsoleLine::Kind::Error);
	CHECK(
	    Execute(session, "trade buy Ada VenueKaupangr ItemFurs 2 cheap").kind ==
	    ConsoleLine::Kind::Error);
	CHECK(session.HostedStep() == 1);

	// Ada's markets: Phestos live where her ship is docked, Briseis's published.
	const std::string spawned = Execute(session, "observe Ada").text;
	MANIFEST_CHECK_CONTAINS(spawned, "markets (any other is unknown):");
	MANIFEST_CHECK_CONTAINS(spawned, "\n  VenueKaupangr: live");
	MANIFEST_CHECK_CONTAINS(spawned, "\n    fees: battlecruiser 77000 to dock and 15400 an hour,");
	MANIFEST_CHECK_CONTAINS(
	    spawned, ", titan 495000 to dock and 99000 an hour, 2 an hour for each connected occupant, "
	             "arrears at 1000 bps a year, 2000 bps of a ship's upgrade, 2000 bps of a ship, 50 bps "
	             "of cargo's "
	             "worth to handle it and 100 to haul it to or from the ground\n    haul, the last "
	             "hour: ");
	MANIFEST_CHECK_CONTAINS(
	    spawned, "VenueBreidablik: stale published report, observed 0.0 simulation minutes ago");
	CHECK(Execute(session, "observe").text.find("markets") == std::string::npos);

	// Bought at the ask her live report shows, the broker's, then loaded: the goods are the
	// company's at Phestos, then the ship's.
	const std::string phestos = Execute(session, "book VenueKaupangr ItemFurs").text;
	MANIFEST_CHECK_CONTAINS(phestos, "by Broker VenueKaupangr");
	CHECK(Reported(spawned, "VenueKaupangr", "ItemFurs", "ask") == BestPrice(phestos, "ask"));
	Execute(
	    session, "trade buy Ada VenueKaupangr ItemFurs 2 " +
	                 Reported(spawned, "VenueKaupangr", "ItemFurs", "ask"));
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.Place: Succeeded");
	const std::string bought = Execute(session, "observe Ada").text;
	MANIFEST_CHECK_CONTAINS(bought, "Company1 'Ada Co': 22538 credits");
	MANIFEST_CHECK_CONTAINS(bought, "at VenueKaupangr: ItemFurs 2 totes available");
	Execute(session, "cargo load Ada Ship1 VenueKaupangr ItemFurs 2");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Company.Load: Succeeded");

	// The journey shows in the snapshot as it goes, and stepping stops as it ends.
	Execute(session, "travel Ada Ship1 VenueBreidablik");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step 2m").text, "Manifest.Travel.Travel: Succeeded at step 3");
	const std::string cruising = Execute(session, "observe Ada").text;
	MANIFEST_CHECK_CONTAINS(
	    cruising, "Ship1 'Ada Co 1' HullLoneTraderStarter, undocked, Cruising to VenueBreidablik");
	MANIFEST_CHECK_CONTAINS(cruising, "ItemFurs 2 totes");
	CHECK(
	    Execute(session, "cargo unload Ada Ship1 VenueBreidablik ItemFurs 2").kind ==
	    ConsoleLine::Kind::Output);
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Company.Unload: NotDocked");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step 1d").text, "Ship1's journey to VenueBreidablik: Arrived at step");
	CHECK(session.HostedStep() < 7204 + 60 * 60 * 24 * 60);
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Ada").text,
	    "Ship1 'Ada Co 1' HullLoneTraderStarter, docked at VenueBreidablik\n");

	// Unloaded and sold a tote at a time at the bid her report of Briseis, live now, shows, the
	// broker's ladder two totes a level there, both at its first, 1,862 credits each less 8 in
	// fees, and less the 17 each warehouse took to handle them; Phestos's is stale.
	Execute(session, "cargo unload Ada Ship1 VenueBreidablik ItemFurs 2");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Company.Unload: Succeeded");
	const std::string arrived = Execute(session, "observe Ada").text;
	MANIFEST_CHECK_CONTAINS(arrived, "VenueBreidablik: live");
	MANIFEST_CHECK_CONTAINS(arrived, "VenueKaupangr: stale published report, observed");

	// Its households, held to a tenth of their funds a day and what they saved of it, bought no tote
	// over the cruise: its bids stand as they were.
	MANIFEST_CHECK_CONTAINS(arrived, "ItemFurs: bid 99.315872 (2 totes, 4 prices)");
	for (int tote = 0; tote < 2; ++tote)
	{
		Execute(
		    session,
		    "trade sell Ada VenueBreidablik ItemFurs 1 " +
		        Reported(Execute(session, "observe Ada").text, "VenueBreidablik", "ItemFurs", "bid"));
		MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.Place: Succeeded");
	}
	const std::string sold = Execute(session, "observe Ada").text;
	MANIFEST_CHECK_CONTAINS(sold, "Company1 'Ada Co': 26112 credits");
	CHECK(sold.substr(0, sold.find("\nmarkets")).find("ItemFurs") == std::string::npos);
	MANIFEST_CHECK_CONTAINS(sold, "ItemFurs: bid");
	MANIFEST_CHECK_CONTAINS(sold, "last sold at");

	// A bid under the market rests in the player's view until its cancel.
	Execute(session, "trade buy Ada VenueBreidablik ItemFurs 1 1");
	Execute(session, "step");
	const std::string resting = Execute(session, "observe Ada").text;
	const std::size_t order = resting.find("\n  Order");
	REQUIRE(order != std::string::npos);
	MANIFEST_CHECK_CONTAINS(resting, ": buy ItemFurs at VenueBreidablik, 1 of 1 totes left at 1");
	const std::string orderId = resting.substr(order + 3, resting.find(':', order) - order - 3);
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "book VenueBreidablik ItemFurs").text, orderId + " by Company Company1");
	Execute(session, "cancel Ada " + orderId);
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.Cancel: Succeeded");
	const std::string cancelled = Execute(session, "observe Ada").text;
	MANIFEST_CHECK_CONTAINS(cancelled, "26112 credits");
	CHECK(cancelled.find("Order") == std::string::npos);

	// Goods held there are consigned; none of it is.
	Execute(session, "trade consign Ada VenueBreidablik ItemFurs 1 500");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.Consign: InsufficientStock");
}


TEST_CASE("Manifest console: a warehouse receipt issued, offered, bought by another and collected")
{
	const CompressedContent content;
	ManifestConsole session{content.Path()};
	REQUIRE(Execute(session, "host trading").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Ada \"Ada Co\"").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Bea \"Bea Co\"").kind == ConsoleLine::Kind::Output);
	Execute(session, "step");
	for (const std::string command :
	     {"receipt", "receipt issue Bea VenueKaupangr ItemFurs", "receipt fly Bea Warrant1",
	      "receipt list", "receipt offer Bea Warrant1 -5"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}

	// Bea buys a tote of furs and gives it a receipt, which she alone sees until she offers it.
	Execute(
	    session,
	    "trade buy Bea VenueKaupangr ItemFurs 1 " +
	        Reported(Execute(session, "observe Bea").text, "VenueKaupangr", "ItemFurs", "ask"));
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.Place: Succeeded");
	Execute(session, "receipt issue Bea VenueKaupangr ItemFurs 1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.IssueWarrant: Succeeded");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Bea").text,
	    "receipts:\n  Warrant1: 1 totes of ItemFurs at VenueKaupangr, held by Company2, not offered");
	CHECK(Execute(session, "observe Ada").text.find("Warrant1") == std::string::npos);
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "receipt list VenueKaupangr").text, "No receipts offered at VenueKaupangr.");
	Execute(session, "receipt offer Bea Warrant1 900");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.OfferWarrant: Succeeded");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "receipt list VenueKaupangr").text,
	    "receipts offered at VenueKaupangr:\n  Warrant1: 1 totes of ItemFurs at VenueKaupangr, held by "
	    "Company2, offered for 900 credits");

	// Ada buys it as offered, and collects the furs into her warehouse there.
	Execute(session, "receipt buy Ada Warrant1 1 800");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.BuyWarrant: InvalidPrice");
	Execute(session, "receipt buy Ada Warrant1 1 900");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.BuyWarrant: Succeeded");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, "held by Company1, not offered");
	Execute(session, "receipt collect Bea Warrant1 1");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Trade.CollectWarrant: NotAuthorised");
	Execute(session, "receipt collect Ada Warrant1 1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.CollectWarrant: Succeeded");
	const std::string collected = Execute(session, "observe Ada").text;
	CHECK(collected.find("receipts:") == std::string::npos);
	MANIFEST_CHECK_CONTAINS(collected, "at VenueKaupangr: ItemFurs 1");
}


TEST_CASE("Manifest console: a forward contract offered, accepted by another and delivered")
{
	const CompressedContent content;
	ManifestConsole session{content.Path()};
	REQUIRE(Execute(session, "host trading").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Ada \"Ada Co\"").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Bea \"Bea Co\"").kind == ConsoleLine::Kind::Output);
	Execute(session, "step");
	for (const std::string command :
	     {"forward", "forward sell Bea VenueKaupangr ItemFurs 1 500", "forward fly Bea Forward1",
	      "forward list", "forward sell Bea VenueKaupangr ItemFurs 1 500 0"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "forward list VenueKaupangr").text,
	    "No forward contracts offered at VenueKaupangr.");
	Execute(session, "forward sell Bea VenueKaupangr ItemFurs 1 500 2");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.OfferForward: Succeeded");
	const std::string offered = Execute(session, "forward list VenueKaupangr").text;
	MANIFEST_CHECK_CONTAINS(
	    offered, "Forward1: Company2 sells 1 totes of ItemFurs at VenueKaupangr to any company for 500 "
	             "credits by step ");
	MANIFEST_CHECK_CONTAINS(offered, "margin 100, offered");

	// Ada accepts it as listed, the due step hers to repeat.
	constexpr std::string_view kBy = "by step ";
	const std::size_t from = offered.find(kBy) + kBy.size();
	const std::string due = offered.substr(from, offered.find(',', from) - from);
	Execute(session, "forward accept Ada Forward1 1 500 " + due);
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.AcceptForward: Succeeded");
	Execute(session, "forward withdraw Bea Forward1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.WithdrawForward: Closed");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, "margin 100, accepted");

	// Bea buys the furs, gives them a receipt and delivers it.
	Execute(
	    session,
	    "trade buy Bea VenueKaupangr ItemFurs 1 " +
	        Reported(Execute(session, "observe Bea").text, "VenueKaupangr", "ItemFurs", "ask"));
	Execute(session, "step");
	Execute(session, "receipt issue Bea VenueKaupangr ItemFurs 1");
	Execute(session, "step");
	Execute(session, "forward deliver Bea Forward1 Warrant1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.DeliverForward: Succeeded");
	const std::string delivered = Execute(session, "observe Ada").text;
	CHECK(delivered.find("forward contracts:") == std::string::npos);
	MANIFEST_CHECK_CONTAINS(
	    delivered, "Warrant1: 1 totes of ItemFurs at VenueKaupangr, held by Company1");
}


TEST_CASE("Manifest console: goods seized for storage listed at auction and bid for")
{
	const CompressedContent content;
	ManifestConsole session{content.Path()};
	REQUIRE(Execute(session, "host trading").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Ada \"Ada Co\"").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Bea \"Bea Co\"").kind == ConsoleLine::Kind::Output);
	Execute(session, "step");
	for (const std::string command :
	     {"auction", "auction list", "auction bid Ada Auction1", "auction fly Ada Auction1"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "auction list VenueKaupangr").text, "No auctions at VenueKaupangr.");
	Execute(session, "auction bid Ada Auction1 500");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.BidAuction: UnknownTarget");

	// What a line says between a mark and the character that ends it.
	const auto said = [](const std::string &text, std::string_view mark, char end)
	{
		const std::size_t from = text.find(mark);
		REQUIRE(from != std::string::npos);
		const std::size_t start = from + mark.size();
		return text.substr(start, text.find(end, start) - start);
	};

	// Bea's furs under receipt and all her credits the margin of a promise, a fifth of its price, the
	// receipt is seized as the day ends.
	Execute(
	    session,
	    "trade buy Bea VenueKaupangr ItemFurs 1 " +
	        Reported(Execute(session, "observe Bea").text, "VenueKaupangr", "ItemFurs", "ask"));
	Execute(session, "step");
	Execute(session, "receipt issue Bea VenueKaupangr ItemFurs 1");
	Execute(session, "step");
	const std::int64_t left =
	    std::stoll(said(Execute(session, "observe Bea").text, "Company2 'Bea Co': ", ' '));
	Execute(session, "forward sell Bea VenueKaupangr ItemFurs 1 " + std::to_string(left * 5) + " 30");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.OfferForward: Succeeded");
	Execute(session, "step 1d");
	const std::string open = Execute(session, "auction list VenueKaupangr").text;
	MANIFEST_CHECK_CONTAINS(
	    open, "Auction1: 1 totes of ItemFurs at VenueKaupangr, seized from Company2, no bid");
	const std::string least = said(open, "next bid at least ", ',');
	Execute(session, "auction bid Ada Auction1 " + least);
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.BidAuction: Succeeded");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, least + " bid by Company1");
}


TEST_CASE("Manifest console: a loan asked for against a receipt, lent by another and repaid")
{
	const CompressedContent content;
	ManifestConsole session{content.Path()};
	REQUIRE(Execute(session, "host trading").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Ada \"Ada Co\"").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Bea \"Bea Co\"").kind == ConsoleLine::Kind::Output);
	Execute(session, "step");
	for (const std::string command :
	     {"loan", "loan list", "loan ask Bea Warrant1 1000 3500", "loan ask Bea Warrant1 1000 3500 0",
	      "loan fly Bea Loan1"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "loan list VenueKaupangr").text, "No loans asked for at VenueKaupangr.");
	Execute(
	    session,
	    "trade buy Bea VenueKaupangr ItemFurs 1 " +
	        Reported(Execute(session, "observe Bea").text, "VenueKaupangr", "ItemFurs", "ask"));
	Execute(session, "step");
	Execute(session, "receipt issue Bea VenueKaupangr ItemFurs 1");
	Execute(session, "step");

	// 1,000 at 35% a year for 30 days is 28 of interest.
	Execute(session, "loan ask Bea Warrant1 1000 3500 30");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.AskLoan: Succeeded");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "loan list VenueKaupangr").text,
	    "Loan1: Company2 borrows 1000 credits from any company against Warrant1, 1 totes of ItemFurs "
	    "at "
	    "VenueKaupangr, interest 28, for 30 days, asked");
	Execute(session, "loan grant Ada Loan1 1000 28 30");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.GrantLoan: Succeeded");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, "from Company1 against Warrant1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, "Company1 'Ada Co': 24000 credits");
	Execute(session, "loan end Bea Loan1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.EndLoan: Succeeded");
	const std::string repaid = Execute(session, "observe Ada").text;
	MANIFEST_CHECK_CONTAINS(repaid, "Company1 'Ada Co': 25028 credits");
	CHECK(repaid.find("loans:") == std::string::npos);
}


TEST_CASE("Manifest console: credit offered a region, shown to every player and withdrawn")
{
	const CompressedContent content;
	ManifestConsole session{content.Path()};
	REQUIRE(Execute(session, "host trading").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Ada \"Ada Co\"").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Bea \"Bea Co\"").kind == ConsoleLine::Kind::Output);
	Execute(session, "step");
	for (const std::string command :
	     {"credit Ada RegionPhestosVale 1000", "credit Ada RegionPhestosVale -1 1000",
	      "credit Ada RegionPhestosVale 1000 ten"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}
	Execute(session, "credit Ada RegionPhestosVale 5000 3501");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.OfferCredit: RateTooHigh");
	Execute(session, "credit Ada RegionPhestosVale 5000 1000");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.OfferCredit: Succeeded");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Bea").text,
	    "owes Company1 0 credits of the 5000 it lends, at 1000 bps a year");
	Execute(session, "credit Ada RegionPhestosVale 0 0");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.OfferCredit: Succeeded");
	CHECK(Execute(session, "observe Bea").text.find("owes Company1") == std::string::npos);
}


TEST_CASE("Manifest console: a report of a market bought, read in place of the published one")
{
	const CompressedContent content;
	ManifestConsole session{content.Path()};
	REQUIRE(Execute(session, "host trading").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Ada \"Ada Co\"").kind == ConsoleLine::Kind::Output);
	Execute(session, "step");
	const auto credits = [&]
	{
		const std::string seen = Execute(session, "observe Ada").text;
		const std::size_t at = seen.find("'Ada Co': ") + std::string_view{"'Ada Co': "}.size();
		return std::stoll(seen.substr(at));
	};
	const std::int64_t before = credits();
	for (const std::string command : {"report", "report Ada", "report Ada VenueBreidablik extra"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}

	// Not of the venue her ship is docked at, which she reads live.
	Execute(session, "report Ada VenueKaupangr");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.BuyReport: AlreadyThere");
	Execute(session, "report Ada VenueNowhere");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.BuyReport: UnknownTarget");
	CHECK(credits() == before);
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Ada").text, "VenueBreidablik: stale published report");

	// Bought, at the price, it is read in place of the published one, as fresh as it was bought.
	Execute(session, "report Ada VenueBreidablik");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.BuyReport: Succeeded");
	CHECK(credits() == before - 500);
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Ada").text,
	    "VenueBreidablik: stale bought report, observed 0.0 simulation minutes ago");
}


TEST_CASE("Manifest console: a ship's life support in the view, and its resupply sent as service")
{
	const CompressedContent content;
	ManifestConsole session{content.Path()};
	REQUIRE(Execute(session, "host trading").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Ada \"Ada Co\"").kind == ConsoleLine::Kind::Output);
	Execute(session, "step");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Ada").text,
	    "life support: 30.000 kg of oxygen in 3 tanks, cartridges of 30.000 occupant-days, "
	    "connected at VenueKaupangr");
	for (const std::string command : {"service fill Ada Ship1", "service refill", "service refill Ada"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}
	Execute(session, "service refill Ada Ship1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Company.Refill: CapacityExceeded");
	Execute(session, "service replace Ada Ship1");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.Replace: InsufficientStock");
	Execute(session, "service exchange Ada Ship1");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.Exchange: CapacityExceeded");
}


TEST_CASE("Manifest console: a ship's hold and systems in the view, and an upgrade sent as fit")
{
	const CompressedContent content;
	ManifestConsole session{content.Path()};
	REQUIRE(Execute(session, "host trading").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Ada \"Ada Co\"").kind == ConsoleLine::Kind::Output);
	Execute(session, "step");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, "hold of 160 totes");
	for (const std::string command :
	     {"fit Ada Ship1 OfferCargoHolds", "fit Ada Ship1 OfferCargoHolds none", "fit Ada"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}

	// A new company's credits are short of the offer's (D-096).
	Execute(session, "fit Ada Ship1 OfferCargoHolds 1");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.Upgrade: InsufficientFunds");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, "Company1 'Ada Co': 25000 credits");

	// Nor do they buy a ship, at the yard's price (L48); the highport has no dry dock.
	for (const std::string command :
	     {"ship buy Ada VenueVingolf", "ship sell Ada", "ship rent Ada Ship1", "ship rename Ada Ship1",
	      "ship moderate Ship1", "ship moderate Ada Ship1 Teal"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}
	Execute(session, "ship buy Ada VenueVingolf HullLoneTraderStarter");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.BuyShip: InsufficientFunds");
	Execute(session, "ship buy Ada VenueKaupangr HullLoneTraderStarter");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Company.BuyShip: WrongVenue");
	Execute(session, "ship sell Ada Ship1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Company.SellShip: WrongVenue");

	// Its name, its company's until an administrator gives it one (L117).
	Execute(session, "ship rename Ada Ship1 \"Blue Teal\"");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Company.RenameShip: Succeeded");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, "Ship1 'Blue Teal' Hull");
	MANIFEST_CHECK_CONTAINS(Execute(session, "ship rename Ada Ship1 Sh1t").text, "NameNotAllowed");
	Execute(session, "ship moderate Ship1 Swan");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.ModerateShipName: Succeeded");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, "Ship1 'Swan' (name locked) Hull");
	Execute(session, "ship rename Ada Ship1 Teal");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Company.RenameShip: NameLocked");
}


namespace
{
// The staged content with a founding a new company can pay, its price 20,000 credits for the 25,000
// it starts with, so that a test founds a region through the console.
class CheapFoundingContent
{
  public:
	CheapFoundingContent()
	{
		std::filesystem::copy(
		    MANIFEST_MOD_DIRECTORY, m_directory.Directory(), std::filesystem::copy_options::recursive);
		const std::filesystem::path tuning =
		    m_directory.Directory() / "defs" / "tuning" / "balance.yaml";
		std::string text = Jettison::Core::ReadTextFile(tuning);
		const std::string price = "foundingPrice: 200000";
		REQUIRE(text.find(price) != std::string::npos);
		text.replace(text.find(price), price.size(), "foundingPrice: 20000");
		std::ofstream{tuning} << text;
	}


	std::string Path() const
	{
		return m_directory.Directory().string();
	}

  private:
	Jettison::Test::Scratch m_directory{Manifest::Test::ScratchName("console config with spaces")};
};


// A hosted governance world with Ada's company provisioned and stepped once.
void HostGovernance(ManifestConsole &session)
{
	REQUIRE(Execute(session, "host governance").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Ada \"Ada Co\"").kind == ConsoleLine::Kind::Output);
	Execute(session, "step");
}


// The ID of the tender the snapshot lists whose ID starts with the key.
std::string TenderFor(const std::string &view, std::string_view key)
{
	const std::size_t start = view.find(std::format("\n  {}", key));
	REQUIRE(start != std::string::npos);
	return view.substr(start + 3, view.find(": ", start) - start - 3);
}
} // namespace


TEST_CASE("Manifest console: a ship's policy and refuelling sent, its fuel, policy and job in the view")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	HostGovernance(session);
	const std::string before = Execute(session, "observe Ada").text;
	MANIFEST_CHECK_CONTAINS(before, "fuel: 4000.000 of 4000.000 kg of reaction mass");
	MANIFEST_CHECK_CONTAINS(before, "kg of pellets");
	CHECK(before.find("policy:") == std::string::npos);
	CHECK(before.find("job:") == std::string::npos);
	for (const std::string command :
	     {"policy", "policy Ada Ship1 on", "policy Ada Ship1 maybe 0 0", "policy Ada Ship1 on -1 0",
	      "policy Ada Ship1 on 0 0 101", "policy Ada Ship1 on 0 0 50 perhaps",
	      "policy Ada Ship1 on 0 0 50 on thin", "policy Ada Ship1 on 0 0 50 on 5 -1",
	      "policy Ada Ship1 on 0 0 50 on 5 1 perhaps", "policy Ada Ship1 on 0 0 50 on 5 1 on steady 1",
	      "refuel Ada Ship1", "refuel Ada Ship1 sometimes", "insure Ada Ship1 sometimes"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "policy Ada Ship1 on").text, "usage: policy [principal] <ship>");

	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "policy Ada Ship1 on 100 50 80 on 5").text, "Ada's request 1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "refuel Ada Ship1 off").text, "Ada's request 2");

	// No raiders in this scenario, so no insurer.
	MANIFEST_CHECK_CONTAINS(Execute(session, "insure Ada Ship1 always").text, "Ada's request 3");
	MANIFEST_CHECK_CONTAINS(Execute(session, "insure Ada Ship1 claim").text, "Ada's request 4");
	const std::string report = Execute(session, "step").text;
	MANIFEST_CHECK_CONTAINS(report, "Manifest.Travel.SetInsurance: UnknownTarget");
	MANIFEST_CHECK_CONTAINS(report, "Manifest.Travel.ClaimInsurance: UnknownTarget");
	MANIFEST_CHECK_CONTAINS(report, "Manifest.Policy.Set: Succeeded");
	MANIFEST_CHECK_CONTAINS(report, "Manifest.Company.SetRefuel: Succeeded");
	const std::string after = Execute(session, "observe Ada").text;
	MANIFEST_CHECK_CONTAINS(
	    after, "policy: on, target 100 credits, loss allowance 50 credits, thrust 80%, contracts on, "
	           "least margin 5%");
	MANIFEST_CHECK_CONTAINS(after, "job: ");
	MANIFEST_CHECK_CONTAINS(after, "estimated at ");
	MANIFEST_CHECK_CONTAINS(after, "drawn with the lot: ");

	// Another company's ship is not theirs to set.
	Execute(session, "provision Bea \"Bea Co\"");
	Execute(session, "step");
	Execute(session, "refuel Bea Ship1 on");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Company.SetRefuel: NotAuthorised");
	Execute(session, "refuel Bea Ship1 call");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Travel.CallFuel: NotAuthorised");
	Execute(session, "policy Bea NoShip on 0 0");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Policy.Set: UnknownTarget");
}


TEST_CASE("Manifest console: a ship's standing route and scouting are sent, and are in the view")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	HostGovernance(session);
	for (const std::string command :
	     {"route Ada", "route Ada Ship1", "route Ada Ship1 VenueKaupangr",
	      "route Ada Ship1 VenueKaupangr buy ItemLentils 10",
	      "route Ada Ship1 VenueKaupangr buy ItemLentils ten 5",
	      "route Ada Ship1 VenueKaupangr sell ItemLentils cheap",
	      "route Ada Ship1 VenueKaupangr trade ItemLentils 10 5",
	      "policy Ada Ship1 on 0 0 0 off 0 0 maybe"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}
	Execute(
	    session, "route Ada Ship1 VenueJorvik buy ItemLentils 10 99.5 VenueDyflinn sell ItemLentils "
	             "0.25");
	Execute(session, "policy Ada Ship1 off 0 0 0 off 0 0 on");
	const std::string report = Execute(session, "step").text;
	MANIFEST_CHECK_CONTAINS(report, "Manifest.Policy.SetRoute: Succeeded");
	MANIFEST_CHECK_CONTAINS(report, "Manifest.Policy.Set: Succeeded");
	const std::string set = Execute(session, "observe Ada").text;
	MANIFEST_CHECK_CONTAINS(set, ", scouting");
	MANIFEST_CHECK_CONTAINS(set, "-> at VenueJorvik, buy ItemLentils up to 10 totes at 99.5");
	MANIFEST_CHECK_CONTAINS(set, "at VenueDyflinn, sell all ItemLentils at 0.25");
	Execute(session, "route Ada Ship1 off");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Policy.SetRoute: Succeeded");
	CHECK(Execute(session, "observe Ada").text.find("route:") == std::string::npos);
}


#ifdef MANIFEST_STEADY_DIRECTORY
TEST_CASE("Manifest console: a ship's policy names a script the content has, and is seen to")
{
	const CheapFoundingContent content;
	for (const char *pDirectory : {"defs", "scripts"})
		std::filesystem::copy(
		    std::filesystem::path{MANIFEST_STEADY_DIRECTORY} / pDirectory,
		    std::filesystem::path{content.Path()} / pDirectory,
		    std::filesystem::copy_options::recursive);
	ManifestConsole session{content.Path()};
	MANIFEST_CHECK_CONTAINS(Execute(session, "host governance").text, " Policy scripts: steady.");
	Execute(session, "provision Ada \"Ada Co\"");
	Execute(session, "step");
	Execute(session, "policy Ada Ship1 off 0 0 0 off 0 0 off steady");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Policy.Set: Succeeded");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, ", script steady");
	Execute(session, "policy Ada Ship1 off 0 0 0 off 0 0 off other");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Policy.Set: UnknownTarget");
	Execute(session, "policy Ada Ship1 off 0 0");
	Execute(session, "step");
	CHECK(Execute(session, "observe Ada").text.find(", script") == std::string::npos);
}
#endif


TEST_CASE("Manifest console: a governor founds a region, queues a project and tenders for it")
{
	const CheapFoundingContent content;
	ManifestConsole session{content.Path()};
	HostGovernance(session);
	const std::string open = Execute(session, "observe Ada").text;
	MANIFEST_CHECK_CONTAINS(
	    open, "\n  RegionGlaukosNorth on PlanetGlaukos: open to founding, population ");
	for (const std::string command :
	     {"found Ada RegionGlaukosNorth",
	      "found Ada RegionGlaukosNorth Company1 a b",
	      "project Ada RegionGlaukosNorth ProjectSmeltersGuild",
	      "project dig Ada RegionGlaukosNorth X",
	      "development Ada RegionGlaukosNorth on",
	      "development Ada RegionGlaukosNorth maybe 1",
	      "development Ada RegionGlaukosNorth on -1",
	      "tax Ada RegionGlaukosNorth",
	      "tax Ada RegionGlaukosNorth 12.5",
	      "tax Ada RegionGlaukosNorth -1",
	      "tender",
	      "tender swap Ada X",
	      "tender cancel Ada",
	      "tender publish Ada R P I V 1",
	      "tender publish Ada R P I V 0 100 2 3",
	      "tender publish Ada R P I V 1 -5 2 3",
	      "tender publish Ada R P I V 1 100 0 3",
	      "tender bid Ada T Company1",
	      "tender bid Ada T C 5 x",
	      "tender bid Ada T C 5 1 -2",
	      "tender bid Ada T C 5 1 2 3",
	      "tender withdraw Ada T",
	      "tender deliver Ada T",
	      "tender abandon"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}

	// Founding pays the price from the company's credits and makes the player the region's
	// governor.
	Execute(session, "found Ada RegionGlaukosNorth Company1 \"Northern Republic\"");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Company.Found: Succeeded");
	const std::string founded = Execute(session, "observe Ada").text;
	MANIFEST_CHECK_CONTAINS(founded, "Company1 'Ada Co': 5000 credits");
	MANIFEST_CHECK_CONTAINS(
	    founded,
	    "RegionGlaukosNorth on PlanetGlaukos: governed by Northern Republic (Organisation1), a "
	    "player's");
	MANIFEST_CHECK_CONTAINS(founded, ", treasury ");
	Execute(session, "found Ada RegionGlaukosNorth Company1 Again");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Company.Found: Governed");

	Execute(session, "project queue Ada RegionGlaukosNorth ProjectSmeltersGuild");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Procurement.Queue: Succeeded");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Ada").text,
	    "\n    ProjectSmeltersGuild: Tendering, queued 1, worked 0 steps");

	Execute(
	    session, "tender publish Ada RegionGlaukosNorth ProjectSmeltersGuild ItemCopper VenueJorvik 1 "
	             "6000 2 3");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Procurement.Publish: Succeeded");
	const std::string tendered = Execute(session, "observe Ada").text;
	const std::string tender =
	    TenderFor(tendered, "RegionGlaukosNorth:ProjectSmeltersGuild:ItemCopper:");
	CHECK(tender.starts_with("RegionGlaukosNorth:ProjectSmeltersGuild:ItemCopper:"));
	MANIFEST_CHECK_CONTAINS(
	    tendered, std::format(
	                  "{}: RegionGlaukosNorth for ProjectSmeltersGuild, 1 totes of ItemCopper at "
	                  "VenueJorvik, budget 6000 credits, Open",
	                  tender));
	Execute(session, "tender cancel Ada " + tender);
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Procurement.Cancel: Succeeded");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, tender + ": RegionGlaukosNorth for");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Ada").text,
	    "totes of ItemCopper at VenueJorvik, budget 6000 credits, Cancelled");

	// Her region's wage tax, posted with its condition; above the tuning's half it is refused.
	MANIFEST_CHECK_CONTAINS(founded, ", wage tax 1000 bps, override fine 10000 bps, treasury ");
	Execute(session, "tax Ada RegionGlaukosNorth 1500");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.SetWageTax: Succeeded");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, ", wage tax 1500 bps");
	Execute(session, "tax Ada RegionGlaukosNorth 5001");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.SetWageTax: RateTooHigh");

	// Its minimum wage, which its employer pays from then on (D-178).
	MANIFEST_CHECK_CONTAINS(founded, ", wages 10000 bps of the normal, at least 10000 bps by law, ");
	Execute(session, "wage Ada RegionGlaukosNorth 12000");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.SetMinimumWage: Succeeded");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Ada").text,
	    ", wages 12000 bps of the normal, at least 12000 bps by law, ");

	// And its quota.
	Execute(session, "quota Ada RegionGlaukosNorth 12000");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.SetQuota: Succeeded");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, ", quota 12000 bps");

	// A lobby drives an AI-run neighbour's people likewise; her own region is lobbied by no one.
	Execute(session, "lobby Ada RegionGlaukosNorth Company1 12000");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Company.Lobby: NotAuthorised");
	Execute(session, "lobby Ada RegionGlaukosEast Company1 11000");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Company.Lobby: Succeeded");
	const std::string lobbied = Execute(session, "observe Ada").text;
	MANIFEST_CHECK_CONTAINS(lobbied.substr(lobbied.find("RegionGlaukosEast on")), ", quota 11000 bps");

	// And its basic income.
	Execute(session, "income Ada RegionGlaukosNorth on 250");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.SetBasicIncome: Succeeded");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Ada").text, ", basic income on (250 credits a thousand a day)");

	// And its fine for an override, within the tuning's most, and forgiving a company that owes
	// nothing.
	Execute(session, "fines Ada RegionGlaukosNorth 0");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Travel.SetFines: Succeeded");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, ", override fine 0 bps");
	Execute(session, "fines Ada RegionGlaukosNorth 1000000");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Travel.SetFines: RateTooHigh");
	Execute(session, "forgive Ada RegionGlaukosNorth CompanyNobody");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Travel.Forgive: UnknownTarget");

	// And a good its government bans, never one its people need.
	Execute(session, "ban Ada Organisation1 ItemTin on");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Travel.SetBan: Succeeded");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, ", bans ItemTin");
	Execute(session, "ban Ada Organisation1 ItemDrinkingWater on");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Travel.SetBan: NotBannable");

	// A gate's fare, of which this scenario has none.
	Execute(session, "fare Ada GatePhestosKeleos 5000");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Travel.SetFareScale: UnknownTarget");

	// A gate given up by a ship at none.
	Execute(session, "leave Ada Ship1");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Travel.LeaveGate: UnknownTarget");

	// A hauled moongate, in a scenario with none.
	Execute(session, "haul Ada Ship1 PlanetIphis PlanetAriadne");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.HaulMoongate: UnknownTarget");

	Execute(session, "development Ada RegionGlaukosNorth on 150000");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Procurement.SetDevelopment: Succeeded");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Ada").text, "development policy: tender on, limit 150000 credits");

	Execute(session, "project cancel Ada RegionGlaukosNorth ProjectSmeltersGuild");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Procurement.CancelProject: Succeeded");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, "ProjectSmeltersGuild: Cancelled");
}


TEST_CASE("Manifest console: a company bids on a tender, sealed in its view, and withdraws")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	HostGovernance(session);
	const std::string tender = TenderFor(
	    Execute(session, "tenders VenueJorvik").text,
	    "RegionGlaukosEast:ProjectBronzeMetallurgy:ItemCopper:");
	CHECK(tender.starts_with("RegionGlaukosEast:ProjectBronzeMetallurgy:ItemCopper:"));
	CHECK(Execute(session, "tenders Nowhere").text == "No tenders at Nowhere.");

	// Another region's tender is in the company's own view once it has bid on it.
	CHECK(Execute(session, "observe Ada").text.find(tender) == std::string::npos);

	// A new bid is revision 0 and shows from 1; a replacement names the revision it replaces.
	Execute(session, std::format("tender bid Ada {} Company1 50000", tender));
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Procurement.Bid: Succeeded");
	const std::string bid =
	    std::format(": a sealed bid of 50000 credits on {}, revision 1, accepted at step ", tender);
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, bid);
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, tender + ": RegionGlaukosEast for");
	Execute(session, std::format("tender bid Ada {} Company1 40000 1 7", tender));
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Procurement.Bid: Succeeded");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Ada").text,
	    std::format(": a sealed bid of 40000 credits on {}, revision 2,", tender));
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, ", 7 credits of influence paid");
	Execute(session, std::format("tender bid Ada {} Company1 30000 1", tender));
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Procurement.Bid: StaleRevision");

	// Another player does not see it, and the host sees every company's.
	Execute(session, "provision Bea \"Bea Co\"");
	Execute(session, "step");
	CHECK(Execute(session, "observe Bea").text.find("sealed bid") == std::string::npos);
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe").text, "a sealed bid of 40000 credits");

	// A contract is the award's: nothing here is awarded, so delivering and abandoning are closed.
	Execute(session, std::format("tender deliver Ada {} Ship1", tender));
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Procurement.Deliver: Closed");
	Execute(session, std::format("tender abandon Ada {}", tender));
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Procurement.Abandon: Closed");

	Execute(session, std::format("tender withdraw Ada {} Company1", tender));
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Procurement.Withdraw: Succeeded");
	CHECK(Execute(session, "observe Ada").text.find("sealed bid") == std::string::npos);
}


TEST_CASE(
    "Manifest console: a player posts a load, another bids and wins it and carries it, each seeing it")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	REQUIRE(Execute(session, "host trading").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Ada \"Ada Co\"").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Bea \"Bea Co\"").kind == ConsoleLine::Kind::Output);
	Execute(session, "step");
	const std::string spawned = Execute(session, "observe Ada").text;
	Execute(
	    session, "trade buy Ada VenueKaupangr ItemFurs 2 " +
	                 Reported(spawned, "VenueKaupangr", "ItemFurs", "ask"));
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Trade.Place: Succeeded");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Ada").text, "at VenueKaupangr: ItemFurs 2 totes available");

	// A post needs its operands, and each verb names what it takes.
	for (const std::string command :
	     {"freight", "freight swap Ada X", "freight list", "freight list A B", "freight cancel Ada",
	      "freight post Ada Company1 ItemFurs VenueKaupangr VenueBreidablik 2 5000 1",
	      "freight post Ada Company1 ItemFurs VenueKaupangr VenueBreidablik 0 5000 1 5",
	      "freight post Ada Company1 ItemFurs VenueKaupangr VenueBreidablik 2 -5 1 5",
	      "freight bid Ada Freight1 Company2", "freight bid Ada Freight1 Company2 5 x",
	      "freight withdraw Ada Freight1", "freight collect Ada Freight1", "freight deliver Ada",
	      "freight abandon"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "freight post Ada Company1 ItemFurs VenueKaupangr").text,
	    "usage: freight post <principal> <company> <item> <origin> <destination> <totes> <most fee> "
	    "<bid days> <delivery days>");

	// Posted, the load is the shipper's contract, and open to every player at its origin.
	CHECK(Execute(session, "freight list VenueKaupangr").text == "No freight at VenueKaupangr.");
	Execute(session, "freight post Ada Company1 ItemFurs VenueKaupangr VenueBreidablik 2 5000 1 30");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Freight.Post: Succeeded");
	const std::string open =
	    "Freight1: Company1 ships 2 totes of ItemFurs from VenueKaupangr to VenueBreidablik, most fee "
	    "5000 credits, Open, published at step ";
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, "\nfreight:\n  " + open);
	MANIFEST_CHECK_CONTAINS(Execute(session, "freight list VenueKaupangr").text, open);
	CHECK(Execute(session, "freight list VenueBreidablik").text == "No freight at VenueBreidablik.");

	// Another player's view holds it once it has bid, its sealed bid theirs alone.
	CHECK(Execute(session, "observe Bea").text.find("Freight1") == std::string::npos);
	Execute(session, "freight bid Bea Freight1 Company2 4000");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Freight.Bid: Succeeded");
	const std::string beas = Execute(session, "observe Bea").text;
	MANIFEST_CHECK_CONTAINS(beas, ": a sealed bid of 4000 credits on Freight1, revision 1,");
	MANIFEST_CHECK_CONTAINS(beas, open);
	const std::string adas = Execute(session, "observe Ada").text;
	CHECK(adas.find("sealed bid") == std::string::npos);
	CHECK(adas.find("Freight1/Company2") == std::string::npos);
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe").text, "a sealed bid of 4000 credits");

	// The bid close awards it to the bid, the bond locked; a carrier's ship at the origin collects.
	MANIFEST_CHECK_CONTAINS(Execute(session, "step 1d").text, "Hosted world at step");
	const std::string awarded = "Awarded, published at step ";
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, awarded);
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Bea").text,
	    ", award Lowest to Company2 for 4000 credits, bond 400, 0 of 2 totes collected by no ship, 0 "
	    "delivered");
	CHECK(Execute(session, "observe Bea").text.find("sealed bid") == std::string::npos);
	Execute(session, "freight collect Ada Freight1 Ship1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Freight.Collect: NotAuthorised");
	Execute(session, "freight collect Bea Freight1 Ship2");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Freight.Collect: Succeeded");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Ada").text, "2 of 2 totes collected by Ship2, 0 delivered");
	Execute(session, "freight deliver Bea Freight1 Ship2");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Freight.Deliver: WrongVenue");

	// Flown to the destination, delivered, paid, and fulfilled for both.
	Execute(session, "travel Bea Ship2 VenueBreidablik");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step 2m").text, "Manifest.Travel.Travel: Succeeded");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step 20d").text, "Ship2's journey to VenueBreidablik: Arrived at step");
	Execute(session, "freight deliver Bea Freight1 Ship2");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Freight.Deliver: Succeeded");
	for (const std::string player : {"Ada", "Bea"})
		MANIFEST_CHECK_CONTAINS(
		    Execute(session, "observe " + player).text, "Fulfilled, published at step ");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Ada").text, "2 of 2 totes collected by Ship2, 2 delivered");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Ada").text, "at VenueBreidablik: ItemFurs 2 totes available");
}


TEST_CASE("Manifest console: a player takes a party waiting at its ship's station, and puts it off")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	REQUIRE(Execute(session, "host trading").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Ada \"Ada Co\"").kind == ConsoleLine::Kind::Output);
	for (const std::string command :
	     {"passengers", "passengers swap Ada X", "passengers list", "passengers list A B",
	      "passengers board Ada Party1", "passengers putoff Ada"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}
	CHECK(Execute(session, "passengers list VenueKaupangr").text == "No passengers at VenueKaupangr.");

	// An hour on, each station has someone waiting.
	Execute(session, "step 1h");
	const std::string listed = Execute(session, "passengers list VenueKaupangr").text;
	MANIFEST_CHECK_CONTAINS(listed, "passengers at VenueKaupangr:\n  Party");
	MANIFEST_CHECK_CONTAINS(listed, " from VenueKaupangr to Venue");
	const std::size_t at = listed.find("Party");
	const std::string party = listed.substr(at, listed.find(' ', at) - at);
	Execute(session, "passengers board Ada " + party + " Ship1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Travel.Board: Succeeded");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Ada").text, "\n    passengers: " + party + " of ");
	Execute(session, "passengers putoff Ada " + party + " Ship1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Travel.PutOff: Succeeded");
	CHECK(Execute(session, "observe Ada").text.find("passengers: ") == std::string::npos);
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, "-20 PassengersFailed");
}


TEST_CASE("Manifest console: a carrier withdraws its bid, and a shipper cancels its open post")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	REQUIRE(Execute(session, "host trading").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Ada \"Ada Co\"").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Bea \"Bea Co\"").kind == ConsoleLine::Kind::Output);
	Execute(session, "step");
	const std::string spawned = Execute(session, "observe Ada").text;
	Execute(
	    session, "trade buy Ada VenueKaupangr ItemFurs 2 " +
	                 Reported(spawned, "VenueKaupangr", "ItemFurs", "ask"));
	Execute(session, "step");
	Execute(session, "freight post Ada Company1 ItemFurs VenueKaupangr VenueBreidablik 2 5000 1 30");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Freight.Post: Succeeded");

	// A bid is replaced at its revision, and withdrawn.
	Execute(session, "freight bid Bea Freight1 Company2 4000");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Freight.Bid: Succeeded");
	Execute(session, "freight bid Bea Freight1 Company2 3000 1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Freight.Bid: Succeeded");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Bea").text,
	    ": a sealed bid of 3000 credits on Freight1, revision 2,");
	Execute(session, "freight withdraw Bea Freight1 Company2");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Freight.Withdraw: Succeeded");
	CHECK(Execute(session, "observe Bea").text.find("sealed bid") == std::string::npos);

	// Only its shipper cancels it, and the goods come back. The venue's list is of what is open alone.
	MANIFEST_CHECK_CONTAINS(Execute(session, "freight list VenueKaupangr").text, "Freight1");
	Execute(session, "freight cancel Bea Freight1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Freight.Cancel: NotAuthorised");
	Execute(session, "freight cancel Ada Freight1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Freight.Cancel: Succeeded");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, ", Cancelled, published at step ");
	CHECK(Execute(session, "freight list VenueKaupangr").text == "No freight at VenueKaupangr.");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Ada").text, "at VenueKaupangr: ItemFurs 2 totes available");
	Execute(session, "freight abandon Bea Freight1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Freight.Abandon: Closed");
}


TEST_CASE(
    "Manifest console: a venue's fees sent as its whole posted classes, refused to one who does "
    "not "
    "operate it")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	HostGovernance(session);
	for (const std::string command :
	     {"fees", "fees Ada VenueJorvik 2 100 2000 2000",
	      "fees Ada VenueJorvik 2 100 2000 2000 50 100 shuttle 60",
	      "fees Ada VenueJorvik 2 100 2000 2000 50 100 shuttle 60 12 titan",
	      "fees Ada VenueJorvik x 100 2000 2000 50 100 shuttle 60 12",
	      "fees Ada VenueJorvik 2 100 2000 2000 50 100 shuttle 60 -12",
	      "fees Ada VenueJorvik 2 3000000000 2000 2000 50 100 shuttle 60 12"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "fees Ada VenueJorvik 2 100 2000 2000 50 100 shuttle 60").text,
	    "usage: fees <principal> <venue> <occupant fee> <arrears rate bps> <upgrade share "
	    "bps> <ship share bps> <handling bps> <haul bps> <class> <docking> <berth>");

	// The AI runs the venue's operator, so no principal's fees are authorised.
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "fees Ada VenueJorvik 2 100 2000 2000 50 100 shuttle 60 12 titan 495000 99000")
	        .text,
	    "Ada's request 1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Company.SetFees: NotAuthorised");
}


TEST_CASE("Manifest console: a private venue's terms, and a company's quote, booking and cancel")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	HostGovernance(session);
	for (const std::string command :
	     {"terms Ada VenueDyflinn", "terms Ada VenueDyflinn x", "booking", "booking quote Ada Ship1",
	      "booking book Ada Ship1 VenueDyflinn first 0 100", "booking nothing Ada Ship1",
	      "booking quote Ada Ship9 VenueDyflinn"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}

	// The AI runs Dyflinn's operator, so no principal's terms are authorised.
	Execute(session, "terms Ada VenueDyflinn 20000 Company1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Travel.SetTerms: NotAuthorised");

	// A quote at revision 0 for each class; a most below it is refused, the priority one booked.
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "booking quote Ada Ship1 VenueDyflinn").text,
	    "Quote for Ship1 at VenueDyflinn, terms revision 0: Standard ");
	Execute(session, "booking book Ada Ship1 VenueDyflinn standard 0 1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Travel.Book: StaleRevision");
	Execute(session, "booking book Ada Ship1 VenueDyflinn priority 0 1000000");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Travel.Book: Succeeded");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "observe Ada").text, "booking: Accepted at VenueDyflinn, Priority, cap ");
	Execute(session, "booking cancel Ada Ship1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Travel.CancelBooking: Succeeded");
	MANIFEST_CHECK_CONTAINS(Execute(session, "observe Ada").text, ", closed Cancelled");
}


TEST_CASE("Manifest console: the port sites in view, and a company's start, delivery and abandoning")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	HostGovernance(session);
	for (const std::string command :
	     {"port", "port sites", "port start Ada VenueGlaukosNorthPort", "port nothing Ada",
	      "port abandon Ada"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}
	for (const std::string command :
	     {"port bid", "port bid Ada VenueGlaukosNorthPort Company1",
	      "port bid Ada VenueGlaukosNorthPort Company1 x",
	      "port bid Ada VenueGlaukosNorthPort Company1 10001",
	      "port upgrade Ada VenueJorvik OfferWarehousing",
	      "port upgrade Ada VenueJorvik OfferWarehousing 0"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}

	// The AI runs Jorvik's operator, so no principal upgrades its station.
	Execute(session, "port upgrade Ada VenueJorvik OfferWarehousing 1");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.UpgradeStation: NotAuthorised");

	// No public port is tendered, so a bid is refused as the world refuses it.
	Execute(session, "port bid Ada VenueGlaukosNorthPort Company1 5000");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Company.BidOperation: Closed");
	const std::string sites = Execute(session, "port sites Ada").text;
	MANIFEST_CHECK_CONTAINS(sites, "A port costs 2000000 credits, 500 bps of it charged at its start");
	MANIFEST_CHECK_CONTAINS(sites, "VenueGlaukosNorthPort, RegionGlaukosNorth's site: open");

	// The starter company cannot pay for one, so it holds nothing: nothing to deliver to or abandon.
	Execute(session, "port start Ada VenueGlaukosNorthPort Company1");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.StartPort: InsufficientFunds");
	Execute(session, "port deliver Ada VenueGlaukosNorthPort Ship1");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Company.DeliverPort: Closed");
	Execute(session, "port abandon Ada VenueGlaukosNorthPort");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.AbandonPort: UnknownTarget");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "port sites Ada").text,
	    "VenueGlaukosNorthPort, RegionGlaukosNorth's site: open");
}


TEST_CASE(
    "Manifest console: the frontier's deposits and concessions in view, and a company's extraction")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	HostGovernance(session);
	for (const std::string command :
	     {"concession", "concession state", "concession start Ada RegionGlaukosSouth Company1",
	      "concession nothing Ada", "concession deliver Ada Extraction1"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}

	// The term is published before anyone builds: no port there, no concession, nothing to exploit.
	const std::string state = Execute(session, "concession state Ada").text;
	MANIFEST_CHECK_CONTAINS(state, "Running 0.00 h. An extraction project takes 1 totes an hour");

	// Cassiopea's employer has begun on a tote of its own.
	MANIFEST_CHECK_CONTAINS(state, "RegionCassiopeaLowlands, Resource world: 479 ItemTin, the core");
	MANIFEST_CHECK_CONTAINS(
	    state, "RegionGlaukosSouth, Developed world: 480 ItemTin, frontier: its first port's company "
	           "is granted 72.00 h");
	Execute(session, "concession start Ada RegionGlaukosSouth Company1 VenueJorvik");
	MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, "Manifest.Company.StartExtraction: Closed");
	Execute(session, "concession deliver Ada Extraction1 Ship1");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.DeliverExtraction: UnknownTarget");

	// A colony (L87, L110): its claim's deposit more than the starter company has, so it holds
	// nothing: nothing to supply or abandon.
	MANIFEST_CHECK_CONTAINS(
	    state,
	    "A colony's claim holds 100000 credits for 21 days, 2000 basis points of them kept if it "
	    "lapses or is abandoned; it fails after 10 days in a row short of more than 1% of a need, "
	    "counted with a market to buy from or 21 days after it was founded with none. It brings 1000 "
	    "people, founded with: 4 "
	    "ItemHabitatModule");
	MANIFEST_CHECK_CONTAINS(
	    state,
	    ". 30 days of Atmosphere take, each: 20 ItemNitrogen 1 ItemMachinery. 30 days of Biosphere");
	Execute(session, "concession colony Ada RegionGlaukosSouth Company1 Southmark");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.StartColony: InsufficientFunds");
	Execute(session, "concession supply Ada Colony1 Ship1");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.DeliverColony: UnknownTarget");
	Execute(session, "concession abandon Ada Colony1");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.AbandonColony: UnknownTarget");
}


namespace
{
#if defined(NDEBUG) && !__has_feature(address_sanitizer)
constexpr bool kOptimised = true;
#else
constexpr bool kOptimised = false;
#endif
// Phestos to Briseis on the manned profile through the console's long step, its quiet steps passed over
// (Jettison::Sim::Quiet), in seconds: the best of three in Lythir's release build, measured again
// 2026-11-23 at W12's slice 3 (3.48 to 3.52 s over five runs). L27's 2.37 s had grown to 3.46 s
// with the economy built since, leaving under 3% before the limit. Stepped, it took 4 min 50 s.
constexpr double kJourneySeconds = 3.50;
} // namespace


// A journey dearer than half as much again as it was fails. Timed only in an optimised build
// without sanitisers, alone (its ctest runs serially), and not on CI, whose machines are not
// Lythir.
TEST_CASE("Manifest console: Phestos to Briseis within its time budget" * doctest::skip())
{
	if (!kOptimised || std::getenv("CI") != nullptr)
	{
		MESSAGE("untimed: not an optimised build without sanitisers, or on CI");
		return;
	}
	double best = std::numeric_limits<double>::infinity();
	for (int run = 0; run < 3; ++run)
	{
		ManifestConsole session{MANIFEST_MOD_DIRECTORY};
		REQUIRE(Execute(session, "host trading").kind == ConsoleLine::Kind::Output);
		REQUIRE(Execute(session, "provision Ada \"Ada Co\"").kind == ConsoleLine::Kind::Output);
		Execute(session, "step");
		Execute(session, "travel Ada Ship1 VenueBreidablik");
		const auto start = std::chrono::steady_clock::now();
		MANIFEST_CHECK_CONTAINS(Execute(session, "step 5d").text, "Arrived");
		const std::chrono::duration<double> taken = std::chrono::steady_clock::now() - start;
		best = std::min(best, taken.count());
	}
	MESSAGE(std::format("{:.2f} s from Phestos to Briseis, against {:.2f}", best, kJourneySeconds));
	CHECK(best <= 1.5 * kJourneySeconds);
}


TEST_CASE("Manifest console: what a stargate expedition costs and needs, and a company's expedition")
{
	ManifestConsole session{MANIFEST_MOD_DIRECTORY};
	REQUIRE(Execute(session, "host stargates").kind == ConsoleLine::Kind::Output);
	REQUIRE(Execute(session, "provision Ada \"Ada Co\"").kind == ConsoleLine::Kind::Output);
	Execute(session, "step");
	for (const std::string command :
	     {"expedition", "expedition fund Ada Company1 VenueBifrost", "expedition nothing Ada",
	      "expedition launch Ada"})
	{
		CAPTURE(command);
		CHECK(Execute(session, command).kind == ConsoleLine::Kind::Error);
	}
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "expedition state Ada").text,
	    "Running 0.00 h. An expedition's services cost 4000000 credits, 500 bps of them charged");

	// A starting company cannot fund one; nor is there one to equip or launch.
	Execute(
	    session,
	    "expedition fund Ada Company1 VenueBifrost GateAriadneFrontier SystemUndina GateZeliaFrontier");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.FundExpedition: InsufficientFunds");

	// With no target jump point, to a gate site of its own (L11): sent, and refused alike.
	Execute(session, "expedition fund Ada Company1 VenueBifrost GateAriadneFrontier SystemPylos");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.FundExpedition: InsufficientFunds");
	Execute(session, "expedition deliver Ada Expedition1 Ship1");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.DeliverExpedition: UnknownTarget");
	Execute(session, "expedition launch Ada Expedition1");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.LaunchExpedition: UnknownTarget");
	Execute(session, "expedition ban Ada Expedition1 Company1");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.SetPairBans: UnknownTarget");
	Execute(session, "expedition outage Ada Expedition1 3");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.SetPairOutage: UnknownTarget");
	CHECK(Execute(session, "expedition outage Ada Expedition1").kind == ConsoleLine::Kind::Error);

	// A government's (L88), by the principal directing it, which no one does of an AI's; and its
	// cancellation, extension and cap, sent and refused alike.
	Execute(
	    session, "expedition fund-public Ada RegionAriadneBifrost VenueBifrost GateAriadneFrontier "
	             "SystemUndina GateZeliaFrontier");
	MANIFEST_CHECK_CONTAINS(
	    Execute(session, "step").text, "Manifest.Company.FundExpedition: NotAuthorised");
	for (const auto &[command, refused] :
	     {std::pair{"expedition cancel Ada Expedition1", "CancelExpedition: UnknownTarget"},
	      std::pair{"expedition extend Ada Expedition1", "ExtendExpedition: UnknownTarget"},
	      std::pair{"expedition raise Ada Expedition1 500", "RaiseExpeditionCap: UnknownTarget"}})
	{
		CAPTURE(command);
		Execute(session, command);
		MANIFEST_CHECK_CONTAINS(Execute(session, "step").text, refused);
	}
	CHECK(Execute(session, "expedition raise Ada Expedition1 0").kind == ConsoleLine::Kind::Error);
}


TEST_CASE(
    "Manifest console: a public port's operation and a venue's bookings are in view, and a bid is "
    "sealed")
{
	namespace World = Manifest::World;
	constexpr std::string_view kNorth = "VenueGlaukosNorthPort";
	constexpr std::string_view kJorvik = "VenueJorvik";
	Served served{"governance"};
	const std::string endpoint = served.Endpoint();
	const Manifest::Test::TempFile servers{std::format(
	    "version: 1\nservers:\n  - endpoint: {}\n    key: {}\n", endpoint, served.key.publicKey)};
	ManifestConsole session{MANIFEST_MOD_DIRECTORY, servers.Path()};
	std::vector<std::string> printed;

	// Both ends polled, and the world stepped and published with each poll, until done holds.
	const auto pump = [&](const std::function<bool()> &done)
	{
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{10};
		while (!done() && std::chrono::steady_clock::now() < deadline)
		{
			served.pSession->World().Step();
			served.pServer->Publish();
			served.pServer->Poll(std::chrono::milliseconds{1});
			std::ranges::move(session.Poll(), std::back_inserter(printed));
		}
		return done();
	};
	Execute(session, "connect " + endpoint + " " + served.ada);
	REQUIRE(pump(
	    [&]
	    {
		    return std::ranges::any_of(
		        printed, [](const std::string &line) { return line.starts_with("Connected to"); });
	    }));
	Execute(session, "provision Ada \"Ada Freight\"");
	REQUIRE(
	    pump([&] { return Execute(session, "observe").text.find("Company1") != std::string::npos; }));
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*served.pSession);
	entt::registry &registry = served.pSession->World().Registry();
	const auto seen = [&](std::string_view command, std::string_view expected)
	{
		std::string text;
		const bool found = pump(
		    [&]
		    {
			    text = Execute(session, command).text;
			    return text.find(expected) != std::string::npos;
		    });
		CHECK_MESSAGE(found, text);
		return text;
	};

	// Fixture bootstrap: the north port's operation tendered, and Ada directing the organisation that
	// runs Jorvik, where her ship is booked.
	registry
	    .emplace<World::Operation>(
	        services.identities.Require(World::Kind::Market, std::string{kNorth}))
	    .bidClose = 1'000'000;
	const std::string &operatorId =
	    registry
	        .get<World::Broker>(services.identities.Require(World::Kind::Broker, std::string{kJorvik}))
	        .operatorId;
	registry
	    .get<World::Organisation>(services.identities.Require(World::Kind::Organisation, operatorId))
	    .principalId = "Ada";
	registry
	    .emplace_or_replace<World::Booking>(
	        services.identities.Require(World::Kind::Ship, "Ship1"),
	        World::Booking{
	            .venueId = std::string{kJorvik}, .companyId = "Company1", .arriveBy = 1'000'000})
	    .priority = World::PriorityClass::Priority;
	seen(
	    "port sites", "VenueGlaukosNorthPort, RegionGlaukosNorth's site: public port, run by its "
	                  "region, its operation tendered until step 1000000");

	// The bid, sent as the console's command, is sealed: it is in the bidder's view.
	CHECK(
	    Execute(session, "port bid VenueGlaukosNorthPort Company1 4000").text ==
	    "Sent request 2 to the server.");
	const std::string sites = seen("port sites", "a sealed bid of 4000 bps by Company1");
	MANIFEST_CHECK_CONTAINS(sites, "its operation tendered until step 1000000");

	// The venue's owner sees the bookings there.
	const std::string state = seen("observe", "bookings at the venues you operate:");
	MANIFEST_CHECK_CONTAINS(
	    state, "Ship1: Accepted of Company1 at VenueJorvik, Priority, cap 0 credits");
	CHECK(Execute(session, "disconnect").text == "Disconnected from " + endpoint + ".");
}
