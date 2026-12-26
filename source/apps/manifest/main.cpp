// manifest <options> --check-startup (Manifest::Host::kOptionsUsage): starts Manifest on the content,
// reports it ready, shuts down and exits 0.
// manifest <options> --serve [--world <directory>] [--tokens <file>] [--key <file>]
// [--address <ipv4>] [--port <n>] [--flush-seconds <n>] [--snapshot-seconds <n>]
// [--backups <directory>] [--status-seconds <n>] [--speed <n>]: the dedicated server. It holds the
// world's directory, makes the world there or recovers it from its newest snapshot and the journal
// after it, then steps it unattended at its fixed step, with or without clients. It writes what has run
// to the journal every flush interval, 30 s unless given, which is the most a crash loses, and a
// snapshot every snapshot interval, an hour unless given (Manifest::Host::Journal), with a backup of
// each in the directory for them, outside the world's. It admits the clients the token file names
// (manifest-token), sealing every connection to keys made with the secret key manifest-token key wrote,
// whose public half each client pins, and stops cleanly on SIGINT or SIGTERM: it admits nothing more,
// runs what it admitted in one last step, answers it and writes a snapshot, losing nothing. The port
// defaults to 0, an ephemeral one, which the serving line names, with the public half of the key. Every
// status interval, a minute unless given, it logs a status line of what a soak watches (L01). A speed,
// a development option, steps the world that many times faster than the wall clock. manifest <options>
// --restore <backup> [--world <directory>]: restores the backup into the directory, which must be
// empty, and recovers it to check it, for --serve to serve. The backup is only read. The world, its
// backups, the token file and the key default to Manifest::Host::DefaultWorld's and the others', each
// directory made private when it is first written to. A server's crash writes a report
// (Jettison::Platform::InstallCrashHandler) to $XDG_STATE_HOME/manifest/crashes. A failed start-up
// exits 1, a bad command line 2.
#include <manifest/command/Requests.h>
#include <manifest/company/Company.h>
#include <manifest/host/ActivityLog.h>
#include <manifest/host/Journal.h>
#include <manifest/host/Locations.h>
#include <manifest/host/RunningTime.h>
#include <manifest/host/Start.h>
#include <manifest/host/WorldDirectory.h>
#include <manifest/remote/Server.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/core/Bytes.h>
#include <jettison/core/Log.h>
#include <jettison/core/Text.h>
#include <jettison/net/Protocol.h>
#include <jettison/platform/Crash.h>
#include <jettison/platform/Paths.h>
#include <jettison/script/ScriptHost.h>
#include <jettison/sim/Events.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/time/FixedStep.h>

#include <unistd.h>

