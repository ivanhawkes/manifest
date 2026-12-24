#pragma once

#include <entt/entity/fwd.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <manifest/content/Definitions.h>

namespace Jettison::Sim
{
class SimWorld;
}

namespace Manifest::World
{
class Identities;

// What a company did that its social score is marked for (L122, D-215).
enum class Conduct
{
	Smuggling,
	FreightFailed,
	FreightDelivered,
	TenderFailed,
	TenderDelivered,
	LoanDefaulted,
	LoanRepaid,
	Override,
	PassengersFailed,
	PassengersBrought
};
inline constexpr std::size_t kConductCount = 10;

// One mark: the points it moved the score, the step, and whom or where it was with: the shipper, the
// region that called for the goods or the passengers are of, the lender, or the venue a ship docked or
// was to dock at.
struct Mark
{
	Conduct conduct{Conduct::Smuggling};
	int points{0};
	std::uint64_t step{0};
	std::string otherId;

	bool operator==(const Mark &) const = default;
};

// The marks a company's score keeps, the latest.
inline constexpr std::size_t kMostMarks = 12;

// A company's social score, on it once it has a mark and nowhere else: the score as it was on the
// calendar day, before which its drift is counted, and its latest marks, oldest first. ScoreOf reads
// it.
struct SocialScore
{
	int score{0};
	std::uint64_t day{0};
	std::vector<Mark> marks;

	bool operator==(const SocialScore &) const = default;
};

// What the scores run on, as Identities::SetSocial gives them.
struct SocialRules
{
	Content::SocialTuning tuning;
	std::uint64_t daySteps{0};
};

// The company's score at the step, drifted towards the start for each calendar day since it was
// marked; the start for a company with no mark. None where the world keeps no scores.
std::optional<int> ScoreOf(
    const entt::registry &registry, const Identities &identities, entt::entity company,
    std::uint64_t step);

// Marks the company for its conduct, in a deal worth so many credits. A good mark is not made for a
// deal below social.leastCredits, nor within social.restDays of the company's last of its kind, so tiny
// or arranged deals earn next to nothing; a bad one always is. Nothing where the world keeps no scores.
void Judge(
    Jettison::Sim::SimWorld &world, const Identities &identities, const std::string &companyId,
    Conduct conduct, std::int64_t worth, const std::string &otherId);

// Why a save's score cannot be one, none when it can.
std::optional<std::string> Broken(const SocialScore &social, const std::optional<SocialRules> &rules);

// The score's types, with Reflect: RegisterTypes calls it.
void RegisterSocialTypes();
} // namespace Manifest::World
