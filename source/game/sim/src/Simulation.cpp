#include <manifest/sim/Simulation.h>

#include <algorithm>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <set>
#include <utility>

#include <jettison/core/Assert.h>
#include <jettison/core/Text.h>
#include <jettison/math/Random.h>

#include <manifest/types/Pricing.h>


namespace Manifest::Core
{
namespace
{
// Price model: the market price is the shared MarketPrice. A world's own deficit pushes its local
// price up, its surplus pushes it down, and the gap between two worlds is the trade.
constexpr double kLocalPriceBias = 0.9;
constexpr double kFreightRate = 0.08;
constexpr double kTradeFraction = 0.8;
// The most routes a tick settles, the best its buyers can pay for.
constexpr unsigned kRoutesPerTick = 25;

// Demand weight for the goods a population consumes whatever its age makes of it: the
// essentials, the medicines and the knowledge goods. Medicine and education are demand,
// not a craft to be tiered: a world that can make antibiotics consumes them, a world
// that cannot buys them, and the second is the trade the model exists to find.
constexpr double kEssentialDemandWeight = 2.5;

constexpr const char *kSystemSuffixes[] = {"Prime",   "Alpha", "Beta", "Gamma", "Delta",
                                           "Epsilon", "Zeta",  "Eta",  "Theta", "Iota"};

// The categories whose goods a world wants at every age, made by that world or bought
// from one that can. The ids are the loaded categories, so a good in an unknown category
// is wanted at the ordinary rate.
constexpr const char *kEssentialCategories[] = {
    "CategoryWater",
    "CategoryConsumables",
    "CategoryMedicine",
    "CategoryPharmaceuticals",
    "CategoryMedicalEquipment",
    "CategoryDrugs",
    "CategorySeeds",
    "CategoryFuels",
    "CategoryInformation",
    "CategoryWriting"};


// Fisher-Yates with the engine's pinned distribution: std::shuffle is allowed to
// draw differently across standard libraries, even with the same generator.
template <typename T> void Shuffle(std::vector<T> &values, Jettison::Math::Random &random)
{
	JETTISON_VERIFY(
	    values.size() <= static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()));
	for (std::size_t remaining = values.size(); remaining > 1; --remaining)
	{
		const auto index =
		    static_cast<std::size_t>(random.Range(0, static_cast<std::int32_t>(remaining - 1)));
		std::swap(values[remaining - 1], values[index]);
	}
}


double Clamp(double value, double low, double high)
{
	return std::max(low, std::min(high, value));
}


double LookUp(const std::map<std::string, double> &values, const std::string &key)
{
	const auto entry = values.find(key);

	return entry != values.end() ? entry->second : 0.0;
}


std::string PaddedIndex(unsigned index)
{
	const std::string digits = std::to_string(index);

	return digits.size() >= 2 ? digits : "0" + digits;
}


bool IsEssentialDemand(const std::string &categoryId)
{
	for (const auto *category : kEssentialCategories)
	{
		if (categoryId == category)
		{
			return true;
		}
	}

	return false;
}


// The age each good belongs in, keyed by the age's ageId. The merged documents write
// the age link out of the age anchor each item carries, so the link is a plain field by
// the time the loader is done with it, and it is optional: a good with no age of its own
// is in range at every age.
std::map<std::string, std::size_t> BuildAgeRanks(const std::vector<AgeNode> &ages)
{
	std::map<std::string, std::size_t> ranks;

	for (std::size_t index = 0; index < ages.size(); ++index)
	{
		ranks[ages[index].ageId] = index;
	}

	return ranks;
}


// Finds a world by id ("Civ-03") or by name, case insensitive. -1 when unknown.
int FindCivilisationIndex(const std::vector<Civilisation> &civilisations, const std::string &idOrName)
{
	const std::string wanted = Jettison::Core::ToLowerAscii(idOrName);

	for (std::size_t index = 0; index < civilisations.size(); ++index)
	{
		if (Jettison::Core::ToLowerAscii(civilisations[index].id) == wanted ||
		    Jettison::Core::ToLowerAscii(civilisations[index].name) == wanted)
		{
			return static_cast<int>(index);
		}
	}

	return -1;
}
} // namespace


