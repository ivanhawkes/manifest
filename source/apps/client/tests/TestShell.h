#pragma once

#include <stdexcept>
#include <string_view>

#include <entt/entt.hpp>
#include <glm/vec3.hpp>

#include <jettison/animation/RigLoader.h>
#include <jettison/app/Game.h>
#include <jettison/jobs/IoWorker.h>
#include <jettison/resource/ResourceManager.h>
#include <jettison/scene/Scene.h>
#include <jettison/scene/SceneSystems.h>
#include <jettison/scene/SimProxies.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/vfs/FileSystem.h>

// The suites of the client's app share it (MANIFEST_MOD_DIRECTORY, which each defines).
namespace Manifest::Test
{
namespace Scene = Jettison::Scene;
namespace Sim = Jettison::Sim;

// The shell as the helm's view reads it, without a window: a world, a scene, and the package's content.
// What the view does not read throws.
class TestShell final : public Jettison::App::Shell
{
  public:
	explicit TestShell(Sim::SimWorld &shown) : world{shown}
	{
		assets.AddMount({"base", MANIFEST_MOD_DIRECTORY});
		Jettison::Animation::RegisterRigLoader(resources);
	}


	// A frame: the snapshot taken again, the proxies placed from it, and the scene composed.
	void Frame()
	{
		resources.Update();
		snapshot = Sim::Capture(world);
		Scene::SyncSimProxies(scene.Registry(), snapshot, snapshot, 1.0, 0.0);
		Scene::SceneUpdateSystem{&resources}.Update(scene.Registry(), 0.0f);
	}


	Sim::SimWorld &World() override
	{
		return world;
	}


	void Show(Sim::SimWorld * /*world*/, Jettison::App::ShownSteps /*steps*/) override
	{
		throw std::logic_error{"not read"};
	}


	void Resync() override
	{
		throw std::logic_error{"not read"};
	}


	Scene::Scene &Scene() override
	{
		return scene;
	}


	const Sim::Snapshot &Snapshot() const override
	{
		return snapshot;
	}


	const Sim::Snapshot &Previous() const override
	{
		return snapshot;
	}


	double Alpha() const override
	{
		return 1.0;
	}


	entt::entity ActiveCamera() const override
	{
		return entt::null;
	}


	void SetFade(const glm::vec3 & /*colour*/, float /*amount*/) override
	{
		throw std::logic_error{"not read"};
	}


	bool SceneReady() const override
	{
		return true;
	}


	Jettison::Vfs::FileSystem &Assets() override
	{
		return assets;
	}


	Jettison::Resource::ResourceManager &Resources() override
	{
		return resources;
	}


	Jettison::Input::InputSystem &Input() override
	{
		throw std::logic_error{"not read"};
	}


	void SetGameContext(std::string_view /*context*/) override
	{
		throw std::logic_error{"not read"};
	}


	Sim::Controller Player() const override
	{
		throw std::logic_error{"not read"};
	}


	void PlaySequence(std::string_view /*name*/, double /*from*/) override
	{
		throw std::logic_error{"not read"};
	}


	void SetPalette(std::string_view /*name*/) override
	{
		throw std::logic_error{"not read"};
	}


	std::string_view Palette() const override
	{
		throw std::logic_error{"not read"};
	}


	Jettison::Core::Config &UserSettings() override
	{
		throw std::logic_error{"not read"};
	}


	void SaveSettings() override
	{
		throw std::logic_error{"not read"};
	}

	Sim::SimWorld &world;
	Jettison::Vfs::FileSystem assets;
	Jettison::Jobs::IoWorker worker;
	Jettison::Resource::ResourceManager resources{
	    assets, worker, {.hotReload = false, .pollInterval = {}, .settleLoads = true}};
	Scene::Scene scene{&resources};
	Sim::Snapshot snapshot;
};
} // namespace Manifest::Test
