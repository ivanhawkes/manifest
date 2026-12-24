#include "TestHelpers.h"

#include <stdexcept>
#include <string>
#include <string_view>

#include <jettison/vfs/FileSystem.h>

#include <manifest/content/NameFilter.h>

using namespace Manifest::Content;

namespace
{
// The package's own list, as the host reads it.
NameFilter Authored()
{
	Jettison::Vfs::FileSystem files;
	files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
	return ReadNameFilter(files);
}
} // namespace


TEST_CASE("The package's words are refused however they are written")
{
	const NameFilter filter = Authored();
	for (const std::string_view name :
	     {"Fuck",     "The Flying FUCK", "fück",         "ｆｕｃｋ", "f.u.c.k", "F U C K",
	      "f u ck",   "f-u-c-k 1",       "motherfucker", "5hit",     "sh1t",    "$hit",
	      "SH!T",     "Shit 2",          "b1tch",        "Dick",     "a$$hole", "n1gger",
	      "merde",    "Merde !",         "ENCULÉ",       "encule",   "pede",    "Scheiße",
	      "SCHEISSE", "Megascheiss",     "Ar5chloch",    "まんこ",   "マンコ",  "ﾏﾝｺ",
	      "ま ん こ", "おまんこ号",      "ちんぽ丸",     "くそ",     "強姦丸"})
	{
		CAPTURE(name);
		CHECK(filter.Refuses(name));
	}
}


TEST_CASE("Innocent names holding a listed word are not refused")
{
	const NameFilter filter = Authored();
	for (const std::string_view name : {"Scunthorpe", "Essex Trader",     "Sussex",
	                                    "Dickens",    "Dickinson & Sons", "Moby Dickson",
	                                    "Shiitake",   "Matsushita",       "Cockburn",
	                                    "Penistone",  "Grapeseed",        "Drapers",
	                                    "Titan",      "Spice Runner",     "Spicer",
	                                    "Hancock",    "Assassin",         "Bass Line",
	                                    "Therapist",  "Sextant",          "Pakistan Star",
	                                    "Kestrel",    "Ada Freight 2",    "T17",
	                                    "Unit 5",     "Mer de Glace",     "Computer",
	                                    "Dispute",    "Réputé",           "Députés",
	                                    "Technique",  "Torpédo",          "Marschall",
	                                    "Fickle",     "Hurenberg",        "Schurenhof",
	                                    "Negeri",     "Barsch",           "Nuttentaler",
	                                    "ひまんこう", "くそう",           "",
	                                    "\xff"})
	{
		CAPTURE(name);
		CHECK_FALSE(filter.Refuses(name));
	}
	CHECK_FALSE(NameFilter{}.Refuses("fuck"));
}


TEST_CASE("A word's stars say where in a longer one it is refused")
{
	const NameFilter filter{{{{"en", {"plain", "start*", "*end", "*any*"}}}}};
	CHECK(filter.Refuses("a plain one"));
	CHECK_FALSE(filter.Refuses("plainly"));
	CHECK_FALSE(filter.Refuses("explain"));
	CHECK(filter.Refuses("Starter"));
	CHECK_FALSE(filter.Refuses("upstart"));
	CHECK(filter.Refuses("weekend"));
	CHECK_FALSE(filter.Refuses("ending"));
	CHECK(filter.Refuses("companyard"));

	for (const std::string_view bad : {"", "*", "a", "two words", "w0rd", "a.b", "\xff\xff"})
	{
		CAPTURE(bad);
		CHECK_THROWS_AS((NameFilter{{{{"en", {std::string{bad}}}}}}), std::invalid_argument);
	}
}


TEST_CASE("A server's overlay changes the list, and a broken one is told of by its file")
{
	const Jettison::Test::Scratch overlay{Manifest::Test::ScratchName("names")};
	Jettison::Vfs::FileSystem files;
	files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
	overlay.Put(
	    "filters/names.patch.yaml",
	    "version: 1\nwords: {en: !append [zorg], de: !remove [neger], nl: [klootzak]}\n");
	files.AddMount({"server", overlay.Directory()});
	const NameFilter filter = ReadNameFilter(files);
	CHECK(filter.Refuses("Zorg"));
	CHECK(filter.Refuses("Klootzak"));
	CHECK(filter.Refuses("shit"));
	CHECK_FALSE(filter.Refuses("Neger"));

	overlay.Put("filters/names.patch.yaml", "version: 1\nwords: {en: !append [two words]}\n");
	CHECK_THROWS_WITH_AS(
	    ReadNameFilter(files), doctest::Contains("filters/names.yaml: 'two words'"),
	    std::runtime_error);

	// A package's world alone has none.
	CHECK_FALSE(ReadNameFilter(Jettison::Vfs::FileSystem{}).Refuses("shit"));
}
