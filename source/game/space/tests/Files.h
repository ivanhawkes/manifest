#pragma once

#include <jettison/serialise/Archive.h>
#include <manifest/space/StarSystem.h>

#include <doctest/doctest.h>

#include <string>
#include <string_view>

// What the space suite's file-based tests share: an edit of a fixture's text, and a system read from
// it as content reads one, through its registered type, then resolved.
namespace Manifest::SpaceTests
{
inline std::string Replace(std::string text, const std::string &from, const std::string &to)
{
	const auto at = text.find(from);
	REQUIRE(at != std::string::npos);
	return text.replace(at, from.size(), to);
}


inline Manifest::Space::StarSystem ReadSystem(std::string_view text)
{
	Manifest::Space::RegisterSystemTypes();
	auto system = Jettison::Serialise::YamlArchive::Read<Manifest::Space::StarSystem>(
	    text, Jettison::Serialise::FormatVersion{Manifest::Space::kStarSystemFormatVersion});
	Manifest::Space::Resolve(system);
	return system;
}
} // namespace Manifest::SpaceTests
