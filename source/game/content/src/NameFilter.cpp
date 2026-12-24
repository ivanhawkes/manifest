#include <manifest/content/NameFilter.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <exception>
#include <format>
#include <span>
#include <stdexcept>
#include <utility>

#include <jettison/core/Log.h>
#include <jettison/core/Text.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/serialise/Archive.h>
#include <jettison/vfs/FileSystem.h>

namespace Manifest::Content
{
namespace
{
constexpr Jettison::Core::Category kContent{"content"};
constexpr Jettison::Serialise::FormatVersion kFormat{1};

// UTF-8's forms: a continuation byte's top bits, the least code point each length may encode (a
// smaller one is an overlong form), the surrogates, which are UTF-16's and never UTF-8's, and the last
// code point.
constexpr unsigned char kContinuationMask = 0xC0;
constexpr unsigned char kContinuation = 0x80;
constexpr unsigned kContinuationBits = 6;
constexpr unsigned char kPayloadMask = 0x3F;
constexpr std::size_t kMaxSequence = 4;
constexpr std::array<char32_t, kMaxSequence + 1> kLeastOfLength{0, 0, 0x80, 0x800, 0x10000};
constexpr char32_t kFirstSurrogate = 0xD800;
constexpr char32_t kLastSurrogate = 0xDFFF;
constexpr char32_t kLastCodePoint = 0x10FFFF;

// The fewest letters a listed word has, and the most a piece of one spelled apart has ("f u ck"): more,
// and two innocent words side by side would spell one, as the French "Mer de" does.
constexpr std::size_t kLeastLetters = 2;
constexpr std::size_t kMostInPiece = 2;

// What the letters from U+00C0 to U+017F are without their accents, a space for the two signs among
// them. Those that are two letters are Spelled's.
constexpr char32_t kFirstAccented = 0xC0;
constexpr std::string_view kUnaccented =
    "aaaaaaaceeeeiiiidnooooo ouuuuyps"
    "aaaaaaaceeeeiiiidnooooo ouuuuypy"
    "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkkllllllllll"
    "nnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";
constexpr char32_t kLastAccented = 0x17F;
static_assert(kUnaccented.size() == kLastAccented - kFirstAccented + 1);

// The narrow katakana, U+FF66 to U+FF9D, as hiragana.
constexpr char32_t kFirstNarrow = 0xFF66;
constexpr std::u32string_view kNarrow =
    U"をぁぃぅぇぉゃゅょっーあいうえおかきくけこさしすせそたちつてと"
    U"なにぬねのはひふへほまみむめもやゆよらりるれろわん";
constexpr char32_t kLastNarrow = 0xFF9D;
static_assert(kNarrow.size() == kLastNarrow - kFirstNarrow + 1);

// The full-width forms of ASCII's printable characters, and how far they are from them.
constexpr char32_t kFirstWide = 0xFF01;
constexpr char32_t kLastWide = 0xFF5E;
constexpr char32_t kWideBy = 0xFEE0;

// Katakana with a hiragana, and how far they are from it; and the mark that lengthens either.
constexpr char32_t kFirstKatakana = 0x30A1;
constexpr char32_t kLastKatakana = 0x30F6;
constexpr char32_t kKatakanaBy = 0x60;
constexpr char32_t kLengthMark = U'ー';

// The marks, combining and narrow, that voice the kana before them: a voiced kana is the next code
// point after its own, and a half-voiced one the next after that.
constexpr std::array<char32_t, 2> kVoicing{0x3099, 0xFF9E};
constexpr std::array<char32_t, 2> kHalfVoicing{0x309A, 0xFF9F};

using Range = std::pair<char32_t, char32_t>;

// Dropped, since what is either side of one reads as one word: the apostrophes, the accents written
// apart, and what shows as nothing, a soft hyphen, zero-width characters and joiners.
constexpr std::array<Range, 9> kDropped{
    {{U'\'', U'\''},
     {U'`', U'`'},
     {0xAD, 0xAD},
     {0xB4, 0xB4},
     {0x2BC, 0x2BC},
     {0x300, 0x36F},
     {0x200B, 0x200F},
     {0x2018, 0x2019},
     {0xFEFF, 0xFEFF}}};

// From U+0370 on, what is no letter: general punctuation to the symbols and arrows, the CJK
// punctuation but its repeat mark, the middle dot, the compatibility forms not read above, and emoji.
constexpr char32_t kFirstOther = 0x370;
constexpr std::array<Range, 6> kSigns{
    {{0x2000, 0x2BFF},
     {0x3000, 0x3004},
     {0x3006, 0x3040},
     {0x30FB, 0x30FB},
     {0xFE00, 0xFFFF},
     {0x1F000, 0x1FFFF}}};

// A digit or a symbol written for a letter, and the other letter it may be.
struct Swap
{
	char32_t sign{};
	char32_t letter{};
	char32_t other{};
};
constexpr std::array<Swap, 17> kSwaps{
    {{U'0', U'o', U'o'},
     {U'1', U'i', U'l'},
     {U'2', U'z', U'z'},
     {U'3', U'e', U'e'},
     {U'4', U'a', U'a'},
     {U'5', U's', U's'},
     {U'6', U'g', U'g'},
     {U'7', U't', U't'},
     {U'8', U'b', U'b'},
     {U'9', U'g', U'g'},
     {U'@', U'a', U'a'},
     {U'$', U's', U's'},
     {U'€', U'e', U'e'},
     {U'£', U'l', U'l'},
     {U'!', U'i', U'i'},
     {U'|', U'i', U'l'},
     {U'+', U't', U't'}}};

// Those of them that also end a word, "Go!", and are a letter only with more of one after.
constexpr std::u32string_view kEnding = U"!|+";

// A run of one script is a word where no space parts them, as in Japanese.
enum class Script
{
	Latin,
	Hiragana,
	Katakana,
	Other
};

// A letter of a name as the filter reads it, 0 for what parts two words.
struct Letter
{
	char32_t letter{0};
	char32_t other{0};
	Script script{Script::Latin};
	bool swapped{false};
};


bool Within(char32_t point, std::span<const Range> ranges)
{
	return std::ranges::any_of(
	    ranges, [point](const Range &range) { return point >= range.first && point <= range.second; });
}


// Whether an ending mark is one there, by the point after it, 0 for none.
bool Ends(char32_t point, char32_t next)
{
	return kEnding.find(point) != std::u32string_view::npos &&
	       (next == 0 || next == U' ' || kEnding.find(next) != std::u32string_view::npos);
}


// A character of two letters, without its case; empty for any other.
std::string_view Spelled(char32_t point)
{
	switch (point)
	{
		case U'ß':
		case U'ẞ': return "ss";
		case U'æ':
		case U'Æ': return "ae";
		case U'œ':
		case U'Œ': return "oe";
		default: return {};
	}
}


// Adds what the point reads as to the letters before it; the point after it is 0 for none.
void Fold(std::vector<Letter> &letters, char32_t point, char32_t next)
{
	if (point >= kFirstWide && point <= kLastWide)
		point -= kWideBy;
	if (Within(point, kDropped))
		return;
	const bool voicing = std::ranges::find(kVoicing, point) != kVoicing.end();
	if (voicing || std::ranges::find(kHalfVoicing, point) != kHalfVoicing.end())
	{
		if (!letters.empty() && letters.back().script != Script::Latin)
			letters.back().letter = letters.back().other = letters.back().letter + (voicing ? 1 : 2);
		return;
	}
	const auto add = [&letters](char32_t letter, Script script)
	{ letters.push_back({letter, letter, script}); };
	if (const std::string_view spelled = Spelled(point); !spelled.empty())
	{
		for (const char letter : spelled)
			add(static_cast<unsigned char>(letter), Script::Latin);
		return;
	}
	if (point >= U'A' && point <= U'Z')
		point += U'a' - U'A';
	else if (point >= kFirstAccented && point <= kLastAccented)
		point = static_cast<unsigned char>(kUnaccented[point - kFirstAccented]);
	if (point >= U'a' && point <= U'z')
		add(point, Script::Latin);
	else if (const auto swap = std::ranges::find(kSwaps, point, &Swap::sign);
	         swap != kSwaps.end() && !Ends(point, next))
		letters.push_back({swap->letter, swap->other, Script::Latin, true});
	else if (point == kLengthMark && !letters.empty())
		add(point, letters.back().script);
	else if (point >= kFirstKatakana && point <= kLastKatakana)
		add(point - kKatakanaBy, Script::Katakana);
	else if (point >= kFirstNarrow && point <= kLastNarrow)
		add(kNarrow[point - kFirstNarrow], Script::Katakana);
	else if (point < kFirstOther || Within(point, kSigns))
		letters.push_back({});
	else if (point >= kFirstKatakana - kKatakanaBy && point <= kLastKatakana - kKatakanaBy)
		add(point, Script::Hiragana);
	else
		add(point, Script::Other);
}


std::vector<Letter> Read(std::u32string_view points)
{
	std::vector<Letter> letters;
	for (std::size_t at = 0; at < points.size(); ++at)
		Fold(letters, points[at], at + 1 < points.size() ? points[at + 1] : 0);
	return letters;
}


// Whether the letters are the word's, at least half of them written as letters: "T17" is no word.
bool Same(std::span<const Letter> letters, std::u32string_view word)
{
	const auto swapped = static_cast<std::size_t>(std::ranges::count(letters, true, &Letter::swapped));
	return swapped * 2 <= word.size() && std::ranges::equal(
	                                         letters, word, [](const Letter &letter, char32_t each)
	                                         { return letter.letter == each || letter.other == each; });
}


// The letters in pieces, parted at what is no letter, and by script too when asked.
std::vector<std::span<const Letter>> Parted(std::span<const Letter> letters, bool byScript)
{
	std::vector<std::span<const Letter>> pieces;
	for (std::size_t begin = 0; begin < letters.size();)
	{
		std::size_t end = begin;
		while (end < letters.size() && letters[end].letter != 0 &&
		       (!byScript || letters[end].script == letters[begin].script))
			++end;
		if (end > begin)
			pieces.push_back(letters.subspan(begin, end - begin));
		begin = std::max(end, begin + 1);
	}
	return pieces;
}


// Whether pieces of a letter or two, side by side, spell the word between them.
bool SpelledApart(std::span<const std::span<const Letter>> pieces, std::u32string_view word)
{
	for (std::size_t first = 0; first < pieces.size(); ++first)
	{
		std::vector<Letter> run;
		for (std::size_t at = first;
		     at < pieces.size() && pieces[at].size() <= kMostInPiece && run.size() < word.size(); ++at)
			run.insert(run.end(), pieces[at].begin(), pieces[at].end());
		if (Same(run, word))
			return true;
	}
	return false;
}
} // namespace


std::optional<std::u32string> CodePoints(std::string_view text)
{
	std::u32string points;
	for (std::size_t at = 0; at < text.size();)
	{
		const auto lead = static_cast<unsigned char>(text[at]);
		const std::size_t length = Jettison::Core::Utf8SequenceLength(lead);
		if (length == 0 || length > text.size() - at)
			return std::nullopt;

		// The lead byte's own bits: all of an ASCII byte's, else those below its length's marker.
		char32_t point = length == 1 ? lead : lead & (kPayloadMask >> (length - 1));
		for (std::size_t next = at + 1; next < at + length; ++next)
		{
			const auto byte = static_cast<unsigned char>(text[next]);
			if ((byte & kContinuationMask) != kContinuation)
				return std::nullopt;
			point = (point << kContinuationBits) | (byte & kPayloadMask);
		}
		if (point < kLeastOfLength.at(length) || point > kLastCodePoint ||
		    (point >= kFirstSurrogate && point <= kLastSurrogate))
			return std::nullopt;
		points.push_back(point);
		at += length;
	}
	return points;
}


NameFilter::NameFilter(const NameFilterDefinition &definition)
{
	for (const auto &[language, words] : definition.words)
		for (const std::string &authored : words)
		{
			std::string_view text = authored;
			Word word;
			word.ends = text.starts_with('*');
			if (word.ends)
				text.remove_prefix(1);
			word.starts = text.ends_with('*');
			if (word.starts)
				text.remove_suffix(1);
			const std::vector<Letter> letters = Read(CodePoints(text).value_or(std::u32string{}));
			if (letters.size() < kLeastLetters ||
			    std::ranges::any_of(
			        letters, [](const Letter &each) { return each.letter == 0 || each.swapped; }))
				throw std::invalid_argument{std::format(
				    "'{}' of '{}' is not a word: it needs two letters or more, and nothing but letters "
				    "between its *s",
				    authored, language)};
			for (const Letter &letter : letters)
				word.letters.push_back(letter.letter);
			m_words.push_back(std::move(word));
		}
}


bool NameFilter::Refuses(std::string_view name) const
{
	const std::optional<std::u32string> points = CodePoints(name);
	if (!points)
		return false;

	// Read with its digits and symbols as the letters they stand for, and then as what they are, so
	// that a number after a word hides nothing.
	std::vector<Letter> letters = Read(*points);
	for (const bool swaps : {true, false})
	{
		if (!swaps)
			std::ranges::replace_if(letters, &Letter::swapped, Letter{});
		const std::vector<std::span<const Letter>> whole = Parted(letters, false);
		const std::vector<std::span<const Letter>> pieces = Parted(letters, true);
		for (const Word &word : m_words)
		{
			const std::size_t size = word.letters.size();
			const auto holds = [&word, size](std::span<const Letter> piece)
			{
				if (piece.size() < size)
					return false;
				const std::size_t past = piece.size() - size;
				const std::size_t last = word.ends ? past : 0;
				for (std::size_t at = word.starts ? 0 : last; at <= last; ++at)
					if ((word.starts || at == past) && Same(piece.subspan(at, size), word.letters))
						return true;
				return false;
			};
			if (std::ranges::any_of(word.starts && word.ends ? whole : pieces, holds) ||
			    SpelledApart(pieces, word.letters))
				return true;
		}
	}
	return false;
}


NameFilter ReadNameFilter(const Jettison::Vfs::FileSystem &files)
{
	static const bool registered = []
	{
		using namespace Jettison::Reflect;
		RegisterType<NameFilterDefinition>("Manifest.NameFilter")
		    .Field<&NameFilterDefinition::words>("words", Attribute::Saved);
		return true;
	}();
	(void)registered;
	try
	{
		const std::optional<Jettison::Vfs::PatchedFile> found = files.ReadPatched(kNameFilterFile);
		if (!found)
		{
			Jettison::Core::Log(
			    Jettison::Core::Severity::Warning, kContent,
			    "No {}: players may name companies and ships anything", kNameFilterFile);
			return {};
		}
		return NameFilter{Jettison::Serialise::YamlArchive::ReadLayered<NameFilterDefinition>(
		    Jettison::Serialise::LayersOf(*found), kFormat)};
	}
	catch (const std::exception &problem)
	{
		throw std::runtime_error{std::format("{}: {}", kNameFilterFile, problem.what())};
	}
}
} // namespace Manifest::Content
