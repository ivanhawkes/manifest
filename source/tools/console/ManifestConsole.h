#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/console/Console.h>
#include <jettison/host/Session.h>

#include <manifest/command/Request.h>
#include <manifest/content/Content.h>
#include <manifest/progression/ProgressionManager.h>
#include <manifest/query/Query.h>
#include <manifest/remote/Client.h>
#include <manifest/sim/Simulation.h>

namespace Manifest::Tools
{
// Host-side development commands, registered with the same console as Jettison's shell.
// Rendering, refresh and transcripts belong to the frontend; no terminal is needed here.
// Two kinds of command, kept apart: the sandbox's (generate, tick, upgrade and the rest) play the
// local development simulation, which no player shares; the hosted ones (host, observe, provision,
// cargo, trade, cancel, report, travel, service, fit, policy, refuel, fees, found, tender, freight,
// project, development, tax, fare, step, stop) go through the hosted world's admission and queries, as
// a player's would, and book shows a venue's orders as the host sees them, a development view, where a
// player's observe shows only the published market reports, live where their fleet is docked (W07).
// There is at most one hosted world, the one host started, and nothing in the sandbox reaches it.
// Connected to a server (connect), observe and the players' requests go to it instead, as the token's
// actor.
class ManifestConsole
{
  public:
	// The content is the Manifest package, a directory or a pack, which load mounts on its own. connect
	// pins the key the server list gives its endpoint (Remote::ReadServers), Host::DefaultServers when
	// none is given.
	explicit ManifestConsole(std::string contentSource, std::filesystem::path servers = {});

	ManifestConsole(const ManifestConsole &) = delete;

	ManifestConsole &operator=(const ManifestConsole &) = delete;

	Jettison::Console::Console &GetConsole()
	{
		return m_console;
	}

	const Manifest::Core::Simulation &GetSimulation() const
	{
		return m_simulation;
	}

	const std::string &ContentSource() const
	{
		return m_contentSource;
	}

	bool IsConfigurationLoaded() const
	{
		return m_configLoaded;
	}

	bool IsQuitRequested() const
	{
		return m_quitRequested;
	}

	// The hosted world's completed steps; none before host.
	std::optional<std::uint64_t> HostedStep() const;

	// The server connect reached, while connected, connecting or reconnecting after a lost connection.
	const Remote::Client *Connected() const
	{
		return m_pRemote.get();
	}

	// The run of steps under way (step), as the steps it has taken and the steps it asked for.
	std::optional<std::pair<std::uint64_t, std::uint64_t>> Stepping() const;

	// What happened since the last call, as lines for the frontend to print: a run of steps carried
	// on for at most a slice and its report once it ends, then what the server sent, the welcome,
	// each request's receipt and outcome, and why the connection closed. A frontend calls it often
	// while a run is under way; it waits for nothing.
	std::vector<std::string> Poll();

  private:
	using Arguments = std::span<const std::string>;

	// A run of steps, taken a slice at a time so that the frontend reads its input between them.
	struct Run
	{
		std::uint64_t steps{};
		std::uint64_t taken{};

		// The ships on a journey since the run began; the first whose journey ends ends the run.
		std::vector<entt::entity> underWay;
		entt::entity ended{entt::null};
	};

	// The server connect named, kept to dial it again after a lost connection.
	struct Link
	{
		std::string endpoint;
		std::string address;
		std::uint16_t port{};
		std::string key;
		std::string token;
	};

	using Handler = std::function<std::string(Arguments)>;

	void RegisterCommands();

	void RegisterCommand(
	    std::string name, std::string help, std::size_t minimum, std::size_t maximum, Handler run);

	std::string CommandVersion();

	std::string CommandStatus();

	std::string CommandLoad(const std::string &source);

	std::string CommandGenerate(Arguments arguments);

	std::string CommandList();

	std::string CommandShow(const std::string &argument);

	std::string CommandPrices(Arguments arguments);

	std::string CommandPlan(Arguments arguments);

	std::string CommandTick(Arguments arguments);

	std::string CommandSkills();

	std::string CommandUpgrade(const std::string &argument);