// A route with the worlds it joins, by their place in the run's worlds, for settlement.
struct Simulation::PlannedRoute
{
	TradeRoute route;
	std::size_t seller{0};
	std::size_t buyer{0};
};


std::vector<std::pair<std::string, std::string>> Simulation::BuildNameDeck(
    const UniverseNamePools &names, unsigned seed) const
{
	std::vector<std::pair<std::string, std::string>> deck;

	for (const auto &[pool, poolNames] : names)
	{
		for (const auto &name : poolNames)
		{
			deck.emplace_back(pool, name);
		}
	}

	Jettison::Math::Random engine(seed);
	Shuffle(deck, engine);

	return deck;
}


bool Simulation::Generate(
    const Ages &ages, const Categories &categories, const Items &items, const UniverseNamePools &names,
    const GenerateOptions &options, std::string &errorMessage)
{
	errorMessage.clear();

	if (ages.empty())
	{
		errorMessage = "generation needs at least one age.";
		return false;
	}

	if (categories.empty())
	{
		errorMessage = "generation needs at least one category.";
		return false;
	}

	if (items.empty())
	{
		errorMessage = "generation needs at least one item.";
		return false;
	}

	if (names.empty())
	{
		errorMessage = "generation needs at least one universe name pool.";
		return false;
	}

	if (options.civilisationCount == 0)
	{
		errorMessage = "the civilisation count must be at least 1.";
		return false;
	}

	if (options.minSpecialties < 1 || options.minSpecialties > options.maxSpecialties)
	{
		errorMessage = "minSpecialties must be between 1 and maxSpecialties.";
		return false;
	}

	if (options.maxSpecialties > categories.size() ||
	    options.maxSpecialties > static_cast<unsigned>(std::numeric_limits<std::int32_t>::max()))
	{
		errorMessage = std::format(
		    "maxSpecialties {} exceeds the {} loaded categories.",
		    std::to_string(options.maxSpecialties), std::to_string(categories.size()));
		return false;
	}

	const std::vector<std::pair<std::string, std::string>> deck = BuildNameDeck(names, options.seed);

	if (deck.size() < options.civilisationCount)
	{
		errorMessage = std::format(
		    "the universe name pools hold {} names: not enough for {} civilisations.",
		    std::to_string(deck.size()), std::to_string(options.civilisationCount));
		return false;
	}

	// Validate before replacing the current world, so bad authored prices preserve the run.
	std::vector<Decimal> basePrices;
	basePrices.reserve(items.size());
	for (const auto &item : items)
	{
		const std::optional<Decimal> price = BasePrice(item.basePrice);
		if (!price)
		{
			errorMessage = std::format(
			    "item '{}' has invalid or oversized basePrice '{}'.", item.itemId, item.basePrice);
			return false;
		}
		basePrices.push_back(*price);
	}

	m_ages = ages;
	m_categories = categories;
	m_items = items;

	// The ranks are read after the ages are stored, and not before: an empty rank map
	// lets every good into every deck, which is the gate doing nothing while looking as
	// if it worked.
	const std::map<std::string, std::size_t> ageRanks = BuildAgeRanks(m_ages);
	m_civilisations.clear();
	m_tick = 0;

	// The engine owns both generator and distributions, so a standard library update
	// cannot change a universe drawn from the same seed.
	Jettison::Math::Random engine(options.seed);

	// Early ages are the common case, so a small universe is a primitive one.
	std::vector<double> ageWeights(m_ages.size());
	double totalWeight = 0.0;
	for (std::size_t index = 0; index < m_ages.size(); ++index)
	{
		ageWeights[index] = 1.0 / static_cast<double>(index + 1);
		totalWeight += ageWeights[index];
	}

	std::vector<std::string> categoryIds;
	categoryIds.reserve(m_categories.size());
	for (const auto &category : m_categories)
	{
		categoryIds.push_back(category.categoryId);
	}

	// The names already given, folded as lookup folds them: pools share names, and a name dealt a
	// suffix's cycle after its twin would otherwise hide the later world from lookup by name.
	std::set<std::string> takenNames;

	for (unsigned index = 0; index < options.civilisationCount; ++index)
	{
		Civilisation civ;

		civ.id = "Civ-" + PaddedIndex(index + 1);
		civ.pool = deck[index].first;
		civ.systemName =
		    deck[index].second + " " +
		    kSystemSuffixes[index % (sizeof(kSystemSuffixes) / sizeof(kSystemSuffixes[0]))];
		if (!takenNames.insert(Jettison::Core::ToLowerAscii(civ.systemName)).second)
		{
			civ.systemName += " (" + civ.id + ")";
		}
		civ.name = civ.systemName;

		double draw = engine.NextDouble() * totalWeight;
		std::size_t ageIndex = m_ages.size() - 1;
		for (std::size_t candidate = 0; candidate < m_ages.size(); ++candidate)
		{
			draw -= ageWeights[candidate];
			if (draw <= 0.0)
			{
				ageIndex = candidate;
				break;
			}
		}

		civ.ageIndex = ageIndex;
		civ.ageId = m_ages[ageIndex].ageId;

		const double era = 1.0 + static_cast<double>(ageIndex);
		civ.population = (0.05 + engine.NextDouble() * 1.95) * era;

		std::vector<std::string> shuffledCategories = categoryIds;
		Shuffle(shuffledCategories, engine);


		const unsigned specialtyTotal = std::min(
		    static_cast<unsigned>(shuffledCategories.size()),
		    static_cast<unsigned>(engine.Range(
		        static_cast<std::int32_t>(options.minSpecialties),
		        static_cast<std::int32_t>(options.maxSpecialties))));
		civ.specialties.assign(
		    shuffledCategories.begin(),
		    shuffledCategories.begin() + static_cast<std::ptrdiff_t>(specialtyTotal));

		// A later age makes a wider range of goods: the deck holds the goods this world's
		// age can make, so a world at AgeStone does not print antibiotics, and the goods of
		// an unknown age are in every deck.
		std::vector<std::size_t> goodsDeck;
		goodsDeck.reserve(m_items.size());
		for (std::size_t item = 0; item < m_items.size(); ++item)
		{
			const auto rank = ageRanks.find(m_items[item].ageId);
			if (rank == ageRanks.end() || rank->second <= ageIndex)
			{
				goodsDeck.push_back(item);
			}
		}
		Shuffle(goodsDeck, engine);

		const std::size_t goods =
		    std::min(goodsDeck.size(), static_cast<std::size_t>(4) + 3 * ageIndex);
		for (std::size_t made = 0; made < goods; ++made)
		{
			const ItemNode &item = m_items[goodsDeck[made]];
			const double units = (0.4 + engine.NextDouble() * 1.2) * era * civ.population;

			civ.production[item.itemId] = units;
			civ.stockpile[item.itemId] = units * 8.0;
		}

		for (const auto &item : m_items)
		{
			const auto made = civ.production.find(item.itemId);
			if (made != civ.production.end())
			{
				// A world consumes part of what it makes, leaving the surplus to trade.
				civ.demand[item.itemId] = made->second * (0.2 + engine.NextDouble() * 0.4);

				continue;
			}

			// A world buys the goods it does not make: the essentials, the medicines and
			// the knowledge goods at the essential rate, the rest at the ordinary one.
			const double weight = IsEssentialDemand(item.categoryId) ? kEssentialDemandWeight : 1.0;
			const double need = civ.population * (0.05 + engine.NextDouble() * 0.45) * weight;

			civ.demand[item.itemId] = need;

			// A starting inventory, so a world does not open every tick in shortage.
			civ.stockpile[item.itemId] = need * 4.0;
		}

		civ.treasury = static_cast<long long>(500.0 * era * civ.population);

		m_civilisations.push_back(std::move(civ));
	}

	MakeMarkets(basePrices);
	m_generated = true;

	return true;
}


