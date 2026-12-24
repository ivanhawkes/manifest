#include <manifest/world/Social.h>

#include <entt/entity/registry.hpp>

#include <algorithm>
#include <cstdlib>
#include <ranges>

#include <jettison/reflect/Reflect.h>
#include <jettison/sim/SimWorld.h>

#include <manifest/types/Units.h>
#include <manifest/world/Identities.h>

namespace Manifest::World
{
namespace
{
int PointsFor(const Content::SocialTuning &tuning, Conduct conduct)
{
	switch (conduct)
	{
		case Conduct::Smuggling: return tuning.smuggling;
		case Conduct::FreightFailed: return tuning.freightFailed;
		case Conduct::FreightDelivered: return tuning.freightDelivered;
		case Conduct::TenderFailed: return tuning.tenderFailed;
		case Conduct::TenderDelivered: return tuning.tenderDelivered;
		case Conduct::LoanDefaulted: return tuning.loanDefaulted;
		case Conduct::LoanRepaid: return tuning.loanRepaid;
		case Conduct::Override: return tuning.override;
		case Conduct::PassengersFailed: return tuning.passengersFailed;
		case Conduct::PassengersBrought: return tuning.passengersBrought;
	}
	return 0;
}


// The score after the days: each takes social.driftBps of what is left to the start, rounded up, so it
// gets there. Whole numbers, so a world stepped and one passed over agree.
int Drifted(const Content::SocialTuning &tuning, int score, std::uint64_t days)
{
	for (; days > 0 && score != tuning.start; --days)
	{
		const int away = tuning.start - score;
		const int moved = ((std::abs(away) * tuning.driftBps) + Core::kWholeBps - 1) / Core::kWholeBps;
		score += away > 0 ? moved : -moved;
	}
	return score;
}
} // namespace


std::optional<int> ScoreOf(
    const entt::registry &registry, const Identities &identities, entt::entity company,
    std::uint64_t step)
{
	const std::optional<SocialRules> &rules = identities.Social();
	if (!rules)
		return std::nullopt;
	const auto *pSocial = registry.try_get<const SocialScore>(company);
	const std::uint64_t day = step / rules->daySteps;
	return pSocial ? Drifted(rules->tuning, pSocial->score, day - std::min(day, pSocial->day))
	               : rules->tuning.start;
}


void Judge(
    Jettison::Sim::SimWorld &world, const Identities &identities, const std::string &companyId,
    Conduct conduct, std::int64_t worth, const std::string &otherId)
{
	const std::optional<SocialRules> &rules = identities.Social();
	if (!rules)
		return;
	entt::registry &registry = world.Registry();
	const entt::entity company = identities.Require(Kind::Company, companyId);
	const std::uint64_t step = world.Clock().Step();
	const int points = PointsFor(rules->tuning, conduct);
	const int before = ScoreOf(registry, identities, company, step).value();
	if (points > 0)
	{
		if (worth < rules->tuning.leastCredits)
			return;
		const std::uint64_t rest = rules->tuning.restDays * rules->daySteps;
		if (const auto *pSocial = registry.try_get<const SocialScore>(company))
			for (const Mark &mark : pSocial->marks)
				if (mark.conduct == conduct && step - mark.step < rest)
					return;
	}
	SocialScore &social = registry.get_or_emplace<SocialScore>(company);
	social.score = std::clamp(before + points, 0, rules->tuning.most);
	social.day = step / rules->daySteps;
	if (social.marks.size() >= kMostMarks)
		social.marks.erase(social.marks.begin());
	social.marks.push_back({conduct, social.score - before, step, otherId});
}


std::optional<std::string> Broken(const SocialScore &social, const std::optional<SocialRules> &rules)
{
	if (social.score < 0 || (rules && social.score > rules->tuning.most))
		return "a company's social score is outside its scale";
	if (social.marks.empty() || social.marks.size() > kMostMarks)
		return "a company's social score has no mark, or more than it keeps";
	if (!std::ranges::is_sorted(social.marks, {}, &Mark::step))
		return "a company's social marks are out of order";
	return std::nullopt;
}


void RegisterSocialTypes()
{
	using namespace Jettison::Reflect;
	constexpr Attribute kSaved = Attribute::Saved;
	RegisterEnum<Conduct>("Manifest.World.Conduct")
	    .Value<Conduct::Smuggling>("Smuggling")
	    .Value<Conduct::FreightFailed>("FreightFailed")
	    .Value<Conduct::FreightDelivered>("FreightDelivered")
	    .Value<Conduct::TenderFailed>("TenderFailed")
	    .Value<Conduct::TenderDelivered>("TenderDelivered")
	    .Value<Conduct::LoanDefaulted>("LoanDefaulted")
	    .Value<Conduct::LoanRepaid>("LoanRepaid")
	    .Value<Conduct::Override>("Override")
	    .Value<Conduct::PassengersFailed>("PassengersFailed")
	    .Value<Conduct::PassengersBrought>("PassengersBrought")
	    .ExpectCount(kConductCount);
	RegisterType<Mark>("Manifest.World.Mark")
	    .Field<&Mark::conduct>("conduct", kSaved)
	    .Field<&Mark::points>("points", kSaved)
	    .Field<&Mark::step>("step", kSaved)
	    .Field<&Mark::otherId>("otherId", kSaved);
	RegisterType<SocialScore>("Manifest.World.SocialScore")
	    .Field<&SocialScore::score>("score", kSaved)
	    .Field<&SocialScore::day>("day", kSaved)
	    .Field<&SocialScore::marks>("marks", kSaved);
}
} // namespace Manifest::World