	std::string CommandHost(const std::string &scenario);

	std::string CommandObserve(Arguments arguments);

	// What is listed at a venue: its tenders, its freight contracts, its warehouse receipts or forward
	// contracts offered, its auctions, its loans asked for or the passengers waiting.
	enum class Listing
	{
		Tenders,
		Freight,
		Receipts,
		Forwards,
		Auctions,
		Loans,
		Passengers
	};

	std::string CommandTenders(const std::string &venueId, Listing listing = Listing::Tenders);

	std::string CommandProvision(
	    const std::string &principalId, const std::string &companyName, const std::string &shipName);

	std::string CommandCargo(Arguments arguments);

	std::string CommandTrade(Arguments arguments);

	std::string CommandCancel(Arguments arguments);
	std::string CommandLeaveGate(Arguments arguments);

	std::string CommandReport(Arguments arguments);

	std::string CommandTravel(Arguments arguments);

	std::string CommandService(Arguments arguments);

	std::string CommandFit(Arguments arguments);

	// What the offer's tier costs at the station the ship is docked at, from the principal's snapshot
	// (SnapshotFor); 0 where it shows none, for the command to say why.
	std::int64_t UpgradeQuote(
	    const std::string &principalId, const std::string &shipId, const std::string &offerId);

	// Buys a hull and sells a ship (L48), as fit buys a system.
	std::string CommandShip(Arguments arguments);

	// What the hull costs at the venue, from the principal's snapshot (SnapshotFor); 0 where it shows
	// none, for the command to say why.
	std::int64_t HullQuote(
	    const std::string &principalId, const std::string &venueId, const std::string &hullId);

	std::string CommandPolicy(Arguments arguments);

	std::string CommandRoute(Arguments arguments);

	std::string CommandRefuel(Arguments arguments);
	std::string CommandInsure(Arguments arguments);

	std::string CommandFees(Arguments arguments);

	std::string CommandFound(Arguments arguments);
	std::string CommandBuy(Arguments arguments);
	std::string CommandLobby(Arguments arguments);
	std::string CommandAccount(Arguments arguments);

	std::string CommandTender(Arguments arguments);

	std::string CommandFreight(Arguments arguments);

	std::string CommandPassengers(Arguments arguments);

	std::string CommandReceipt(Arguments arguments);

	std::string CommandForward(Arguments arguments);

	std::string CommandAuction(Arguments arguments);

	std::string CommandLoan(Arguments arguments);

	std::string CommandProject(Arguments arguments);

	std::string CommandDevelopment(Arguments arguments);

	std::string CommandTax(Arguments arguments);

	std::string CommandQuota(Arguments arguments);

	std::string CommandWage(Arguments arguments);

	std::string CommandIncome(Arguments arguments);

	std::string CommandFines(Arguments arguments);
	std::string CommandBan(Arguments arguments);

	std::string CommandForgive(Arguments arguments);

	std::string CommandCredit(Arguments arguments);

	std::string CommandFare(Arguments arguments);
	std::string CommandHaul(Arguments arguments);

	std::string CommandTerms(Arguments arguments);

	std::string CommandBooking(Arguments arguments);

	// A private venue's price for the ship (L04), from the principal's snapshot when hosted, or the
	// server's latest when connected, at its fees and terms there and the content's bookings tuning.
	std::string Quote(
	    const std::string &shipId, const std::string &venueId, const std::string &principalId);

	// The players' port construction (L05): start, deliver and abandon queued, and the scenario's port
	// sites with what the principal's snapshot shows of each (Ports).
	std::string CommandPort(Arguments arguments);

	// The scenario's port sites, the tuning's port, and each site's construction, from the principal's
	// snapshot when hosted, or the server's latest when connected.
	std::string Ports(const std::string &principalId);

	// The principal's snapshot when hosted, with its world's content, or the server's latest and the
	// console's content when connected; none before the server has sent one.
	std::optional<std::pair<Query::Snapshot, const Content::ContentSet *>> SnapshotFor(
	    const std::string &principalId);