void Simulation::MakeMarkets(const std::vector<Decimal> &basePrices)
{
	m_markets.clear();
	m_markets.reserve(m_items.size());
	const auto worlds = static_cast<double>(m_civilisations.size());

	for (std::size_t item = 0; item < m_items.size(); ++item)
	{
		const std::string &itemId = m_items[item].itemId;
		Market market;
		market.basePrice = basePrices[item];

		double surplus = 0.0;
		double deficit = 0.0;
		double supply = 0.0;
		double demand = 0.0;

		for (std::size_t index = 0; index < m_civilisations.size(); ++index)
		{
			const double made = LookUp(m_civilisations[index].production, itemId);
			const double need = LookUp(m_civilisations[index].demand, itemId);
			const double balance = made - need;

			supply += made;
			demand += need;

			if (balance > surplus)
			{
				surplus = balance;
				market.seller = index;
			}

			if (-balance > deficit)
			{
				deficit = -balance;
				market.buyer = index;
			}
		}

		market.average = (supply + demand) / worlds;
		if (market.basePrice > 0)
		{
			market.price = MarketPrice(market.basePrice, supply, demand);
		}

		if (surplus > 0.0 && deficit > 0.0 && market.price > 0)
		{
			const Civilisation &from = m_civilisations[market.seller];
			const Civilisation &to = m_civilisations[market.buyer];
			market.quantity = std::min(surplus, deficit) * kTradeFraction;
			market.sellPrice = LocalPrice(
			    market.price, LookUp(from.production, itemId), LookUp(from.demand, itemId),
			    market.average);
			market.buyPrice = LocalPrice(
			    market.price, LookUp(to.production, itemId), LookUp(to.demand, itemId), market.average);
		}

		m_markets.push_back(market);
	}
}


