#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <entt/entt.hpp>

#include <jettison/sim/Events.h>

namespace Manifest::Host
{
// The server's log of what companies and their ships did, and of each game day's goods made and used
// (docs/persistence.md, "The activity log"): lines of CSV, kept in memory until the world's journal has
// the steps they are of, then added to the directory's file for the day, by UTC. It is for reading
// afterwards: no world reads it back, and a write that fails is reported and its lines lost.
class ActivityLog
{
  public:
	// Nothing is made on disk until the first write.
	ActivityLog(std::filesystem::path directory, double fixedStep);

	// Notes what the world raised by the step, World::Activity taken out of the events, as nothing
	// else presents it.
	void Add(
	    const entt::registry &registry, std::vector<Jettison::Sim::SimEvent> &events,
	    std::uint64_t step);

	// The game day's goods so far as lines, at the step: for a clean stop, which would lose them.
	void CloseDay(std::uint64_t step);

	// Writes the lines of the steps before this one.
	void Write(std::uint64_t before);

  private:
	std::filesystem::path m_directory;
	std::uint64_t m_daySteps;
	std::uint64_t m_day{0};

	// The day's totes by what became of them, venue and item.
	std::map<std::tuple<std::string_view, std::string, std::string>, std::uint64_t> m_goods;

	// Each with its step, in step order.
	std::vector<std::pair<std::uint64_t, std::string>> m_lines;
};
} // namespace Manifest::Host
