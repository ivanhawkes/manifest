#pragma once

#include <string>
#include <string_view>

namespace Jettison::Ui
{
class StringTable;
}

namespace Manifest::Client
{
// What the player reads for an ID (L65, docs/client.md, "Names"), the first there is of: the language's
// manifest.names.<ID>, or manifest.trees.name.<ID> for a skill or a facility; the name given, a
// player's for a company or a ship; for a place of a system the world generated, the language's form
// for its kind (manifest.names.generated.<kind>) with its count and its planet's letter; and the ID in
// words, for what a mod adds with no name. Empty for no ID alone.
std::string NameOf(
    const Jettison::Ui::StringTable &strings, std::string_view id, std::string_view given = {});

// What a name is sorted by in a list the player reads: its letters in lower case with no accents, so
// "Écrou" comes before "Fer". Japanese keeps its own characters, which sort by their code points.
std::string SortKeyOf(std::string_view name);
} // namespace Manifest::Client
