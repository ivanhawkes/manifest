#include <manifest/content/PolicyScripts.h>

#include <format>

#include <jettison/sim/DefinitionRegistry.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/content/Content.h>

namespace Manifest::Content
{
PolicyScripts ReadPolicyScripts(const Jettison::Vfs::FileSystem &files)
{
	using Jettison::Script::ScriptDefinition;
	Jettison::Script::RegisterTypes();
	Jettison::Sim::DefinitionRegistry definitions{files};
	definitions.Load<ScriptDefinition>(
	    kPolicyScriptDirectory, Jettison::Serialise::FormatVersion{Jettison::Script::kScriptVersion});
	PolicyScripts scripts;
	for (const std::string &name : definitions.Names<ScriptDefinition>())
	{
		const ScriptDefinition &definition = *definitions.Find<ScriptDefinition>(name);
		const auto fail = [&name](std::string_view what)
		{ return ContentError{std::format("{}/{}.yaml: {}", kPolicyScriptDirectory, name, what)}; };
		if (definition.inputs.size() != 1 || definition.inputs.front().input != kScoreInput ||
		    !definition.events.empty())
			throw fail(
			    std::format("a policy script answers the input {} and nothing else", kScoreInput));
		if (!definition.module.starts_with(kPolicyModuleDirectory) || !files.Find(definition.module))
			throw fail(
			    std::format(
			        "there is no module '{}' under {}", definition.module, kPolicyModuleDirectory));
		scripts.emplace(name, definition);
	}
	return scripts;
}
} // namespace Manifest::Content
