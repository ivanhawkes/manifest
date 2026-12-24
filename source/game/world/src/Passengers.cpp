#include <manifest/world/Passengers.h>

#include <entt/entity/registry.hpp>

#include <jettison/math/Integer.h>
#include <jettison/reflect/Reflect.h>

namespace Manifest::World
{
std::uint32_t PeopleOf(const std::vector<Party> &parties)
{
	std::uint32_t people = 0;
	for (const Party &party : parties)
		people += party.people;
	return people;
}


std::uint32_t PassengersAboard(const entt::registry &registry, entt::entity ship)
{
	const auto *pAboard = registry.try_get<const Parties>(ship);
	return pAboard ? PeopleOf(pAboard->parties) : 0;
}


std::int64_t FareAt(const Party &party, std::uint64_t step, std::uint64_t lateSteps)
{
	if (step <= party.due)
		return party.fare;
	const std::uint64_t late = step - party.due;
	if (late >= lateSteps)
		return 0;
	return Jettison::Math::MulDiv(
	           party.fare, static_cast<std::int64_t>(lateSteps - late),
	           static_cast<std::int64_t>(lateSteps), Jettison::Math::Round::Down)
	    .value();
}


std::optional<std::string> Broken(const Parties &parties)
{
	if (parties.parties.empty())
		return "a list of passengers has no party";
	for (const Party &party : parties.parties)
	{
		if (party.partyId.empty() || party.regionId.empty() || party.originId.empty() ||
		    party.destinationId.empty() || party.originId == party.destinationId)
			return "a party has no ID, region, or way from one venue to another";
		if (party.people == 0 || party.people > kMostParty || party.fare < 1 || party.until > party.due)
			return "a party is of no people or too many, pays no fare, or is due before it is taken";
	}
	return std::nullopt;
}


void RegisterPassengerTypes()
{
	using namespace Jettison::Reflect;
	constexpr Attribute kSaved = Attribute::Saved;
	RegisterType<Party>("Manifest.World.Party")
	    .Field<&Party::partyId>("partyId", kSaved)
	    .Field<&Party::regionId>("regionId", kSaved)
	    .Field<&Party::originId>("originId", kSaved)
	    .Field<&Party::destinationId>("destinationId", kSaved)
	    .Field<&Party::people>("people", kSaved)
	    .Field<&Party::fare>("fare", kSaved)
	    .Field<&Party::until>("until", kSaved)
	    .Field<&Party::due>("due", kSaved);
	RegisterType<Parties>("Manifest.World.Parties").Field<&Parties::parties>("parties", kSaved);
}
} // namespace Manifest::World
