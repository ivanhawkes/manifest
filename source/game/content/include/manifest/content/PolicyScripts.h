#pragma once

#include <functional>
#include <map>
#include <string>
#include <string_view>

#include <jettison/script/ScriptDefinition.h>

namespace Jettison::Vfs
{
class FileSystem;
}

namespace Manifest::Content
{
// The scripts a player may have a ship's standing policy rank its trades by (L39, docs/policies.md,
// "Policy scripts"): each defs/policy-scripts/<name>.yaml, an engine script definition whose name is
// what a policy names it by. Apart from the engine's own defs/scripts, whose host lets one script alone
// answer an input, and every one of these answers the same.
using PolicyScripts = std::map<std::string, Jettison::Script::ScriptDefinition, std::less<>>;

inline constexpr std::string_view kPolicyScriptDirectory = "defs/policy-scripts";

// Where their modules are: a directory a server's pack keeps and its content check covers.
inline constexpr std::string_view kPolicyModuleDirectory = "scripts/";

// The one input each answers: the score of the trade it is asked about.
inline constexpr std::string_view kScoreInput = "manifest.trade.score";

// Every policy script the files define. Throws Jettison::Serialise::FormatError for a definition that
// does not read, and ContentError naming the script for one that answers anything but kScoreInput or
// handles an event, or whose module is missing or outside kPolicyModuleDirectory.
PolicyScripts ReadPolicyScripts(const Jettison::Vfs::FileSystem &files);
} // namespace Manifest::Content
