#include <manifest/travel/Raids.h>

#include <algorithm>
#include <cmath>
#include <string>

#include <jettison/math/Integer.h>
#include <jettison/math/Random.h>

#include <manifest/config/SimulationConfig.h>
#include <manifest/content/Content.h>
#include <manifest/types/Units.h>

namespace Manifest::Travel
{
namespace
{
using Jettison::Sim::SimWorld;
using World::Kind;

constexpr double kWhole = Core::kWholeBps;


std::uint64_t TotesOf(const std::vector<World::Lot> &lots)
{
	std::uint64_t totes = 0;
	for (const World::Lot &lot : lots)
		totes += lot.totes;
	return totes;
}


// What everything the ship carries is worth at base prices, as raiders hear of it.
std::int64_t WorthOf(
    const SimWorld &world, const Fleet &fleet, const std::vector<World::Lot> &cargo,
    const std::vector<World::Lot> &freight)
{
	std::int64_t worth = 0;
	for (const std::vector<World::Lot> *pLots : {&cargo, &freight})
		for (const World::Lot &lot : *pLots)
			worth =
			    Jettison::Math::SaturatingAdd(worth, fleet.Appraise(world, {}, lot.itemId, lot.totes));
	return worth;
}


void Record(std::vector<World::Lot> &raided, const std::string &itemId, std::uint64_t totes)
{
	const auto at = std::ranges::find(raided, itemId, &World::Lot::itemId);
	if (at == raided.end())
		raided.push_back({itemId, totes});
	else
		at->totes += totes;
}


// What the insurer owes for that many totes of the item lost, off the cover as they are: none past the
// totes covered.
std::int64_t Owed(
    World::Insurance &insurance, int coverBps, std::string_view itemId, std::uint64_t totes)
{
	const auto lot = std::ranges::find(insurance.cover, itemId, &World::CoveredLot::itemId);
	if (lot == insurance.cover.end())
		return 0;
	const std::uint64_t lost = std::min(totes, lot->totes);
	const auto value = Jettison::Math::MulDiv(
	                       lot->value, static_cast<std::int64_t>(lost),
	                       static_cast<std::int64_t>(lot->totes), Jettison::Math::Round::Down)
	                       .value();
	lot->totes -= lost;
	lot->value -= value;
	if (lot->totes == 0)
		insurance.cover.erase(lot);
	return Jettison::Math::MulDiv(value, coverBps, Core::kWholeBps, Jettison::Math::Round::Down)
	    .value();
}
} // namespace


int RaidBps(const Content::RaidTuning &tuning, std::int64_t worth)
{
	return static_cast<int>(std::min<std::int64_t>(
	    tuning.mostChanceBps, tuning.chanceBps + (worth / tuning.creditsPerBps)));
}


std::int64_t PremiumOf(
    const Content::TuningDefinition &tuning, std::int64_t value, int raidBps, std::size_t cruises,
    std::int64_t held)
{
	if (value <= 0)
		return 0;
	const Content::InsuranceTuning &insurance = tuning.insurance;
	const double share = (tuning.raids.leastShareBps + tuning.raids.mostShareBps) / 2.0 / kWhole;
	const double expected = static_cast<double>(value) * share * (insurance.coverBps / kWhole) *
	                        (raidBps / kWhole) * static_cast<double>(cruises);
	const double empty =
	    1.0 - std::clamp(static_cast<double>(held) / static_cast<double>(insurance.reserve), 0.0, 1.0);
	const double loading =
	    (insurance.loadingBps + (insurance.mostLoadingBps - insurance.loadingBps) * empty) / kWhole;
	return std::max<std::int64_t>(1, static_cast<std::int64_t>(std::ceil(expected * loading)));
}


Underwriting Underwrite(
    const SimWorld &world, const World::Identities &identities, const Fleet &fleet, entt::entity ship,
    std::size_t cruises)
{
	Underwriting written;
	const Content::ContentSet &content = fleet.Content();
	if (!Content::SelectedScenario(content).raids || cruises == 0)
		return written;
	const entt::registry &registry = world.Registry();
	const std::vector<World::Lot> &cargo = registry.get<const World::Cargo>(ship).lots;
	const std::vector<World::Lot> freight =
	    World::FreightAboard(registry, registry.get<const World::Identity>(ship).id);
	if (TotesOf(cargo) + TotesOf(freight) == 0)
		return written;
	const int each = RaidBps(content.tuning.raids, WorthOf(world, fleet, cargo, freight));
	written.raidBps = static_cast<int>(
	    std::lround(kWhole * (1.0 - std::pow(1.0 - each / kWhole, static_cast<double>(cruises)))));

	const std::string &dockedAt = registry.get<const World::Ship>(ship).dockedAt;
	const entt::entity insurer = identities.Find(Kind::InsurerAccount, World::kInsurerId);
	if (dockedAt.empty() || insurer == entt::null)
		return written;
	std::int64_t value = 0;
	for (const World::Lot &lot : cargo)
		if (const std::int64_t credits = fleet.Appraise(world, dockedAt, lot.itemId, lot.totes);
		    credits > 0)
		{
			written.cover.push_back({lot.itemId, lot.totes, credits});
			value = Jettison::Math::SaturatingAdd(value, credits);
		}
	written.premium = PremiumOf(
	    content.tuning, value, each, cruises, registry.get<const World::Account>(insurer).balance);
	return written;
}


void Raid(SimWorld &world, const Fleet &fleet, entt::entity ship)
{
	const Content::ContentSet &content = fleet.Content();
	if (!Content::SelectedScenario(content).raids)
		return;
	entt::registry &registry = world.Registry();
	const std::string &shipId = registry.get<const World::Identity>(ship).id;
	World::Cargo &cargo = registry.get<World::Cargo>(ship);
	const std::vector<World::Lot> freight = World::FreightAboard(registry, shipId);
	const std::uint64_t aboard = TotesOf(cargo.lots) + TotesOf(freight);
	if (aboard == 0)
		return;
	const Content::RaidTuning &tuning = content.tuning.raids;
	auto random = Jettison::Math::Random::FromKeys(world.Clock().Step(), entt::to_integral(ship));
	if (random.Range(0, Core::kWholeBps - 1) >=
	    RaidBps(tuning, WorthOf(world, fleet, cargo.lots, freight)))
		return;
	const auto share =
	    static_cast<std::uint64_t>(random.Range(tuning.leastShareBps, tuning.mostShareBps));
	const std::uint64_t wanted =
	    std::max<std::uint64_t>(1, (aboard * share + Core::kWholeBps / 2) / Core::kWholeBps);

	// Each lot's part of the whole, so that together they are what the raiders want and no more.
	std::uint64_t passed = 0;
	const auto part = [&passed, aboard, wanted](std::uint64_t totes)
	{
		const std::uint64_t before = passed * wanted / aboard;
		passed += totes;
		return passed * wanted / aboard - before;
	};
	World::Journey &journey = registry.get<World::Journey>(ship);
	auto *pInsurance = registry.try_get<World::Insurance>(ship);
	const std::string &companyId = registry.get<const World::Ship>(ship).companyId;
	const auto report = [&](const std::string &itemId, std::uint64_t totes)
	{
		Record(journey.raided, itemId, totes);
		world.Events().Emit(
		    World::Activity{
		        .what = "raided",
		        .companyId = companyId,
		        .shipId = shipId,
		        .toId = journey.venueId,
		        .itemId = itemId,
		        .totes = totes});
		world.Events().Emit(World::Consumed{itemId, totes});
	};
	for (World::Lot &lot : cargo.lots)
		if (const std::uint64_t taken = part(lot.totes); taken > 0)
		{
			lot.totes -= taken;
			if (pInsurance)
				pInsurance->claim = Jettison::Math::SaturatingAdd(
				    pInsurance->claim,
				    Owed(*pInsurance, content.tuning.insurance.coverBps, lot.itemId, taken));
			report(lot.itemId, taken);
		}
	std::erase_if(cargo.lots, [](const World::Lot &lot) { return lot.totes == 0; });
	if (auto *pJob = registry.try_get<World::Job>(ship))
		World::ReconcileLot(*pJob, cargo);

	// A shipper's goods, contract by contract in the order they were posted.
	std::vector<std::pair<std::uint64_t, entt::entity>> contracts;
	for (const auto [entity, identity, contract] :
	     registry.view<const World::Identity, const World::Freight>().each())
		if (contract.state == World::TenderState::Awarded && contract.shipId == shipId &&
		    contract.Aboard() > 0)
			contracts.emplace_back(World::IssuedNumber(Kind::Freight, identity.id).value_or(0), entity);
	std::ranges::sort(contracts);
	for (const auto &[number, entity] : contracts)
	{
		World::Freight &contract = registry.get<World::Freight>(entity);
		if (const std::uint64_t taken = part(contract.Aboard()); taken > 0)
		{
			contract.raided += taken;
			report(contract.itemId, taken);
		}
	}
}


std::int64_t PayClaim(SimWorld &world, const World::Identities &identities, entt::entity ship)
{
	entt::registry &registry = world.Registry();
	auto *pInsurance = registry.try_get<World::Insurance>(ship);
	const entt::entity insurer = identities.Find(Kind::InsurerAccount, World::kInsurerId);
	if (!pInsurance || pInsurance->claim == 0 || insurer == entt::null)
		return 0;
	const std::string &companyId = registry.get<const World::Ship>(ship).companyId;
	World::Account &from = registry.get<World::Account>(insurer);
	World::Account &to =
	    registry.get<World::Account>(identities.Require(Kind::CompanyAccount, companyId));
	const std::int64_t paid =
	    std::min({pInsurance->claim, from.balance, Core::kMaxCredits - to.balance});
	if (paid <= 0)
		return 0;
	from.balance -= paid;
	to.balance += paid;
	pInsurance->claim -= paid;
	world.Events().Emit(
	    World::Activity{
	        .what = "claim-paid",
	        .companyId = companyId,
	        .shipId = registry.get<const World::Identity>(ship).id,
	        .credits = paid});
	return paid;
}
} // namespace Manifest::Travel