std::vector<Simulation::PlannedRoute> Simulation::PlanRoutes() const
{
	std::vector<PlannedRoute> routes;

	for (std::size_t item = 0; item < m_markets.size(); ++item)
	{
		const Market &market = m_markets[item];
		const std::string &itemId = m_items[item].itemId;
		const Civilisation &from = m_civilisations[market.seller];
		const double quantity = std::min(market.quantity, LookUp(from.stockpile, itemId));
		if (quantity <= 0.0)
		{
			continue;
		}

		const double sell = market.sellPrice.ToDouble();
		const double buy = market.buyPrice.ToDouble();
		const double freight = market.price.ToDouble() * kFreightRate * quantity;
		const double profit = quantity * (buy - sell) - freight;

		if (profit <= 0.0)
		{
			continue;
		}

		routes.push_back(
		    {{itemId, from.id, m_civilisations[market.buyer].id, quantity, market.sellPrice,
		      market.buyPrice, freight, profit, quantity * (sell + buy) / 2.0},
		     market.seller,
		     market.buyer});
	}

	std::sort(
	    routes.begin(), routes.end(),
	    [](const PlannedRoute &left, const PlannedRoute &right)
	    {
		    if (left.route.profit != right.route.profit)
		    {
			    return left.route.profit > right.route.profit;
		    }

		    return left.route.itemId < right.route.itemId;
	    });

	return routes;
}


bool Simulation::IsGenerated() const
{
	return m_generated;
}


long long Simulation::GetTick() const
{
	return m_tick;
}


const std::vector<Civilisation> &Simulation::GetCivilisations() const
{
	return m_civilisations;
}


const std::vector<ItemNode> &Simulation::GetItems() const
{
	return m_items;
}


const Civilisation *Simulation::FindCivilisation(const std::string &idOrName) const
{
	const int index = FindCivilisationIndex(m_civilisations, idOrName);

	return index >= 0 ? &m_civilisations[static_cast<std::size_t>(index)] : nullptr;
}


const ItemNode *Simulation::FindItem(const std::string &itemId) const
{
	for (const auto &item : m_items)
	{
		if (item.itemId == itemId)
		{
			return &item;
		}
	}

	return nullptr;
}


