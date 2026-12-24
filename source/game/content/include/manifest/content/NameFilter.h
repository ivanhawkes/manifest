#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Jettison::Vfs
{
class FileSystem;
}

namespace Manifest::Content
{
// The text's code points, none for bytes that are not UTF-8: a sequence cut short or broken, an
// overlong form, a surrogate or one past the last code point.
std::optional<std::u32string> CodePoints(std::string_view text);

// The word filter as authored (docs/companies.md, "The word filter"): the words by the language they
// are of, for whoever edits them, since a name is held to all of them. A word is letters alone, two or
// more; a * after it takes it at the start of a longer word too, one before it at the end of one, and
// one at each anywhere in one.
struct NameFilterDefinition
{
	std::map<std::string, std::vector<std::string>> words;
};

// The words no player may name a company or a ship with (D-213). Case, accents, a letter's wide or
// narrow form, katakana for hiragana and the usual digits and symbols for letters make no difference,
// nor do spaces or punctuation between a word's letters. An innocent word that holds a listed one is
// not refused for it, unless its * says so. The same on every machine: it reads no locale.
class NameFilter
{
  public:
	// Refuses nothing.
	NameFilter() = default;

	// Throws std::invalid_argument for a word that is not one, naming it.
	explicit NameFilter(const NameFilterDefinition &definition);

	// False for a name that is not UTF-8, which the commands refuse themselves.
	bool Refuses(std::string_view name) const;

  private:
	struct Word
	{
		std::u32string letters;
		bool starts{false};
		bool ends{false};
	};

	std::vector<Word> m_words;
};

// Where a package has it. It is no world content (Host::kWorldDirectories), as only admission asks it:
// a server's list need not be its clients', and a name admitted under one replays under any.
inline constexpr std::string_view kNameFilterFile = "filters/names.yaml";

// The file with the patches of the mounts over it. With none, as in a pack of a package's world alone
// (Host::WriteServerPack), a filter that refuses nothing, and a warning logged. Throws
// std::runtime_error naming the file for one unreadable or with a word that is not one.
NameFilter ReadNameFilter(const Jettison::Vfs::FileSystem &files);
} // namespace Manifest::Content
