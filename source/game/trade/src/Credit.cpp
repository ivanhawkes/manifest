#include <manifest/trade/Credit.h>

#include <algorithm>
#include <cstddef>
#include <numeric>
#include <vector>

#include <jettison/math/Integer.h>

#include <manifest/trade/Economy.h>
#include <manifest/types/Units.h>

namespace Manifest::Trade
{
namespace
{
using Command::Result;
using Jettison::Sim::SimWorld;
using World::Kind;


World::Account &AccountOf(
    entt::registry &registry, const World::Identities &identities, Kind kind, const std::string &id)
{
	return registry.get<World::Account>(identities.Require(kind, id));
}


bool AnyDefaulted(const World::Borrowing &borrowing)
{
	return std::ranges::any_of(borrowing.lines, &World::CreditLine::defaulted);
}


// What the line would lend now.
std::int64_t RoomOf(
    const entt::registry &registry, const World::Identities &identities, const World::CreditLine &line)
{
	return std::clamp<std::int64_t>(
	    line.limit - line.owed, 0,
	    registry.get<const World::Account>(identities.Require(Kind::CompanyAccount, line.companyId))
	        .balance);
}


// Whether the region's people went short of nothing in their last interval.
bool Fed(
    const entt::registry &registry, const World::Identities &identities, const std::string &regionId)
{
	return registry.get<const World::Pantry>(identities.Require(Kind::Household, regionId)).severity <=
	       0.0;
}


void Log(
    SimWorld &world, std::string_view what, const std::string &companyId, const std::string &regionId,
    std::int64_t credits)
{
	world.Events().Emit(
	    World::Activity{.what = what, .companyId = companyId, .placeId = regionId, .credits = credits});
}


// Pays the line's debt from the region's treasury, as far as the credits given, the treasury and the
// creditor's account go: what it paid.
std::int64_t Pay(
    SimWorld &world, const World::Identities &identities, const std::string &regionId,
    World::CreditLine &line, std::int64_t credits)
{
	entt::registry &registry = world.Registry();
	World::Account &treasury = AccountOf(registry, identities, Kind::PublicAccount, regionId);
	World::Account &creditor = AccountOf(registry, identities, Kind::CompanyAccount, line.companyId);
	const std::int64_t paid =
	    std::min({credits, line.owed, treasury.balance, Core::kMaxCredits - creditor.balance});
	if (paid <= 0)
		return 0;
	treasury.balance -= paid;
	creditor.balance += paid;
	World::Repaid(line, paid);
	Log(world, "region-repaid", line.companyId, regionId, paid);
	return paid;
}
} // namespace


Result CreditOffered(
    entt::registry &registry, const World::Identities &identities,
    const Content::TuningDefinition &tuning, const std::string &companyId, const OfferCredit &offer)
{
	const entt::entity region = identities.Find(Kind::Region, offer.regionId);
	if (region == entt::null)
		return Result::UnknownTarget;
	if (companyId.empty())
		return Result::NotAuthorised;
	if (offer.limit < 0 || offer.rateBps < 0)
		return Result::InvalidQuantity;
	if (offer.rateBps > tuning.charges.maxArrearsRateBps)
		return Result::RateTooHigh;
	auto *pBorrowing = registry.try_get<World::Borrowing>(region);
	World::CreditLine *pLine = nullptr;
	if (pBorrowing)
		if (const auto held =
		        std::ranges::find(pBorrowing->lines, companyId, &World::CreditLine::companyId);
		    held != pBorrowing->lines.end())
			pLine = &*held;
	if (offer.limit == 0)
	{
		if (!pLine)
			return Result::UnknownTarget;
		pLine->limit = 0;
		World::Tidy(registry, region);
		return Result::Succeeded;
	}
	if (pLine)
	{
		if (pLine->owed > 0 && offer.rateBps > pLine->rateBps)
			return Result::Closed;
		pLine->limit = offer.limit;
		pLine->rateBps = offer.rateBps;
		return Result::Succeeded;
	}
	if (pBorrowing && pBorrowing->lines.size() >= World::kMostCreditLines)
		return Result::LimitReached;
	registry.get_or_emplace<World::Borrowing>(region).lines.push_back(
	    {.companyId = companyId, .limit = offer.limit, .rateBps = offer.rateBps});
	return Result::Succeeded;
}


std::int64_t CreditRoom(
    const entt::registry &registry, const World::Identities &identities, const std::string &regionId)
{
	const auto *pBorrowing =
	    registry.try_get<const World::Borrowing>(identities.Require(Kind::Region, regionId));
	if (!pBorrowing || AnyDefaulted(*pBorrowing))
		return 0;
	std::int64_t room = 0;
	for (const World::CreditLine &line : pBorrowing->lines)
		room = Jettison::Math::SaturatingAdd(room, RoomOf(registry, identities, line));
	return room;
}


bool Borrow(
    SimWorld &world, const World::Identities &identities, const std::string &regionId, Kind account,
    std::int64_t credits)
{
	entt::registry &registry = world.Registry();
	World::Account &borrower = AccountOf(registry, identities, account, regionId);
	if (credits > CreditRoom(registry, identities, regionId) ||
	    credits > Core::kMaxCredits - borrower.balance)
		return false;
	std::vector<World::CreditLine> &lines =
	    registry.get<World::Borrowing>(identities.Require(Kind::Region, regionId)).lines;
	std::vector<std::size_t> cheapest(lines.size());
	std::iota(cheapest.begin(), cheapest.end(), std::size_t{0});
	std::ranges::stable_sort(cheapest, {}, [&](std::size_t at) { return lines[at].rateBps; });
	for (const std::size_t at : cheapest)
	{
		World::CreditLine &line = lines[at];
		const std::int64_t lent = std::min(credits, RoomOf(registry, identities, line));
		if (lent <= 0)
			continue;
		if (line.owed == 0)
			line.since = world.Clock().Step();
		AccountOf(registry, identities, Kind::CompanyAccount, line.companyId).balance -= lent;
		borrower.balance += lent;
		line.owed += lent;
		credits -= lent;
		Log(world, "region-credit", line.companyId, regionId, -lent);
	}
	return true;
}


void RepayCredit(
    SimWorld &world, const World::Identities &identities, const Content::CreditTuning &tuning,
    const std::string &regionId, std::int64_t tax)
{
	entt::registry &registry = world.Registry();
	const entt::entity region = identities.Require(Kind::Region, regionId);
	auto *pBorrowing = registry.try_get<World::Borrowing>(region);
	if (!pBorrowing || World::Owed(*pBorrowing) == 0 || !Fed(registry, identities, regionId))
		return;
	const Withholding share = Withhold(
	    tax, pBorrowing->taxCarry,
	    AnyDefaulted(*pBorrowing) ? tuning.defaultShareBps : tuning.repayShareBps);
	pBorrowing->taxCarry = share.carry;
	std::vector<World::CreditLine *> oldest;
	for (World::CreditLine &line : pBorrowing->lines)
		if (line.owed > 0)
			oldest.push_back(&line);
	std::ranges::stable_sort(oldest, {}, &World::CreditLine::since);
	std::int64_t left = share.treasury;
	for (World::CreditLine *pLine : oldest)
		left -= Pay(world, identities, regionId, *pLine, left);
	World::Tidy(registry, region);
}


void SettleCredit(
    SimWorld &world, const World::Identities &identities, const Content::TuningDefinition &tuning,
    const std::string &regionId, std::uint64_t daySteps, std::int64_t kept)
{
	entt::registry &registry = world.Registry();
	const entt::entity region = identities.Require(Kind::Region, regionId);
	auto *pBorrowing = registry.try_get<World::Borrowing>(region);
	if (!pBorrowing)
		return;
	const std::uint64_t now = world.Clock().Step();
	const std::uint64_t grace = static_cast<std::uint64_t>(tuning.credit.graceDays) * daySteps;
	for (World::CreditLine &line : pBorrowing->lines)
	{
		if (line.owed == 0)
			continue;
		World::Accrue(line.owed, line.carry, std::min(line.rateBps, tuning.charges.maxArrearsRateBps));
		if (line.defaulted)
			continue;

		// A period ends on the one day's end that falls within a day of it.
		const std::uint64_t stood = now - std::min(line.since, now);
		const bool ends = stood >= grace && stood % grace < daySteps;
		if (!ends || line.owed < line.most)
		{
			line.most = ends ? line.owed : std::max(line.most, line.owed);
			continue;
		}
		const std::int64_t treasury =
		    AccountOf(registry, identities, Kind::PublicAccount, regionId).balance;
		if (Fed(registry, identities, regionId) && treasury >= kept && treasury - kept >= line.owed)
			(void)Pay(world, identities, regionId, line, line.owed);
		if (line.owed == 0)
			continue;
		line.defaulted = true;
		Log(world, "region-default", line.companyId, regionId, 0);
	}
	World::Tidy(registry, region);
}
} // namespace Manifest::Trade
