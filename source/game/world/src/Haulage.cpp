#include <manifest/world/Haulage.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include <jettison/math/Integer.h>
#include <jettison/sim/SimWorld.h>

#include <manifest/types/Pricing.h>
#include <manifest/world/Identities.h>
#include <manifest/world/State.h>

namespace Manifest::World
{
double BaseWorth(const Content::ContentSet &content, std::string_view itemId, std::uint64_t totes)
{
	const Core::ItemNode *pItem = Content::FindItem(content, itemId);
	const auto price = pItem ? Core::BasePrice(pItem->basePrice) : std::nullopt;
	return price ? price->ToDouble() * Content::UnitsPerTote(*pItem) * static_cast<double>(totes) : 0.0;
}


namespace
{
// Whether the company's own player directs the venue's operator, so that a charge between them would
// only go round.
bool Runs(
    const entt::registry &registry, const Identities &identities, const std::string &venueId,
    std::string_view companyId)
{
	const entt::entity operatedBy = identities.Find(
	    Kind::Organisation,
	    registry.get<const Broker>(identities.Require(Kind::Broker, venueId)).operatorId);
	return operatedBy != entt::null &&
	       registry.get<const Organisation>(operatedBy).principalId ==
	           registry.get<const Company>(identities.Require(Kind::Company, std::string{companyId}))
	               .principalId;
}
} // namespace


int HandlingBps(
    const entt::registry &registry, const Identities &identities, std::string_view venueId,
    std::string_view companyId)
{
	const std::string venue{venueId};
	return Runs(registry, identities, venue, companyId)
	           ? 0
	           : registry.get<const Fees>(identities.Require(Kind::Market, venue)).handlingBps;
}


std::int64_t ChargeOf(double worth, int rateBps)
{
	return Jettison::Math::SaturatingCast<std::int64_t>(
	    std::ceil(worth * rateBps / static_cast<double>(Core::kWholeBps)));
}


void PayHandling(
    Jettison::Sim::SimWorld &world, const Identities &identities, const Content::ContentSet &content,
    entt::entity ship, std::string_view itemId, std::uint64_t totes)
{
	entt::registry &registry = world.Registry();
	const Ship &record = registry.get<const Ship>(ship);
	const std::int64_t charge = ChargeOf(
	    BaseWorth(content, itemId, totes),
	    HandlingBps(registry, identities, record.dockedAt, record.companyId));
	if (charge == 0)
		return;
	Account &account =
	    registry.get<Account>(identities.Require(Kind::CompanyAccount, record.companyId));
	Account &venue = registry.get<Account>(identities.Require(Kind::VenueAccount, record.dockedAt));
	const std::int64_t paid = std::min({charge, account.balance, Core::kMaxCredits - venue.balance});
	account.balance -= paid;
	venue.balance += paid;
	world.Events().Emit(
	    Activity{
	        .what = "handling",
	        .companyId = record.companyId,
	        .shipId = registry.get<const Identity>(ship).id,
	        .placeId = record.dockedAt,
	        .itemId = std::string{itemId},
	        .totes = totes,
	        .credits = -paid});
	if (paid == charge)
		return;
	if (!registry.all_of<Arrears>(ship))
		registry.emplace<Arrears>(ship, 0, 0, world.Clock().Step());
	std::int64_t &owed = registry.get<Arrears>(ship).owed;
	owed = Jettison::Math::SaturatingAdd(owed, charge - paid);
}


int HaulBps(
    const entt::registry &registry, const Identities &identities, const Content::ContentSet &content,
    std::string_view venueId, std::string_view companyId)
{
	const std::string venue{venueId};
	return Runs(registry, identities, venue, companyId)
	           ? content.tuning.haulage.crewBps
	           : registry.get<const Fees>(identities.Require(Kind::Market, venue)).haulBps;
}


void PayHaul(
    Jettison::Sim::SimWorld &world, const Identities &identities, const Content::ContentSet &content,
    std::string_view venueId, std::string_view regionId, Account &payer, std::int64_t charge,
    int haulBps)
{
	if (charge <= 0)
		return;
	entt::registry &registry = world.Registry();
	const std::string region{regionId};
	const auto account = [&](Kind kind, const std::string &id) -> Account &
	{ return registry.get<Account>(identities.Require(kind, id)); };
	const auto share = [](std::int64_t of, int bps, std::int64_t whole)
	{ return Jettison::Math::MulDiv(of, bps, whole, Jettison::Math::Round::Down).value(); };
	const std::int64_t wages = share(charge, content.tuning.haulage.crewBps, haulBps);
	const std::int64_t tax = share(
	    wages, registry.get<const Region>(identities.Require(Kind::Region, region)).wageTaxBps,
	    Core::kWholeBps);
	payer.balance -= charge;
	for (const auto &[pAccount, credits] :
	     {std::pair{&account(Kind::HouseholdAccount, region), wages - tax},
	      std::pair{&account(Kind::PublicAccount, region), tax},
	      std::pair{&account(Kind::VenueAccount, std::string{venueId}), charge - wages}})
	{
		if (credits > Core::kMaxCredits - pAccount->balance)
			throw std::overflow_error{
			    std::format("a haul's charge at '{}' exceeds an account", venueId)};
		pAccount->balance += credits;
	}
}


const Hauled *FindHauled(
    const std::vector<Hauled> &goods, std::string_view venueId, std::string_view itemId)
{
	const HoldingKey key{venueId, itemId};
	const auto at = std::ranges::lower_bound(goods, key, {}, HauledKeyOf);
	return at == goods.end() || HauledKeyOf(*at) != key ? nullptr : &*at;
}


Hauled &HauledAt(std::vector<Hauled> &goods, std::string_view venueId, std::string_view itemId)
{
	const HoldingKey key{venueId, itemId};
	const auto at = std::ranges::lower_bound(goods, key, {}, HauledKeyOf);
	if (at != goods.end() && HauledKeyOf(*at) == key)
		return *at;
	return *goods.insert(at, {std::string{venueId}, std::string{itemId}});
}


void Settled(std::vector<Hauled> &goods)
{
	std::erase_if(goods, [](const Hauled &each) { return each.ground == 0 && each.moving == 0; });
}
} // namespace Manifest::World