	// The frontier's concessions and extraction (L06): start and deliver queued, and the regions'
	// deposits, concessions and extraction projects the principal's snapshot shows (Concessions).
	std::string CommandConcession(Arguments arguments);

	// The running clock, each region with deposits, its concession, and each extraction project, from
	// the principal's snapshot when hosted, or the server's latest when connected.
	std::string Concessions(const std::string &principalId);

	// The stargate expeditions (L09): fund, deliver and launch queued, and the expeditions the
	// principal's snapshot shows (Expeditions).
	std::string CommandExpedition(Arguments arguments);

	// What an expedition costs and needs, and each expedition, its phase, terms and running times,
	// from the principal's snapshot when hosted, or the server's latest when connected.
	std::string Expeditions(const std::string &principalId);

	std::string CommandBook(Arguments arguments);

	std::string CommandStep(Arguments arguments);

	std::string CommandStop();

	// Steps the run for at most the budget; true once it is over.
	bool Advance(std::chrono::milliseconds budget);

	// What the run did, and the requests it ran; the run is over.
	std::string StepReport(bool stopped);

	std::string CommandConnect(const std::string &endpoint, const std::string &token);

	std::string CommandDisconnect();

	// A new connection to the link's server, its world content to check the server's against the
	// console's own. Throws std::runtime_error when the address does not resolve.
	std::unique_ptr<Remote::Client> Dial(const Link &link) const;

	// The lines a welcome prints, and the requests not heard complete sent again under their own
	// sequences, after a reconnect.
	void TakeWelcome(std::vector<std::string> &lines);

	// Drops the requests not heard complete with the link they were sent on: nothing, or the sentence
	// naming them, for a closing line to end with.
	std::string Abandon();

	std::string Admit(
	    const Command::Actor &actor, std::string_view command, std::uint32_t version,
	    std::span<const std::byte> payload);

	std::string Send(
	    std::string_view command, std::uint32_t version, std::span<const std::byte> payload);

	// A player's request: the operands follow the principal at arguments[first], which is not given
	// when connected, as the actor is the token's. Throws the usage for any other count.
	Arguments Operands(
	    Arguments arguments, std::size_t first, std::size_t count, std::string_view usage) const;

	// The same, for a form of named operands, the last `optional` of them optional: the usage lists
	// them.
	Arguments Operands(
	    Arguments arguments, std::size_t first, std::string_view head,
	    std::span<const std::string_view> names, std::size_t optional) const;

	std::string Queue(
	    Arguments arguments, std::size_t first, std::string_view command, std::uint32_t version,
	    std::span<const std::byte> payload);

	Jettison::Host::Session &Hosted();

	Manifest::Content::ContentSet m_content;

	// The content of the scenario a server names, which the views of its snapshots read (a port's
	// sites, a venue's prices), loaded at the first and kept for the scenario's name.
	std::optional<Manifest::Content::ContentSet> m_scenarioContent;
	std::string m_scenarioName;
	Manifest::Core::Simulation m_simulation;
	Manifest::Core::ProgressionManager m_progression;

	std::string m_contentSource;
	bool m_configLoaded{false};
	bool m_quitRequested{false};

	std::unique_ptr<Jettison::Host::Session> m_pHosted;

	// Requests admitted here whose results step has not yet printed, oldest first.
	std::vector<std::pair<Command::Actor, std::uint64_t>> m_unreported;
	std::optional<Run> m_run;

	std::filesystem::path m_servers;
	std::unique_ptr<Remote::Client> m_pRemote;
	Link m_link;

	// What the link has sent and not yet heard complete or refused.
	Remote::Outbox m_outbox;

	// The venue whose tenders, freight, receipts, forward contracts, auctions or loans the server was
	// last asked for, and whether they are still to print.
	std::string m_watched;
	bool m_tendersAwaited{false};
	bool m_freightAwaited{false};
	bool m_passengersAwaited{false};
	bool m_receiptsAwaited{false};
	bool m_forwardsAwaited{false};
	bool m_auctionsAwaited{false};
	bool m_loansAwaited{false};

	Jettison::Console::Console m_console;
};
} // namespace Manifest::Tools
