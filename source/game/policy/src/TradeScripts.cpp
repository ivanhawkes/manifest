#include <manifest/policy/TradeScripts.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <stdexcept>
#include <utility>

#include <jettison/core/Log.h>
#include <jettison/script/ScriptHost.h>

namespace Manifest::Policy
{
namespace
{
constexpr Jettison::Core::Category kPolicy{"policy"};

// How long a call may take before the host stops the script for good, which a replay on another
// machine would not: far past what kMostFuel takes on a machine that has all but stalled, so that fuel
// alone ends a call.
constexpr std::chrono::seconds kStalled{60};

// The facts by the names a script asks for them by.
constexpr std::array<std::pair<std::string_view, std::uint32_t TradeFacts::*>, 7> kFacts{{
    {"rate", &TradeFacts::rate},
    {"profit", &TradeFacts::profit},
    {"margin", &TradeFacts::margin},
    {"load", &TradeFacts::load},
    {"duration", &TradeFacts::duration},
    {"sourceAge", &TradeFacts::sourceAge},
    {"destinationAge", &TradeFacts::destinationAge},
}};


// How often the script has failed the host's own way, and whether it is stopped.
std::pair<std::uint64_t, bool> FailuresOf(
    const Jettison::Script::ScriptHost &host, const std::string &script)
{
	const std::vector<Jettison::Script::ScriptStatus> scripts = host.Scripts();
	const auto status = std::ranges::find(scripts, script, &Jettison::Script::ScriptStatus::name);
	return {status->traps, status->stopped};
}
} // namespace


TradeScripts::TradeScripts(
    const Jettison::Vfs::FileSystem &files, const Content::PolicyScripts &scripts)
{
	if (scripts.empty())
		return;
	m_pHost = std::make_unique<Jettison::Script::ScriptHost>(
	    files,
	    Jettison::Script::HostLimits{.fuel = kMostFuel, .memoryPages = kMostPages, .time = kStalled});
	for (const auto &[name, definition] : scripts)
	{
		// One script alone may answer an input of a host, so each answers one of its own name.
		Jettison::Script::ScriptDefinition named = definition;
		named.inputs.front().input = name;
		m_pHost->Load(name, named);
	}
}


TradeScripts::~TradeScripts() = default;


std::optional<std::uint32_t> TradeScripts::Score(const std::string &script, const TradeFacts &facts)
{
	if (!m_pHost || !m_pHost->Answers(script))
		return std::nullopt;
	const auto [failures, stopped] = FailuresOf(*m_pHost, script);
	const double score = m_pHost->Input(
	    script,
	    [&facts](std::string_view name) -> double
	    {
		    const auto fact = std::ranges::find(kFacts, name, &decltype(kFacts)::value_type::first);
		    if (fact == kFacts.end())
			    throw std::invalid_argument{std::format("a trade has no fact '{}'", name)};
		    return facts.*fact->second;
	    });
	if (stopped || FailuresOf(*m_pHost, script) != std::pair{failures, stopped})
		return std::nullopt;
	if (score < 0.0 || score > kFullScore)
	{
		if (!m_outOfRange.insert(script).second)
			return std::nullopt;
		Jettison::Core::Log(
		    Jettison::Core::Severity::Warning, kPolicy,
		    "Policy script '{}' scored a trade {}, not 0 to {}: read as 0", script, score, kFullScore);
		return std::nullopt;
	}
	return static_cast<std::uint32_t>(score);
}
} // namespace Manifest::Policy
