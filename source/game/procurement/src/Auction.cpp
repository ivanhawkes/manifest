#include "Auction.h"

#include <algorithm>
#include <tuple>
#include <utility>
#include <vector>

#include <jettison/sim/Order.h>

#include <manifest/procurement/Procurement.h>

namespace Manifest::Procurement
{
using Command::Result;
using World::Kind;


Result Bidder(
    const entt::registry &registry, const World::Identities &identities, const Command::Actor &actor,
    const std::string &companyId)
{
	const entt::entity company = identities.Find(Kind::Company, companyId);
	if (company == entt::null)
		return Result::UnknownTarget;
	return registry.get<const World::Company>(company).principalId == actor.id ? Result::Succeeded
	                                                                           : Result::NotAuthorised;
}


Result MayBid(
    const entt::registry &registry, const World::Identities &identities, std::uint32_t maxBids,
    const std::string &tenderId, const std::string &companyId, std::uint64_t revision)
{
	const entt::entity held = identities.Find(Kind::Bid, World::BidId(tenderId, companyId));
	if (held != entt::null)
		return revision == registry.get<const World::Bid>(held).revision ? Result::Succeeded
		                                                                 : Result::StaleRevision;
	if (revision != 0)
		return Result::StaleRevision;
	std::uint32_t bids = 0;
	for (const auto [entity, bid] : registry.view<const World::Bid>().each())
		bids += bid.tenderId == tenderId ? 1 : 0;
	return bids < maxBids ? Result::Succeeded : Result::LimitReached;
}


void PlaceBid(entt::registry &registry, World::Identities &identities, World::Bid bid)
{
	const std::string id = World::BidId(bid.tenderId, bid.companyId);
	entt::entity entity = identities.Find(Kind::Bid, id);
	if (entity == entt::null)
		entity = identities.MustCreate(registry, Kind::Bid, id);
	World::Bid &held = registry.get_or_emplace<World::Bid>(entity);
	bid.revision = held.revision + 1;
	bid.influence += held.influence;
	held = std::move(bid);
}


Result WithdrawBid(
    entt::registry &registry, World::Identities &identities, const std::string &tenderId,
    const std::string &companyId)
{
	const entt::entity held = identities.Find(Kind::Bid, World::BidId(tenderId, companyId));
	if (held == entt::null)
		return Result::UnknownTarget;
	identities.Destroy(registry, held);
	return Result::Succeeded;
}


void DropBids(entt::registry &registry, World::Identities &identities, const std::string &tenderId)
{
	for (const entt::entity bid : Jettison::Sim::InEntityOrder<World::Bid>(registry))
		if (registry.get<const World::Bid>(bid).tenderId == tenderId)
			identities.Destroy(registry, bid);
}


Awarded CloseBids(
    entt::registry &registry, World::Identities &identities, const Content::ProcurementTuning &tuning,
    const std::string &tenderId, const std::function<std::int64_t(const World::Bid &)> &score)
{
	// The companies differ, so neither the total nor the entity ever decides.
	std::vector<
	    std::tuple<std::int64_t, std::uint64_t, std::uint64_t, std::string, std::int64_t, entt::entity>>
	    bids;
	for (const auto [entity, bid] : registry.view<const World::Bid>().each())
		if (bid.tenderId == tenderId)
			bids.emplace_back(score(bid), bid.step, bid.order, bid.companyId, bid.total, entity);
	std::ranges::sort(bids);
	Awarded awarded;
	if (!bids.empty())
		awarded.award = World::Award::Unbonded;
	for (const auto &[scored, step, order, companyId, total, entity] : bids)
	{
		const std::int64_t bond = BondOf(tuning, total);
		if (awarded.companyId.empty() &&
		    registry.get<const World::Account>(identities.Require(Kind::CompanyAccount, companyId))
		            .balance >= bond)
			awarded = {
			    entity == std::get<entt::entity>(bids.front()) ? World::Award::Lowest
			                                                   : World::Award::PastUnbonded,
			    companyId, total, bond};
		identities.Destroy(registry, entity);
	}
	return awarded;
}
} // namespace Manifest::Procurement
