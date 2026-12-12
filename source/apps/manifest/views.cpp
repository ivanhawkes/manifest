// manifest-views <options> --out <directory> [--days <d>,<d>...]: writes a new player's view as the
// server would send it, for measuring what views cost to send and how they compress (L01, Jettison's
// J108 and J109). It starts the world, provisions the player Ada as the host does a new player, and
// at each day given (0, 1, 7 and 30 unless given) writes her view as the server encodes it
// (Query::Observe, the binary archive at Remote::kVersion) at that step and one and ten seconds after,
// as <directory>/day<d>-<offset>s.view, the world stepped between them as a server steps it, quiet
// steps passed over. A development tool, not shipped. A start that fails exits 1, a bad command line 2.
#include <manifest/client/ClientModel.h>
#include <manifest/host/Start.h>
#include <manifest/query/Query.h>
#include <manifest/remote/Protocol.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/core/File.h>
#include <jettison/core/Log.h>
#include <jettison/core/Text.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/time/FixedStep.h>

namespace
{
constexpr Jettison::Core::Category kViews{"views"};
constexpr std::uint64_t kStepsPerSecond = 60;

// The view's offsets after each day: the next second's, as a server sends a view a second, and a
// later one, for a baseline the client acknowledged some seconds before.
constexpr std::array<std::uint64_t, 3> kOffsetSeconds{0, 1, 10};
constexpr std::array<std::uint64_t, 4> kDefaultDays{0, 1, 7, 30};


int Usage()
{
	std::fputs(
	    std::format(
	        "usage: manifest-views {} --out <directory> [--days <d>,<d>...]\n",
	        Manifest::Host::kOptionsUsage)
	        .c_str(),
	    stderr);
	return Jettison::Core::kUsageExitCode;
}


// Days in increasing order, or none for a list that is not one.
std::optional<std::vector<std::uint64_t>> ParseDays(std::string_view text)
{
	std::vector<std::uint64_t> days;
	while (!text.empty())
	{
		const std::size_t comma = text.find(',');
		const std::string_view part = text.substr(0, comma);
		const std::optional<std::uint64_t> day = Jettison::Core::ParseNumber<std::uint64_t>(part);
		if (!day || (!days.empty() && *day <= days.back()))
			return std::nullopt;
		days.push_back(*day);
		text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
	}
	if (days.empty())
		return std::nullopt;
	return days;
}
} // namespace


int main(int argc, char **argv)
{
	const std::vector<std::string_view> arguments(argv + 1, argv + argc);
	std::vector<std::string_view> rest;
	const std::optional<Manifest::Host::Options> options =
	    Manifest::Host::ParseOptions(arguments, rest);
	std::optional<std::filesystem::path> out;
	std::optional<std::vector<std::uint64_t>> days =
	    std::vector<std::uint64_t>{kDefaultDays.begin(), kDefaultDays.end()};
	for (std::size_t index = 0; index + 1 < rest.size(); index += 2)
	{
		if (rest[index] == "--out" && !out)
			out = rest[index + 1];
		else if (rest[index] == "--days")
			days = ParseDays(rest[index + 1]);
		else
			return Usage();
	}
	if (!options || !out || !days || rest.size() % 2 != 0)
		return Usage();

	try
	{
		Manifest::Remote::RegisterTypes();
		const auto session = Manifest::Host::Start(*options);
		Jettison::Sim::SimWorld &world = session->World();
		const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
		Manifest::Client::ClientModel player{world, services};
		player.Provision("Ada", "Ada Freight", "Kestrel");
		Manifest::Host::ForwardTo(world, world.Clock().Step() + 1, Manifest::Host::kDropEvents);
		std::filesystem::create_directories(*out);

		const Manifest::Command::Actor ada{Manifest::Command::ActorKind::Principal, "Ada"};
		const std::uint64_t start = world.Clock().Step();
		for (const std::uint64_t day : *days)
			for (const std::uint64_t offset : kOffsetSeconds)
			{
				const auto began = std::chrono::steady_clock::now();
				Manifest::Host::ForwardTo(
				    world,
				    start +
				        (day * static_cast<std::uint64_t>(Jettison::Time::kSecondsPerDay) + offset) *
				            kStepsPerSecond,
				    Manifest::Host::kDropEvents);
				const std::vector<std::byte> view = Jettison::Serialise::BinaryArchive::Write(
				    Manifest::Query::Observe(world, services.identities, ada),
				    Jettison::Serialise::FormatVersion{Manifest::Remote::kVersion});
				const std::filesystem::path path = *out / std::format("day{}-{}s.view", day, offset);
				Jettison::Core::WriteFileDurably(path, view);
				Jettison::Core::Log(
				    Jettison::Core::Severity::Info, kViews,
				    "{}: step {}, {} bytes, stepped in {:.1f} s", path.filename().string(),
				    world.Clock().Step(), view.size(),
				    std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count());
			}
		session->Shutdown();
	}
	catch (const std::exception &error)
	{
		Jettison::Core::Log(Jettison::Core::Severity::Error, kViews, "{}", error.what());
		return 1;
	}
	catch (...)
	{
		Jettison::Core::Log(Jettison::Core::Severity::Error, kViews, "an exception of an unknown type");
		return 1;
	}
	return 0;
}
