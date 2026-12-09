#pragma once

#include <map>
#include <string>

#include <jettison/sim/DefinitionRegistry.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/content/Content.h>

namespace Manifest::Test
{
// The scenario's content as the staged package holds it (MANIFEST_MOD_DIRECTORY, which the suite
// defines), loaded once a run; a suite that changes it changes a copy.
inline const Content::ContentSet &Scenario(const std::string &name)
{
	static std::map<std::string, Content::ContentSet> loaded;
	auto found = loaded.find(name);
	if (found == loaded.end())
	{
		Jettison::Vfs::FileSystem files;
		files.AddMount({"manifest", MANIFEST_MOD_DIRECTORY});
		Jettison::Sim::DefinitionRegistry definitions{files};
		found = loaded.emplace(name, Content::LoadScenario(files, definitions, name)).first;
	}
	return found->second;
}
} // namespace Manifest::Test
