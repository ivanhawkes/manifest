#include "TestHelpers.h"

#include <cstddef>

#include <manifest/universe/Universe.h>


TEST_CASE("the name count is every pool's names")
{
	const Manifest::Core::UniverseNamePools pools{
	    {"latin", {"Aaron", "Bolivar", "Caius"}}, {"greek", {"Andreas", "Bessas"}}, {"norse", {}}};
	CHECK_EQ(Manifest::Core::NameCount(pools), std::size_t(5));
	CHECK_EQ(Manifest::Core::NameCount({}), std::size_t(0));
}