const Simulation::Market *Simulation::FindMarket(const std::string &itemId) const
{
	const ItemNode *item = FindItem(itemId);

	return item != nullptr ? &m_markets[static_cast<std::size_t>(item - m_items.data())] : nullptr;
}


Decimal Simulation::GetPrice(const std::string &itemId) const
{
	const Market *market = FindMarket(itemId);

	return market != nullptr ? market->price : Decimal{0};
}


Decimal Simulation::GetLocalPrice(const std::string &civilisationId, const std::string &itemId) const
{
	const Civilisation *civ = FindCivilisation(civilisationId);
	const Market *market = FindMarket(itemId);

	if (civ == nullptr || market == nullptr || market->price <= 0)
	{
		return Decimal{0};
	}

	return LocalPrice(
	    market->price, LookUp(civ->production, itemId), LookUp(civ->demand, itemId), market->average);
}


Decimal Simulation::LocalPrice(Decimal marketPrice, double made, double need, double average)
{
	if (average <= 0.0)
	{
		return marketPrice;
	}

	const double bias = Clamp(kLocalPriceBias * (need - made) / average, -0.9, 0.9);

	const auto price = Decimal::TryFromDouble(marketPrice.ToDouble() * (1.0 + bias));
	JETTISON_VERIFY(price.has_value());
	return *price;
}


std::vector<TradeRoute> Simulation::PlanTrade(unsigned limit) const
{
	std::vector<TradeRoute> routes;

	if (!m_generated)
	{
		return routes;
	}

	for (PlannedRoute &planned : PlanRoutes())
	{
		if (routes.size() == limit)
		{
			break;
		}

		routes.push_back(std::move(planned.route));
	}

	return routes;
}


bool Simulation::AdvanceTick(std::string &errorMessage)
{
	errorMessage.clear();

	if (!m_generated)
	{
		errorMessage = "nothing to advance: generate the universe first.";
		return false;
	}

	for (auto &civ : m_civilisations)
	{
		for (const auto &entry : civ.production)
		{
			civ.stockpile[entry.first] += entry.second;
		}

		double unmet = 0.0;
		for (const auto &entry : civ.demand)
		{
			double &stock = civ.stockpile[entry.first];

			const double taken = std::min(stock, entry.second);
			stock -= taken;
			unmet += entry.second - taken;
		}

		if (unmet > 0.0)
		{
			civ.unmetDemand += unmet;
			++civ.shortageTicks;
		}
	}

	// Down the whole ranking, against the treasuries as earlier routes leave them: a route its buyer
	// cannot pay takes none of the tick's trades from an affordable one below it.
	unsigned settled = 0;
	for (const PlannedRoute &planned : PlanRoutes())
	{
		if (settled == kRoutesPerTick)
		{
			break;
		}

		const TradeRoute &route = planned.route;
		Civilisation &seller = m_civilisations[planned.seller];
		Civilisation &buyer = m_civilisations[planned.buyer];

		// 2^63 rounds to double but LLONG_MAX does not. Check the exclusive bound
		// before casting, then check the integer addition before moving goods.
		if (LookUp(seller.stockpile, route.itemId) < route.quantity || !(route.payment < 0x1p63))
		{
			continue;
		}
		const auto paid = static_cast<long long>(route.payment);
		if (buyer.treasury < paid || seller.treasury > std::numeric_limits<long long>::max() - paid)
		{
			continue;
		}

		seller.stockpile[route.itemId] -= route.quantity;
		buyer.stockpile[route.itemId] += route.quantity;

		seller.treasury += paid;
		buyer.treasury -= paid;
		++settled;
	}

	++m_tick;

	return true;
}


double Simulation::GetPriceIndex() const
{
	double ratioTotal = 0.0;
	std::size_t counted = 0;

	for (const Market &market : m_markets)
	{
		if (market.basePrice <= 0)
		{
			continue;
		}

		ratioTotal += market.price.ToDouble() / market.basePrice.ToDouble();
		++counted;
	}

	return counted > 0 ? ratioTotal / static_cast<double>(counted) : 0.0;
}
} // namespace Manifest::Core
