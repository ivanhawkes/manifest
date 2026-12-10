#include <manifest/types/Sorted.h>

#include <doctest/doctest.h>

#include <string>
#include <vector>

namespace
{
struct Entry
{
	std::string key;
	int value{0};
};
} // namespace


TEST_CASE("A sorted range finds the element of a key, and none for a key it lacks")
{
	std::vector<Entry> entries{{"a", 1}, {"c", 3}, {"e", 5}};
	Entry *pFound = Manifest::Core::FindSorted(entries, std::string{"c"}, &Entry::key);
	REQUIRE(pFound != nullptr);
	CHECK(pFound->value == 3);
	pFound->value = 4;
	CHECK(entries[1].value == 4);
	CHECK(Manifest::Core::FindSorted(entries, std::string{"b"}, &Entry::key) == nullptr);
	CHECK(Manifest::Core::FindSorted(entries, std::string{"f"}, &Entry::key) == nullptr);

	const std::vector<int> numbers{1, 2, 4};
	const int *pNumber = Manifest::Core::FindSorted(numbers, 4);
	REQUIRE(pNumber != nullptr);
	CHECK(*pNumber == 4);
	CHECK(Manifest::Core::FindSorted(numbers, 3) == nullptr);
}
