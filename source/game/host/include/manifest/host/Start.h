#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/host/Session.h>
#include <jettison/host/WorldContent.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/vfs/Mount.h>

#include <manifest/command/Requests.h>
#include <manifest/content/Content.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Identities.h>

namespace Manifest::Host
{
// What a host and the validator run on, given to both the same way: the Manifest package, the
// overlays mounted over it in order, a later one winning, and the scenario, which names its game
// mode. Nothing is found from the working directory; the package is the one beside the executable
// (DefaultContent) unless one is given.
struct Options
{
	std::filesystem::path content;
	std::vector<std::filesystem::path> overlays;
	std::string scenario;

	// A dedicated server's: the overlays for the client alone (side: client) are left out before the
	// rest are checked (Jettison::Host::Options::server).
	bool server{};
};

// The options as a usage line writes them.
inline constexpr std::string_view kOptionsUsage =
    "[--content <directory-or-pack>] [--overlay <directory-or-pack>]... --scenario <name>";

// The step every world Start makes steps at, in seconds: the one Jettison's docking and physics are
// tested at (D-086), and what a client reads a server's snapshot's step by.
inline constexpr double kFixedStep = 1.0 / 60.0;

// Reads the options from a command line, leaving every other argument in `rest`, in order, the
// content DefaultContent() when --content is not given. None when --scenario is missing, --content
// or --scenario is given twice, or an option has no value. Throws as DefaultContent does.
std::optional<Options> ParseOptions(
    std::span<const std::string_view> arguments, std::vector<std::string_view> &rest);

// The sources in mount order: the package as "manifest", then each overlay as "mod:<identifier>", as
// Jettison's shell mounts a player's mod, its identifier its directory's name or its pack's without
// ".pack"; a later overlay's requires names an earlier one so. Throws Jettison::Host::StartupError in
// the mount phase for an identifier already mounted.
std::vector<Jettison::Vfs::Mount> Mounts(const Options &options);

// Starts Manifest on the sources, mounted read-only: no user mods, no writable overlay. The first
// must be the Manifest package: a mod.yaml naming it, with its release and engine requirement
// given. Every package's engine requirement and required packages are satisfied, and the
// definitions are loaded and checked as one content set for the scenario
// (Manifest::Content::LoadScenario). The world it starts steps at 1/60 s (D-086) and holds the
// scenario's state (Manifest::World::CreateInitialState), its stations (Manifest::Travel::OpenStations)
// the brokers' first quotes (Manifest::Trade::Quote), its employers' first batches started part done
// (Manifest::Trade::Stagger) and its NPC traders (Manifest::Policy::ProvisionTraders). The mods'
// scripts run beside it, as in a client playing alone (Jettison::Host::Options::scripts): they observe
// and keep keys, and send no command, since no command of Manifest's is one a script may send (D-004),
// so the game names no sender. Throws Jettison::Host::StartupError naming the phase, the source and the
// cause, having released everything it acquired.
std::unique_ptr<Jettison::Host::Session> Start(const Options &options);

// Manifest's game for a session of the scenario: what Start composes, and what the graphical client
// hands Jettison's shell, which starts it through a session of its own over the engine's assets
// ("engine", mounted first). Its package is then the first source that is not the engine's.
std::unique_ptr<Jettison::Host::Game> MakeGame(std::string scenario);

// The services of a started session's world, which it owns: what a frontend admits requests to and
// observes through, with the world. Throws std::bad_cast for a session Start did not return.
struct Services
{
	World::Identities &identities;
	Command::Requests &requests;
	const Travel::Fleet &fleet;
	const Content::ContentIdentity &content;
};

Services HostedServices(Jettison::Host::Session &session);

// The same of a game MakeGame made, once a session has started it, wherever the session is held.
// Throws std::bad_cast for another game, and std::logic_error for one no session has started.
Services HostedServices(Jettison::Host::Game &game);

// The world content of the session that started a game MakeGame made, read from that session's own
// mounts as they were mounted: what a client playing it checks a server's against. Throws as
// HostedServices does, and as Jettison::Host::DescribeWorldContent does.
Jettison::Host::WorldContent HostedContent(Jettison::Host::Game &game);

// What Start loads, with no world: the same sources, package rules and content set, the timings
// in the steps of Start's world as its registration works them out (World::PeriodsOf,
// World::MarketStepsOf) and the policies' scripts (Policy::TradeScripts), failing as Start fails. The
// validator's check.
Content::ContentSet Validate(const Options &options);

// The world content of the sources, mounted as Start mounts them, with no world: what a client
// checks a server's welcome against (Jettison::Host::DescribeWorldContent). Throws as a mount does.
Jettison::Host::WorldContent DescribeContent(const Options &options);

// The world stepped on to the step, its quiet steps passed over (Jettison::Sim::SimWorld::FastForward,
// which stops at each step a system must run in, so it is called until the step is reached): how many
// of its calls ran a single step, the steps a run's time goes on. onEvents, when given, takes what the
// world raised after each call; without it the events stay queued.
std::uint64_t ForwardTo(
    Jettison::Sim::SimWorld &world, std::uint64_t step,
    const std::function<void(std::vector<Jettison::Sim::SimEvent>)> &onEvents = {});

// For ForwardTo's onEvents: the events taken and dropped, for a caller that reads the world instead.
inline constexpr auto kDropEvents = [](const std::vector<Jettison::Sim::SimEvent> &) {};
} // namespace Manifest::Host
