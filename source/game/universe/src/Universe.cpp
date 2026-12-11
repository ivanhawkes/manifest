#include <manifest/universe/Universe.h>


namespace Manifest::Core
{
std::size_t NameCount(const UniverseNamePools &pools)
{
	std::size_t total = 0;
	for (const auto &[pool, names] : pools)
		total += names.size();
	return total;
}
} // namespace Manifest::Core
