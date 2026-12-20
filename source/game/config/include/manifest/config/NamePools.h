#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <vector>


namespace Manifest::Core
{
// Name pools for the generated solar systems: the Manifest.NamePool definitions, authored in
// data/universe/solar-system-names.yaml, each pool's names (latin, greek, ...) in authored order, by
// the pool's key.
//
// Ordered by key so iteration order is the same on every platform: the simulation draws names from
// a seeded generator over this order.
using UniverseNamePools = std::map<std::string, std::vector<std::string>, std::less<>>;

// Total names across every pool.
inline std::size_t NameCount(const UniverseNamePools &pools)
{
	std::size_t total = 0;
	for (const auto &[pool, names] : pools)
		total += names.size();
	return total;
}
} // namespace Manifest::Core
