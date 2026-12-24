#include "Names.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <jettison/ui/StringTable.h>

namespace Manifest::Client
{
namespace
{
// What the systems generated as the world runs are named by, before their count (Company's Generate).
constexpr std::string_view kGenerated = "Frontier";

// The kinds whose word is left out of an ID put in words: what a thing is, its place on the screen
// says.
constexpr std::array<std::string_view, 9> kKinds{
    "Item", "Hull", "Region", "Venue", "Planet", "System", "Organisation", "Skill", "Facility"};

// The letters of French and German names that are not ASCII, and what each sorts as.
constexpr std::array<std::pair<std::string_view, std::string_view>, 40> kLetters{
    {{"À", "a"}, {"Â", "a"},  {"Ä", "a"},  {"Ç", "c"},  {"É", "e"},  {"È", "e"}, {"Ê", "e"},
     {"Ë", "e"}, {"Î", "i"},  {"Ï", "i"},  {"Ô", "o"},  {"Ö", "o"},  {"Ù", "u"}, {"Û", "u"},
     {"Ü", "u"}, {"Ÿ", "y"},  {"Æ", "ae"}, {"Œ", "oe"}, {"ẞ", "ss"}, {"’", "'"}, {"à", "a"},
     {"â", "a"}, {"ä", "a"},  {"ç", "c"},  {"é", "e"},  {"è", "e"},  {"ê", "e"}, {"ë", "e"},
     {"î", "i"}, {"ï", "i"},  {"ô", "o"},  {"ö", "o"},  {"ù", "u"},  {"û", "u"}, {"ü", "u"},
     {"ÿ", "y"}, {"æ", "ae"}, {"œ", "oe"}, {"ß", "ss"}, {"–", "-"}}};


bool IsUpper(char byte)
{
	return std::isupper(static_cast<unsigned char>(byte)) != 0;
}


bool IsLower(char byte)
{
	return std::islower(static_cast<unsigned char>(byte)) != 0;
}


bool IsDigit(char byte)
{
	return std::isdigit(static_cast<unsigned char>(byte)) != 0;
}


// "ItemBrassGears" as "Brass Gears", and "Company12" as "Company 12".
std::string InWords(std::string_view id)
{
	for (const std::string_view kind : kKinds)
		if (id.starts_with(kind) && id.size() > kind.size() && IsUpper(id[kind.size()]))
		{
			id.remove_prefix(kind.size());
			break;
		}
	std::string words;
	for (std::size_t at = 0; at < id.size(); ++at)
	{
		const char byte = id[at];
		const char before = at > 0 ? id[at - 1] : ' ';
		const bool starts =
		    (IsUpper(byte) && (IsLower(before) || IsDigit(before) ||
		                       (IsUpper(before) && at + 1 < id.size() && IsLower(id[at + 1])))) ||
		    (IsDigit(byte) && IsLower(before));
		if (starts)
			words += ' ';
		words += byte == '-' || byte == '_' ? ' ' : byte;
	}
	return words;
}


// "PlanetFrontier1B" by the language's form for a planet and "1B"; none for any other ID.
std::optional<std::string> GeneratedName(const Jettison::Ui::StringTable &strings, std::string_view id)
{
	const std::size_t at = id.find(kGenerated);
	if (at == std::string_view::npos)
		return std::nullopt;
	const std::string_view designation = id.substr(at + kGenerated.size());
	if (designation.empty() || !IsDigit(designation.front()))
		return std::nullopt;
	const std::string key = std::format("manifest.names.generated.{}", id.substr(0, at));
	return strings.Find(key) ? std::optional{strings.Format(key, designation)} : std::nullopt;
}
} // namespace


std::string NameOf(
    const Jettison::Ui::StringTable &strings, std::string_view id, std::string_view given)
{
	if (id.empty())
		return {};
	for (const std::string_view names : {"manifest.names", "manifest.trees.name"})
		if (const auto text = strings.Find(std::format("{}.{}", names, id)))
			return std::string{*text};
	if (!given.empty() && given != id)
		return std::string{given};
	if (std::optional<std::string> name = GeneratedName(strings, id))
		return *std::move(name);
	return InWords(id);
}


std::string SortKeyOf(std::string_view name)
{
	std::string key;
	while (!name.empty())
	{
		const auto letter = std::ranges::find_if(
		    kLetters, [&name](const auto &each) { return name.starts_with(each.first); });
		if (letter != kLetters.end())
		{
			key += letter->second;
			name.remove_prefix(letter->first.size());
			continue;
		}
		key += static_cast<char>(std::tolower(static_cast<unsigned char>(name.front())));
		name.remove_prefix(1);
	}
	return key;
}
} // namespace Manifest::Client