namespace
{
constexpr Jettison::Core::Category kManifest{"manifest"};

// How long the server waits for a request between steps, and at a clean stop for its clients to
// acknowledge their last replies: a client on a LAN answers in milliseconds, one gone never.
constexpr std::chrono::milliseconds kPollWait{10};
constexpr std::chrono::milliseconds kStopWait{2'000};

// The most steps a turn of the loop takes, a second of them: a snapshot of 60 players' world stalled
// the loop for 0.2 s, written on it (L01, measured 2026-12-07), and its serialising still holds it,
// which steps of about 0.1 ms then catch up. Time past it is dropped. A fast server's turn is the steps
// of 133 ms at its speed if that is more, so that it still polls its clients within their timeout; the
// most speed keeps the count an int.
constexpr int kMostStepsATurn = 60;
constexpr int kFastStepsATurn = 8;
constexpr std::uint32_t kMostSpeed = 1'000'000;

volatile std::sig_atomic_t g_stopping = 0;


int Usage()
{
	// The usage line goes to stderr directly, as the engine shell's does; the exit status pairs it.
	const std::string_view options = Manifest::Host::kOptionsUsage;
	std::fputs(
	    std::format(
	        "usage: manifest {} --check-startup\n"
	        "       manifest {} --serve [--world <directory>] [--tokens <file>] [--key <file>] "
	        "[--address <ipv4>] [--port <n>] [--flush-seconds <n>] [--snapshot-seconds <n>] "
	        "[--backups <directory>] [--status-seconds <n>] [--speed <n>]\n"
	        "       manifest {} --restore <backup> [--world <directory>]\n",
	        options, options, options)
	        .c_str(),
	    stderr);
	return Jettison::Core::kUsageExitCode;
}


// A place an option names, or none for its default.
using Place = std::optional<std::filesystem::path>;


// The place given, or the default, whose directory is made private to its owner when it is missing.
std::filesystem::path ResolvePlace(const Place &place, std::filesystem::path (*fallback)())
{
	if (place)
		return *place;
	std::filesystem::path path = fallback();
	Manifest::Host::MakePrivateDirectories(path.parent_path());
	return path;
}


struct Serve
{
	Place world;
	Place tokens;
	Place key;
	Place backups;

	// The settings file, and the endpoint's settings the command line gives over it.
	Place settings;
	std::optional<std::string> address;
	std::optional<std::uint16_t> port;

	// What a crash may lose, and what a start may replay (D-113).
	std::uint32_t flushSeconds{30};
	std::uint32_t snapshotSeconds{3'600};

	// How often the status line is logged.
	std::uint32_t statusSeconds{60};

	// Simulated seconds a real second, for development: the intervals above but the status line's are
	// simulated time, so a fast server writes that much more often.
	std::uint32_t speed{1};
};


// None unless the rest is --serve then the optional world, tokens, key, settings, endpoint, intervals,
// backups and speed, each once, an interval at least a second.
std::optional<Serve> ParseServe(const std::vector<std::string_view> &rest)
{
	if (rest.empty() || rest[0] != "--serve" || rest.size() % 2 == 0)
		return std::nullopt;
	Serve serve;
	bool directory = false;
	bool tokens = false;
	bool key = false;
	bool address = false;
	bool port = false;
	bool flush = false;
	bool snapshot = false;
	bool backups = false;
	bool settings = false;
	bool status = false;
	bool speed = false;
	for (std::size_t index = 1; index < rest.size(); index += 2)
	{
		const std::string_view value = rest[index + 1];
		if (rest[index] == "--world" && !std::exchange(directory, true))
			serve.world = value;
		else if (rest[index] == "--tokens" && !std::exchange(tokens, true))
			serve.tokens = value;
		else if (rest[index] == "--key" && !std::exchange(key, true))
			serve.key = value;
		else if (rest[index] == "--backups" && !std::exchange(backups, true))
			serve.backups = value;
		else if (rest[index] == "--settings" && !std::exchange(settings, true))
			serve.settings = value;
		else if (rest[index] == "--address" && !std::exchange(address, true))
			serve.address = value;
		else if (rest[index] == "--port" && !std::exchange(port, true))
		{
			serve.port = Jettison::Core::ParseNumber<std::uint16_t>(value);
			if (!serve.port)
				return std::nullopt;
		}
		else if (rest[index] == "--flush-seconds" && !std::exchange(flush, true))
		{
			serve.flushSeconds = Jettison::Core::ParseNumber<std::uint32_t>(value).value_or(0);
			if (serve.flushSeconds == 0)
				return std::nullopt;
		}
		else if (rest[index] == "--snapshot-seconds" && !std::exchange(snapshot, true))
		{
			serve.snapshotSeconds = Jettison::Core::ParseNumber<std::uint32_t>(value).value_or(0);
			if (serve.snapshotSeconds == 0)
				return std::nullopt;
		}
		else if (rest[index] == "--status-seconds" && !std::exchange(status, true))
		{
			serve.statusSeconds = Jettison::Core::ParseNumber<std::uint32_t>(value).value_or(0);
			if (serve.statusSeconds == 0)
				return std::nullopt;
		}
		else if (rest[index] == "--speed" && !std::exchange(speed, true))
		{
			serve.speed = Jettison::Core::ParseNumber<std::uint32_t>(value).value_or(0);
			if (serve.speed == 0 || serve.speed > kMostSpeed)
				return std::nullopt;
		}
		else
			return std::nullopt;
	}
	return serve;
}


// The bytes of the files under the directory, 0 for one that cannot be read.
std::uintmax_t DirectoryBytes(const std::filesystem::path &path)
{
	std::uintmax_t bytes = 0;
	std::error_code error;
	for (std::filesystem::recursive_directory_iterator entry{path, error}, end; !error && entry != end;
	     entry.increment(error))
	{
		std::error_code sized;
		const std::uintmax_t size = entry->is_regular_file(sized) ? entry->file_size(sized) : 0;
		if (!sized)
			bytes += size;
	}
	return bytes;
}


// The process's resident memory, from /proc as the server's hosts (Linux) give it; 0 when unread.
std::uint64_t ResidentBytes()
{
	std::ifstream statm{"/proc/self/statm"};
	std::uint64_t pages = 0;
	std::uint64_t resident = 0;
	if (!(statm >> pages >> resident))
		return 0;
	return resident * static_cast<std::uint64_t>(sysconf(_SC_PAGESIZE));
}


double Milliseconds(std::chrono::nanoseconds duration)
{
	return std::chrono::duration<double, std::milli>(duration).count();
}


// What a soak watches (L01), gathered between status lines: the longest wait-and-admit of a poll,
// advance and publish, and the time the step could not keep to the clock.
struct Status
{
	std::chrono::nanoseconds longestPoll{};
	std::chrono::nanoseconds longestAdvance{};
	std::chrono::nanoseconds longestPublish{};
	double dropped{0.0};
	std::chrono::steady_clock::time_point due;

	// The sealed bytes sent and received by the last line, and when it was logged.
	std::uint64_t sent{0};
	std::uint64_t received{0};
	std::chrono::steady_clock::time_point since;
};


// Bytes either way, every channel's together.
std::uint64_t Bytes(const std::array<Jettison::Net::Count, Jettison::Net::kChannelCount> &counts)
{
	std::uint64_t bytes = 0;
	for (const Jettison::Net::Count &count : counts)
		bytes += count.bytes;
	return bytes;
}


void LogStatus(
    Status &status, const Jettison::Sim::SimWorld &world, Manifest::Host::Journal &journal,
    const Manifest::Remote::Server &server, double dropped, const std::filesystem::path &root,
    const std::filesystem::path &backups)
{
	const Manifest::Host::Journal::Costs costs = journal.TakeCosts();
	const Jettison::Net::Traffic traffic = server.Traffic();
	const std::uint64_t sent = Bytes(traffic.sent);
	const std::uint64_t received = Bytes(traffic.received);
	const auto now = std::chrono::steady_clock::now();
	const double seconds = std::max(std::chrono::duration<double>(now - status.since).count(), 1e-3);
	const auto mebibytes = [](std::uint64_t bytes)
	{ return static_cast<double>(bytes) / static_cast<double>(Jettison::Core::kMebibyte); };
	const auto kibibytesASecond = [seconds](std::uint64_t bytes)
	{ return static_cast<double>(bytes) / static_cast<double>(Jettison::Core::kKibibyte) / seconds; };
	Jettison::Core::Log(
	    Jettison::Core::Severity::Info, kManifest,
	    "status: step {}, {:.1f} s dropped ({:.1f} s since the last), {} sessions, {} requests run, "
	    "longest poll {:.1f} ms, advance {:.1f} ms (flush {:.1f} ms, snapshot {:.1f} ms), write "
	    "{:.1f} ms, publish {:.1f} ms, resident {:.1f} MiB, world {:.1f} MiB, backups {:.1f} MiB, sent "
	    "{:.1f} MiB "
	    "({:.1f} KiB/s), received {:.1f} MiB ({:.1f} KiB/s)",
	    world.Clock().Step(), dropped, dropped - status.dropped, server.SessionCount(),
	    costs.requestsRun, Milliseconds(status.longestPoll), Milliseconds(status.longestAdvance),
	    Milliseconds(costs.longestFlush), Milliseconds(costs.longestSnapshot),
	    Milliseconds(costs.longestWrite), Milliseconds(status.longestPublish),
	    mebibytes(ResidentBytes()), mebibytes(DirectoryBytes(root)), mebibytes(DirectoryBytes(backups)),
	    mebibytes(sent), kibibytesASecond(sent - status.sent), mebibytes(received),
	    kibibytesASecond(received - status.received));
	status = {.dropped = dropped, .due = status.due, .sent = sent, .received = received, .since = now};
}


// Steps the world at its fixed step against the wall clock, polling between steps, until a signal.
void RunServer(Jettison::Host::Session &session, const Serve &serve)
{
	Jettison::Sim::SimWorld &world = session.World();
	const std::filesystem::path backups = ResolvePlace(serve.backups, Manifest::Host::DefaultBackups);
	const std::filesystem::path tokens = ResolvePlace(serve.tokens, Manifest::Host::DefaultTokens);
	const std::filesystem::path key = ResolvePlace(serve.key, Manifest::Host::DefaultServerKey);
	Manifest::Remote::ServerSettings settings;
	if (serve.settings)
		settings = Manifest::Remote::ReadServerSettings(*serve.settings);
	else if (const std::filesystem::path own = Manifest::Host::DefaultServerSettings();
	         std::filesystem::exists(own))
		settings = Manifest::Remote::ReadServerSettings(own);
	settings.address = serve.address.value_or(settings.address);
	settings.port = serve.port.value_or(settings.port);
	if (settings.launchRegions > Manifest::Company::kMostLaunchRegions)
		throw std::runtime_error{std::format(
		    "launchRegions is {}, more than {}", settings.launchRegions,
		    Manifest::Company::kMostLaunchRegions)};

	// Before the world is touched, so a crash in its recovery is reported too. A release's reports are
	// named against its kept debug files (scripts/symbolise-crash.sh, scripts/stage-bundle.sh).
	const std::filesystem::path crashes =
	    Jettison::Platform::ResolvePath(Jettison::Platform::Directory::State, "manifest") / "crashes";
	Manifest::Host::MakePrivateDirectories(crashes);
	const Manifest::Host::Identity identity = Manifest::Host::RunningIdentity(session);
	Jettison::Platform::InstallCrashHandler(
	    {crashes, std::format("Manifest {}, engine {}", identity.game, identity.sdk), {}, true});

	// Before a client can reach the server: the world held, and brought to its journal's last step.
	const Manifest::Host::WorldDirectory directory =
	    Manifest::Host::OpenWorldDirectory(ResolvePlace(serve.world, Manifest::Host::DefaultWorld));
	Manifest::Host::Storage storage;
	storage.backups = backups;
	storage.pScripts = &session.Scripts();
	storage.beside = true;
	const auto stepsIn = [&](std::uint32_t seconds)
	{
		return Jettison::Time::StepsFor(
		           seconds, world.FixedStep(), Jettison::Time::StepRounding::Nearest, 1)
		    .value();
	};
	Manifest::Host::Journal journal{
	    directory,
	    Manifest::Host::RunningIdentity(session),
	    {stepsIn(serve.flushSeconds), stepsIn(serve.snapshotSeconds)},
	    {},
	    storage};
	journal.Recover(world);

	// A new world's regions, a request as any other, so its journal makes them again (L42).
	if (settings.launchRegions > 0 && world.Clock().Step() == 0)
		(void)Manifest::Host::HostedServices(session).requests.Submit(
		    world,
		    {Manifest::Command::ActorKind::Administrator, std::string{Manifest::Command::kClockActor}},
		    Manifest::Company::kLaunchRegions, Manifest::Company::kVersion,
		    Manifest::Company::LaunchRegions{settings.launchRegions});
	Manifest::Host::ActivityLog activity{directory.root / "activity", world.FixedStep()};

	// The mods' scripts read the world as the last steps left it, as a client's shell has them do.
	Jettison::Script::ScriptHost &scripts = session.Scripts();
	Jettison::Sim::Snapshot shown = Jettison::Sim::Capture(world);
	scripts.ReadFrom(shown);
	Manifest::Remote::Server server{session, tokens, key, settings};
	std::signal(SIGINT, [](int) { g_stopping = 1; });
	std::signal(SIGTERM, [](int) { g_stopping = 1; });
	Jettison::Core::Log(
	    Jettison::Core::Severity::Info, kManifest,
	    "serving on {}:{} at step {}, world {} at batch {}, key {}", settings.address, server.Port(),
	    world.Clock().Step(), journal.World(), journal.Head(), server.PublicKey());

	Jettison::Time::FixedStepAccumulator steps{
	    world.FixedStep(), std::max(kMostStepsATurn, kFastStepsATurn * static_cast<int>(serve.speed))};
	auto last = std::chrono::steady_clock::now();

	// Running from here (L06): starting and recovering were not, and are not counted.
	Manifest::Command::Requests &requests = Manifest::Host::HostedServices(session).requests;
	Manifest::Host::RunningTime running{last};
	const std::chrono::seconds statusInterval{serve.statusSeconds};
	Status status{.due = last + statusInterval, .since = last};

	// What a run of steps raised goes to the log and to the mods' scripts, as a client's shell gives it
	// them; a dedicated server presents nothing else of it.
	const auto present = [&]
	{
		std::vector<Jettison::Sim::SimEvent> events = world.Events().Take();
		activity.Add(world.Registry(), events, world.Clock().Step());
		if (events.empty())
			return;
		shown = Jettison::Sim::Capture(world);
		for (const Jettison::Sim::SimEvent &event : events)
			scripts.Dispatch(event);
	};
	while (g_stopping == 0)
	{
		if (last >= status.due)
		{
			LogStatus(status, world, journal, server, steps.DroppedTime(), directory.root, backups);
			status.due = last + statusInterval;
		}
		const auto polling = std::chrono::steady_clock::now();
		server.Poll(kPollWait);
		const auto now = std::chrono::steady_clock::now();
		status.longestPoll = std::max<std::chrono::nanoseconds>(status.longestPoll, now - polling);
		const double elapsed = std::chrono::duration<double>(now - last).count();
		last = now;
		const auto count = static_cast<std::uint64_t>(steps.Accumulate(elapsed * serve.speed));
		if (count == 0)
			continue;

		// The steps the time makes, quiet ones passed over at once (Jettison::Sim::Quiet), handed to
		// the journal's thread when a flush is due. A write that failed since the last turn throws,
		// and the server stops: the next start finds what the journal holds.
		journal.Advance(
		    world, count, [&, now] { (void)running.Observe(world, requests, now); }, present);
		const auto advanced = std::chrono::steady_clock::now();
		status.longestAdvance =
		    std::max<std::chrono::nanoseconds>(status.longestAdvance, advanced - now);

		activity.Write(journal.Step());
		const auto publishing = std::chrono::steady_clock::now();
		server.Publish();
		status.longestPublish = std::max<std::chrono::nanoseconds>(
		    status.longestPublish, std::chrono::steady_clock::now() - publishing);
	}

	// Nothing is admitted from here; what was is run, answered and kept, the running time to here with
	// it. A write that fails throws, and no stop is reported.
	(void)running.Observe(world, requests, std::chrono::steady_clock::now());
	journal.Stop(world, present);
	activity.CloseDay(world.Clock().Step() - 1);
	activity.Write(journal.Step());
	server.Publish();
	server.Stop();
	const auto stopBy = std::chrono::steady_clock::now() + kStopWait;
	while (server.Stopping() && std::chrono::steady_clock::now() < stopBy)
		server.Poll(kPollWait);

	// The time dropped is the steps the disk or the step itself could not keep to the clock.
	Jettison::Core::Log(
	    Jettison::Core::Severity::Info, kManifest, "stopping at step {}, batch {}, {:.1f} s dropped",
	    world.Clock().Step(), journal.Head(), steps.DroppedTime());
}


struct Restoring
{
	std::filesystem::path backup;
	Place world;
};


// None unless the rest is --restore <backup>, then --world <directory> or nothing.
std::optional<Restoring> ParseRestore(const std::vector<std::string_view> &rest)
{
	if (rest.size() == 2 && rest[0] == "--restore")
		return Restoring{rest[1], std::nullopt};
	if (rest.size() != 4 || rest[0] != "--restore" || rest[2] != "--world")
		return std::nullopt;
	return Restoring{rest[1], std::filesystem::path{rest[3]}};
}


void RunRestore(Jettison::Host::Session &session, const Restoring &restoring)
{
	const std::filesystem::path into = ResolvePlace(restoring.world, Manifest::Host::DefaultWorld);
	const Manifest::Host::WorldDirectory directory = Manifest::Host::OpenWorldDirectory(into);
	const Manifest::Host::Journal journal = Manifest::Host::Restore(
	    restoring.backup, directory, Manifest::Host::RunningIdentity(session), session.World());
	Jettison::Core::Log(
	    Jettison::Core::Severity::Info, kManifest, "restored world {} at batch {}, step {}, into {}",
	    journal.World(), journal.Head(), session.World().Clock().Step(), into.string());
}
} // namespace


int main(int argc, char **argv)
{
	using Jettison::Core::Severity;
	try
	{
		const std::vector<std::string_view> arguments(argv + 1, argv + argc);
		std::vector<std::string_view> rest;
		std::optional<Manifest::Host::Options> options = Manifest::Host::ParseOptions(arguments, rest);
		const bool check = rest == std::vector<std::string_view>{"--check-startup"};
		const std::optional<Serve> serve = check ? std::nullopt : ParseServe(rest);
		const std::optional<Restoring> restoring = check ? std::nullopt : ParseRestore(rest);
		if (!options || (!check && !serve && !restoring))
			return Usage();

		// Every mode is the dedicated server's: the check is of its start-up, a restore of its world.
		options->server = true;
		const auto session = Manifest::Host::Start(*options);
		Jettison::Core::Log(
		    Severity::Info, kManifest, "ready, from {}, scenario {}", options->content.string(),
		    options->scenario);
		if (serve)
			RunServer(*session, *serve);
		if (restoring)
			RunRestore(*session, *restoring);
		session->Shutdown();
	}
	catch (const std::exception &error)
	{
		// A failed start-up (Jettison::Host::StartupError), the default content or place that cannot
		// be found, the world's directory, journal, token file, key or address the server could not
		// take, a write of the journal's that failed, a backup that does not restore, or content the
		// game's rules refuse (std::invalid_argument).
		Jettison::Core::Log(Severity::Error, kManifest, "{}", error.what());
		return 1;
	}
	catch (...)
	{
		Jettison::Core::Log(Severity::Error, kManifest, "an exception of an unknown type");
		return 1;
	}
	return 0;
}
