#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>

#include <manifest/content/PolicyScripts.h>

namespace Jettison::Script
{
class ScriptHost;
}

namespace Jettison::Vfs
{
class FileSystem;
}

namespace Manifest::Policy
{
// What a policy's script is told of one trade it is offered (docs/policies.md, "Policy scripts"), and
// all of it: each a whole number from 0 to kFullScore, rounded down, so that a script works from the
// same numbers on every machine, and learns no price, balance, good or station.
struct TradeFacts
{
	// What it makes an hour, and what it makes in all, of the most any offered beside it does.
	std::uint32_t rate{0};
	std::uint32_t profit{0};

	// What it makes of what its lot costs, a lot that doubles its money or better the whole.
	std::uint32_t margin{0};

	// What its lot fills of the hold's free room.
	std::uint32_t load{0};

	// Of kLongDays: how long its route takes, the job's waits at each dock included, and how old the
	// owner's reports of its two ends are.
	std::uint32_t duration{0};
	std::uint32_t sourceAge{0};
	std::uint32_t destinationAge{0};
};

// A fact's whole, and the most a script may score a trade.
inline constexpr std::uint32_t kFullScore = 10'000;
inline constexpr double kLongDays = 10.0;

// The content's policy scripts, loaded to score trades: apart from the engine's host of the mods'
// scripts, whose handlers these have none of. Each answer is a function of the facts alone, from a
// module as it was loaded, whatever was asked before. Used from the thread that made it.
class TradeScripts
{
  public:
	// The most instructions one score may take and the most memory, in 64 KiB pages: the engine's own
	// defaults, so a definition that says nothing of either has it all.
	static constexpr std::uint32_t kMostFuel = 100'000;
	static constexpr std::uint32_t kMostPages = 16;

	// Throws Jettison::Script::ScriptError naming the script for one that does not load, its fuel or
	// its memory past these among them. The files must outlive this.
	TradeScripts(const Jettison::Vfs::FileSystem &files, const Content::PolicyScripts &scripts);

	~TradeScripts();

	TradeScripts(const TradeScripts &) = delete;

	TradeScripts &operator=(const TradeScripts &) = delete;

	// The script's score of the trade, 0 to kFullScore, a fraction dropped. None, which counts as 0,
	// where it failed: it trapped, ran out of fuel, answered what is no number or is out of range, or
	// is not one of these.
	std::optional<std::uint32_t> Score(const std::string &script, const TradeFacts &facts);

  private:
	// None with no scripts, since a host keeps a thread.
	std::unique_ptr<Jettison::Script::ScriptHost> m_pHost;

	// Those that have scored a trade out of range, each logged once.
	std::set<std::string> m_outOfRange;
};
} // namespace Manifest::Policy
