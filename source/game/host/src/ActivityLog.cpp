#include <manifest/host/ActivityLog.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <format>
#include <fstream>
#include <stdexcept>

#include <jettison/core/Log.h>
#include <jettison/time/FixedStep.h>

#include <manifest/host/Locations.h>
#include <manifest/space/Lanes.h>
#include <manifest/trade/Trade.h>
#include <manifest/world/State.h>

namespace Manifest::Host
{
namespace
{
constexpr Jettison::Core::Category kActivity{"activity"};
constexpr std::string_view kHeader = "step,what,company,ship,place,to,item,totes,credits,seconds\n";


// No field is a player's own text, so none needs quoting.
std::string LineOf(std::uint64_t step, const World::Activity &activity)
{
	return std::format(
	    "{},{},{},{},{},{},{},{},{},{:.0f}\n", step, activity.what, activity.companyId, activity.shipId,
	    activity.placeId, activity.toId, activity.itemId, activity.totes, activity.credits,
	    activity.seconds);
}
} // namespace


ActivityLog::ActivityLog(std::filesystem::path directory, double fixedStep)
    : m_directory{std::move(directory)},
      m_daySteps{Jettison::Time::StepsFor(
                     static_cast<double>(Jettison::Time::kSecondsPerDay), fixedStep,
                     Jettison::Time::StepRounding::Nearest)
                     .value()}
{
}


void ActivityLog::Add(
    const entt::registry &registry, std::vector<Jettison::Sim::SimEvent> &events, std::uint64_t step)
{
	const auto reach = [this](std::uint64_t at)
	{
		const std::uint64_t day = at / m_daySteps;
		if (day > m_day)
			CloseDay(day * m_daySteps - 1);
		m_day = day;
	};
	const auto passed = [&](std::uint64_t at, entt::entity ship, World::Activity activity)
	{
		const auto *pShip = registry.try_get<const World::Ship>(ship);
		if (!pShip)
			return;
		activity.companyId = pShip->companyId;
		activity.shipId = registry.get<const World::Identity>(ship).id;
		m_lines.emplace_back(at, LineOf(at, activity));
	};
	for (const Jettison::Sim::SimEvent &raised : events)
	{
		reach(raised.step);
		if (const auto *pActivity = raised.event.try_cast<const World::Activity>())
			m_lines.emplace_back(raised.step, LineOf(raised.step, *pActivity));
		else if (const auto *pEntered = raised.event.try_cast<const Space::LaneEntered>())
			passed(
			    raised.step, pEntered->entity,
			    {.what = "gate-in",
			     .companyId = {},
			     .placeId = pEntered->lane.departure,
			     .toId = pEntered->lane.arrival,
			     .seconds = pEntered->transitSeconds});
		else if (const auto *pLeft = raised.event.try_cast<const Space::LaneLeft>())
			passed(
			    raised.step, pLeft->entity,
			    {.what = "gate-out", .companyId = {}, .placeId = pLeft->arrival});
		else if (const auto *pProduced = raised.event.try_cast<const Trade::Produced>())
			m_goods[{"produced", pProduced->venueId, pProduced->itemId}] += pProduced->totes;
		else if (const auto *pConsumed = raised.event.try_cast<const Trade::Consumed>())
			m_goods[{"consumed", pConsumed->venueId, pConsumed->itemId}] += pConsumed->totes;
	}
	reach(step);
	std::erase_if(
	    events, [](const Jettison::Sim::SimEvent &raised)
	    { return raised.event.try_cast<const World::Activity>() != nullptr; });
}


void ActivityLog::CloseDay(std::uint64_t step)
{
	for (const auto &[key, totes] : m_goods)
	{
		const auto &[what, venueId, itemId] = key;
		m_lines.emplace_back(
		    step,
		    LineOf(
		        step,
		        {.what = what, .companyId = {}, .placeId = venueId, .itemId = itemId, .totes = totes}));
	}
	m_goods.clear();
}


void ActivityLog::Write(std::uint64_t before)
{
	const auto end =
	    std::ranges::find_if(m_lines, [before](const auto &line) { return line.first >= before; });
	if (end == m_lines.begin())
		return;
	std::string text;
	for (auto line = m_lines.begin(); line != end; ++line)
		text += line->second;
	m_lines.erase(m_lines.begin(), end);
	const std::filesystem::path path =
	    m_directory /
	    std::format(
	        "{:%F}.csv", std::chrono::floor<std::chrono::days>(std::chrono::system_clock::now()));
	try
	{
		MakePrivateDirectories(m_directory);
		const bool made = !std::filesystem::exists(path);
		std::ofstream file{path, std::ios::binary | std::ios::app};
		if (made)
			file << kHeader;
		if (!(file << text << std::flush))
			throw std::runtime_error{"the write failed"};
	}
	catch (const std::exception &error)
	{
		Jettison::Core::Log(
		    Jettison::Core::Severity::Error, kActivity, "{} lost {} bytes: {}", path.string(),
		    text.size(), error.what());
	}
}
} // namespace Manifest::Host
