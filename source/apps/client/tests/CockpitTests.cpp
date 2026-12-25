#include "CabinButtons.h"
#include "CabinLamps.h"
#include "CabinText.h"
#include "ClientGame.h"
#include "HelmView.h"
#include "TestShell.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <doctest/doctest.h>
#include <entt/entt.hpp>
#include <glm/common.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/trigonometric.hpp>

#include <jettison/animation/Components.h>
#include <jettison/app/Fonts.h>
#include <jettison/audio/AudioSystem.h>
#include <jettison/audio/DrivenSounds.h>
#include <jettison/audio/EventSounds.h>
#include <jettison/core/Config.h>
#include <jettison/dock/Docks.h>
#include <jettison/ecs/Scheduler.h>
#include <jettison/host/Session.h>
#include <jettison/input/Actions.h>
#include <jettison/input/InputCode.h>
#include <jettison/input/ShellActions.h>
#include <jettison/render/Camera.h>
#include <jettison/render/SceneView.h>
#include <jettison/scene/Components.h>
#include <jettison/sim/DefinitionRegistry.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/ui/UiSystem.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/client/CabinPages.h>
#include <manifest/client/ClientModel.h>
#include <manifest/client/PilotInput.h>
#include <manifest/client/ShipCameras.h>
#include <manifest/client/ShipLook.h>
#include <manifest/host/Start.h>
#include <manifest/world/State.h>

namespace Scene = Jettison::Scene;
namespace Sim = Jettison::Sim;
using Manifest::Client::CabinButtons;
using Manifest::Client::CabinPage;
using Manifest::Client::CabinPlace;
using Manifest::Client::ClientGame;
using Manifest::Client::ClientModel;
using Manifest::Client::HelmView;
using Manifest::Client::kCabinPages;
using Manifest::Client::kPlaces;

namespace
{
constexpr const char *kHull = "hull-lone-trader-starter";
constexpr double kLength = 9.8;
constexpr float kFrame = 0.01f;

glm::dvec3 PlaceOf(const entt::registry &scene, entt::entity entity)
{
	return glm::dvec3{scene.get<Scene::WorldTransformComponent>(entity).matrix[3]};
}


// The eye of a pilot in the ship's seat, in the frame of the scene the ship is shown in.
glm::dvec3 EyeIn(const entt::registry &scene, entt::entity cabin)
{
	Jettison::Vfs::FileSystem files;
	files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
	const glm::dvec3 seat = Manifest::Client::ReadShipCameras(files, kHull).seat * kLength;
	const glm::dmat4 &matrix = scene.get<Scene::WorldTransformComponent>(cabin).matrix;
	return glm::dvec3{matrix * glm::dvec4{seat, 1.0}};
}


// A shell the whole client runs on: the player's settings, and a camera in the scene that the test
// holds.
class ClientShell final : public Manifest::Test::TestShell
{
  public:
	explicit ClientShell(Sim::SimWorld &shown) : TestShell{shown}, camera{scene.Registry().create()}
	{
		scene.Registry().emplace<Scene::TransformComponent>(camera);
		scene.Registry().emplace<Scene::CameraComponent>(camera);
	}


	entt::entity ActiveCamera() const override
	{
		return camera;
	}


	void SetGameContext(std::string_view /*context*/) override
	{
	}


	Jettison::Input::InputSystem &Input() override
	{
		return input;
	}


	Jettison::Core::Config &UserSettings() override
	{
		return settings;
	}


	void SaveSettings() override
	{
		++saves;
	}


	Jettison::Audio::AudioSystem *Audio() override
	{
		return &audio;
	}

	entt::entity camera;
	Jettison::Audio::AudioSystem audio{assets, {.output = Jettison::Audio::Output::None}};
	Jettison::Input::InputSystem input;
	Jettison::Core::Config settings;
	int saves{0};
};


// The client played from the starter's seat: a company founded and the helm taken, docked, the camera
// at the pilot's eye, looking that many degrees over level.
struct Cockpit
{
	explicit Cockpit(double looks) : pitch{looks}
	{
		files.AddMount({"engine", MANIFEST_ENGINE_ASSETS});
		files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
		(void)Jettison::App::LoadShellFonts(ui);
		Jettison::Input::DefineShellActions(shell.input);
		shell.input.PushContext("shell");
		game.Register(shell);
		ui.SetLanguage("en");
		game.OpenUi(ui, shell);
		Frames(1);
		REQUIRE(game.Press("provision"));
		Frames(1);
		game.Show(ClientGame::kTravel);
		ui.Update(0.0);
		REQUIRE(game.Press("take-helm"));
		Frames(1);
		REQUIRE(game.Press("change-view"));
		Frames(3);
		shell.input.PushContext(Manifest::Client::PilotInput::kContext);
		Frames(1);
		for (const auto [entity, screens] : scene.view<Scene::ScreensComponent>().each())
			cabin = entity;
		REQUIRE(scene.valid(cabin));
	}


	void Frames(int count)
	{
		for (int each = 0; each < count; ++each)
		{
			shell.input.Poll();
			game.PollInput(shell.input, shell);
			world.Step();
			(void)shell.Frame(kFrame);
			for (const auto [ship, screens, at] :
			     scene.view<Scene::ScreensComponent, Scene::WorldTransformComponent>().each())
				scene.emplace_or_replace<Scene::CameraPoseComponent>(
				    shell.camera, EyeIn(scene, ship),
				    glm::normalize(glm::quat_cast(glm::dmat3{at.matrix})) *
				        glm::angleAxis(glm::radians(pitch), glm::dvec3{1.0, 0.0, 0.0}));
			game.UpdateUi(shell);
			ui.Update(0.0);
		}
	}


	// The input pressed for a frame, and time enough for a button to come down.
	void Tap(const Jettison::Input::InputCode &code)
	{
		shell.input.SetButton(code, true);
		Frames(1);
		shell.input.SetButton(code, false);
		Frames(10);
	}


	// Let go of its pad, and lifted clear by the docks.
	void Undock()
	{
		REQUIRE(game.Press("undock"));
		const auto held = [this]
		{ return world.Registry().all_of<Jettison::Dock::Docking>(game.Model()->ShipEntity()); };
		for (int step = 0; step < 600 && held(); ++step)
			Frames(1);
		REQUIRE_FALSE(held());
	}


	// The page kept for the screen in the player's settings, "none" before any is.
	std::string Kept(std::string_view place)
	{
		return shell.settings.GetString(std::format("helm.screens.{}", place)).value_or("none");
	}


	// The element of the panels and the HUD over the view, null for one not seen.
	Rml::Element *Over(const std::string &id)
	{
		Rml::Element *pElement = ui.Context().GetRootElement()->GetElementById(id);
		return pElement != nullptr && pElement->IsVisible(true) ? pElement : nullptr;
	}

	static constexpr int kWidth = 1920;
	static constexpr int kHeight = 1080;

	std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Sim::SimWorld &world = session->World();
	ClientShell shell{world};
	entt::registry &scene = shell.scene.Registry();
	Jettison::Vfs::FileSystem files;
	Jettison::Ui::UiSystem ui{files, kWidth, kHeight};
	ClientGame game{session->GetGame()};
	double pitch;
	entt::entity cabin{entt::null};
};
} // namespace


TEST_CASE("The starter's screens each have a button for every page, under the pilot's eye")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Sim::SimWorld &world = session->World();
	ClientModel model{world, Manifest::Host::HostedServices(*session)};
	Manifest::Test::TestShell shell{world};
	HelmView view;
	entt::registry &scene = shell.scene.Registry();
	const auto frame = [&](float seconds)
	{
		view.Update(shell, model);
		return shell.Frame(seconds);
	};
	model.Provision("Ada", "Ada Co", "Kestrel");
	world.Step();
	model.Refresh();
	model.Helm(true);
	world.Step();
	model.Refresh();
	for (int settling = 0; settling < 3; ++settling)
		frame(0.0f);
	CabinButtons &buttons = view.Buttons();
	const glm::dvec3 eye = EyeIn(scene, view.CabinModel());

	// Each drawn, and under the cursor that is on it; none beside the screens.
	for (const CabinPlace place : kPlaces)
	{
		double across = -1.0;
		for (std::size_t at = 0; at < kCabinPages.size(); ++at)
		{
			const CabinButtons::Named name{place, static_cast<CabinPage>(at)};
			CAPTURE(NameOf(place));
			CAPTURE(NameOf(name.page));
			const entt::entity cap = buttons.Cap(name);
			REQUIRE(scene.valid(cap));
			CHECK(scene.all_of<Jettison::Animation::SkeletonComponent>(cap));
			CHECK(scene.get<Scene::ClipPlayerComponent>(cap).problem.empty());
			const glm::dvec3 way = PlaceOf(scene, cap) - eye;
			CHECK(buttons.Under(scene, {eye, glm::normalize(way)}) == name);
			CHECK_FALSE(buttons.Under(scene, {eye, -way}).has_value());

			// In the order of the names over them.
			const glm::dmat4 into =
			    glm::inverse(scene.get<Scene::WorldTransformComponent>(view.CabinModel()).matrix);
			const double x = (into * glm::dvec4{PlaceOf(scene, cap), 1.0}).x;
			CHECK(x > across);
			across = x;
		}
	}
	CHECK_FALSE(buttons.Under(scene, {eye, PlaceOf(scene, view.CabinModel()) - eye}).has_value());

	// Lit for the page shown, the player's own choice brighter, and the pointed at a little.
	const auto glow = [&](CabinPlace place, CabinPage page)
	{ return scene.get<Scene::MeshComponent>(buttons.Cap({place, page})).emissiveScale.a; };
	const std::array shown{CabinPage::Flight, CabinPage::Thrust, CabinPage::Stores};
	buttons.Light(
	    scene, shown, {std::nullopt, CabinPage::Thrust, std::nullopt},
	    CabinButtons::Named{CabinPlace::Right, CabinPage::Map});
	CHECK(glow(CabinPlace::Centre, CabinPage::Thrust) > glow(CabinPlace::Left, CabinPage::Flight));
	CHECK(glow(CabinPlace::Left, CabinPage::Flight) > glow(CabinPlace::Right, CabinPage::Map));
	CHECK(glow(CabinPlace::Right, CabinPage::Map) > glow(CabinPlace::Left, CabinPage::Map));

	// Pressed, it goes in, does what it is for at the bottom, is heard there, and springs back out.
	const CabinButtons::Named name{CabinPlace::Left, CabinPage::Scope};
	const entt::entity cap = buttons.Cap(name);
	const auto in = [&, from = PlaceOf(scene, cap)]
	{ return glm::distance(PlaceOf(scene, cap), from); };
	const auto depth = [&, home = in()] { return in() - home; };
	REQUIRE(buttons.Press(scene, name));
	std::vector<std::string> heard;
	double deepest = 0.0;
	std::optional<CabinPage> down;
	for (int step = 0; step < 40; ++step)
	{
		const float before = scene.get<Scene::ClipPlayerComponent>(cap).time;
		for (const Scene::ClipEventFired &event : frame(kFrame))
		{
			heard.push_back(event.name);
			const float at = event.name == "cabin.button.down" ? Manifest::Client::kDownSeconds
			                                                   : Manifest::Client::kUpSeconds;
			CHECK(before < at + 1.0e-4f);
			CHECK(before + kFrame >= at - 1.0e-4f);
		}
		if (const auto page = buttons.Down(scene, CabinPlace::Left))
		{
			CHECK_FALSE(down);
			down = page;
			CHECK(heard == std::vector<std::string>{"cabin.button.down"});
			CHECK(depth() == doctest::Approx(0.007).epsilon(0.05));
			buttons.Light(scene, shown, {}, std::nullopt);
			CHECK(glow(name.screen, name.page) > 1.0f);
		}
		deepest = std::max(deepest, depth());
	}
	CHECK(down == CabinPage::Scope);
	CHECK(heard == std::vector<std::string>{"cabin.button.down", "cabin.button.up"});
	CHECK(deepest == doctest::Approx(0.007).epsilon(0.05));
	CHECK(depth() == doctest::Approx(0.0).epsilon(1.0e-4));
	buttons.Light(scene, shown, {}, std::nullopt);
	CHECK(glow(name.screen, name.page) < 0.1f);

	// One pressed after it before it is down lets it through.
	REQUIRE(buttons.Press(scene, name));
	CHECK_FALSE(buttons.Down(scene, CabinPlace::Left).has_value());
	CHECK(buttons.Down(scene, CabinPlace::Left, true) == CabinPage::Scope);
	CHECK_FALSE(buttons.Down(scene, CabinPlace::Left, true).has_value());

	// Its sounds, which the shell plays for the clip's events, are there.
	Jettison::Audio::RegisterTypes();
	Jettison::Sim::DefinitionRegistry definitions{shell.assets};
	definitions.Load<Jettison::Audio::EventSound>(
	    Jettison::Audio::kEventSoundDirectory,
	    Jettison::Serialise::FormatVersion{Jettison::Audio::kEventSoundVersion});
	const Jettison::Audio::EventSounds sounds{definitions};
	CHECK(sounds.Sounds() == 3);
	for (const char *pSound :
	     {"audio/cabin-button-down.wav", "audio/cabin-button-up.wav", "audio/cabin-switch.wav"})
		CHECK(shell.assets.Exists(pSound));

	// Left, nothing of them is.
	model.Helm(false);
	world.Step();
	model.Refresh();
	frame(0.0f);
	CHECK_FALSE(scene.valid(cap));
	CHECK(buttons.Cap(name) == entt::entity{entt::null});
}


TEST_CASE("A cabin's screen is turned by a key and by a click on its button, and the ship flies on")
{
	using Jettison::Input::Keys::Character;
	Cockpit seat{-25.0};

	// By the key: the button of the next page is pressed, and the screen turns once it is down.
	seat.shell.input.SetButton(Character('1'), true);
	seat.Frames(1);
	CHECK(seat.Kept("left") == "none");
	seat.shell.input.SetButton(Character('1'), false);
	seat.Frames(10);
	CHECK(seat.Kept("left") == "docking");

	// Two quick presses are two pages on.
	for (int press = 0; press < 2; ++press)
	{
		seat.shell.input.SetButton(Character('1'), true);
		seat.Frames(1);
		seat.shell.input.SetButton(Character('1'), false);
		seat.Frames(1);
	}
	seat.Frames(10);
	CHECK(seat.Kept("left") == "stores");

	// Off its berth with the throttle held at a quarter, as a pilot has it who reaches for a button.
	seat.Undock();
	seat.Tap(Jettison::Input::Gamepad::DpadUp);
	const auto throttle = [&seat]
	{ return seat.ui.ElementText(seat.game.Document(ClientGame::kHelm), "helm-throttle"); };
	REQUIRE(throttle() == "25");

	// Where a button is in the frame.
	Jettison::Vfs::FileSystem looks;
	looks.AddMount({"base", MANIFEST_MOD_DIRECTORY});
	const auto look = Manifest::Client::ReadShipLook(looks, kHull);
	const auto button = std::ranges::find_if(
	    look.buttons, [](const auto &each)
	    { return each.screen == CabinPlace::Right && each.page == CabinPage::Thrust; });
	REQUIRE(button != look.buttons.end());
	const auto point = [&]
	{
		const Jettison::Render::CameraView camera = Jettison::Render::ActiveCameraView(seat.scene);
		const glm::dvec3 at = glm::conjugate(glm::dquat{camera.orientation}) *
		                      (glm::dvec3{
		                           seat.scene.get<Scene::WorldTransformComponent>(seat.cabin).matrix *
		                           glm::dvec4{button->at * kLength, 1.0}} -
		                       camera.position);
		const double half = Jettison::Render::TanHalfFov(camera);
		const double aspect = double{Cockpit::kWidth} / Cockpit::kHeight;
		seat.ui.Context().ProcessMouseMove(
		    static_cast<int>((0.5 + (0.5 * at.x / -at.z / half / aspect)) * Cockpit::kWidth),
		    static_cast<int>((0.5 - (0.5 * at.y / -at.z / half)) * Cockpit::kHeight), 0);
	};

	point();
	seat.Frames(2);
	const auto lit = [&seat]
	{
		int count = 0;
		for (const auto [entity, press, mesh] :
		     seat.scene.view<Scene::ClipPlayerComponent, Scene::MeshComponent>().each())
			count += mesh.emissiveScale.a > 0.39f && mesh.emissiveScale.a < 0.41f;
		return count;
	};
	CHECK(lit() == 1);
	CHECK(seat.Kept("right") == "auto");
	const Jettison::Input::InputCode click{Jettison::Input::Device::MouseButton, 0};
	seat.Tap(click);
	CHECK(seat.Kept("right") == "thrust");
	CHECK(seat.Kept("left") == "stores");
	CHECK(seat.shell.saves > 0);
	CHECK(throttle() == "25");
	CHECK(seat.game.Model()->Readout().assist);
	CHECK(seat.game.Model()->AtHelm());

	// Pressed again it is back on automatic.
	seat.Tap(click);
	CHECK(seat.Kept("right") == "auto");
	CHECK(seat.ui.Problems() == 0);
}


TEST_CASE("The cabin's lamps are turned by their switch, by key and a click, and kept as they were put")
{
	Cockpit seat{-25.0};
	const auto lit = [&seat]
	{
		std::size_t lamps = 0;
		std::size_t on = 0;
		for (const auto [entity, light] : seat.scene.view<Scene::LightComponent>().each())
			if (light.castsShadows)
			{
				++lamps;
				on += light.active;
			}
		CHECK(lamps == 2);
		CHECK((on == 0 || on == lamps));
		for (const auto [entity, mesh] : seat.scene.view<Scene::MeshComponent>().each())
			if (mesh.material.ends_with("ship-cabin-light.material.yaml"))
				CHECK((mesh.emissiveScale.a > 0.0f) == (on > 0));
		return on > 0;
	};
	const auto kept = [&seat] { return seat.shell.settings.GetString("helm.lamps").value_or("none"); };
	entt::entity rocker{entt::null};
	for (const auto [entity, mesh] : seat.scene.view<Scene::MeshComponent>().each())
		if (mesh.model == Manifest::Client::kLampSwitch.model)
			rocker = entity;
	REQUIRE(seat.scene.valid(rocker));
	CHECK(seat.scene.all_of<Jettison::Animation::SkeletonComponent>(rocker));
	CHECK(seat.scene.get<Scene::ClipPlayerComponent>(rocker).problem.empty());
	const auto leans = [&] { return seat.scene.get<Scene::NodePoseComponent>(rocker).rotation.x; };
	CHECK(lit());
	const float on = leans();
	CHECK(on > 0.05f);

	// By key: over it goes, and the lamps follow at its contact, not before.
	seat.shell.input.SetButton(Jettison::Input::Keys::Character('t'), true);
	seat.Frames(1);
	seat.shell.input.SetButton(Jettison::Input::Keys::Character('t'), false);
	CHECK(lit());
	CHECK(kept() == "false");
	seat.Frames(10);
	CHECK_FALSE(lit());
	CHECK(leans() == doctest::Approx(-on));

	// The screens still light what is about them.
	std::size_t others = 0;
	for (const auto [entity, light] : seat.scene.view<Scene::LightComponent>().each())
		others += light.active && !light.castsShadows;
	CHECK(others >= 1);

	seat.Tap(Jettison::Input::Keys::Character('t'));
	CHECK(lit());
	CHECK(kept() == "true");

	// By a click on it, where it is in the frame, with no screen's page turned.
	const Jettison::Render::CameraView camera = Jettison::Render::ActiveCameraView(seat.scene);
	const glm::dvec3 to = glm::conjugate(glm::dquat{camera.orientation}) *
	                      (PlaceOf(seat.scene, rocker) - camera.position);
	const double half = Jettison::Render::TanHalfFov(camera);
	const double aspect = double{Cockpit::kWidth} / Cockpit::kHeight;
	seat.ui.Context().ProcessMouseMove(
	    static_cast<int>((0.5 + (0.5 * to.x / -to.z / half / aspect)) * Cockpit::kWidth),
	    static_cast<int>((0.5 - (0.5 * to.y / -to.z / half)) * Cockpit::kHeight), 0);
	seat.Frames(2);
	const float pointed = seat.scene.get<Scene::MeshComponent>(rocker).emissiveScale.a;
	const std::string page = seat.Kept("left");
	seat.Tap({Jettison::Input::Device::MouseButton, 0});
	CHECK_FALSE(lit());
	CHECK(kept() == "false");
	CHECK(seat.Kept("left") == page);
	seat.ui.Context().ProcessMouseMove(1, 1, 0);
	seat.Tap(Jettison::Input::Keys::Character('t'));
	CHECK(lit());
	CHECK(seat.scene.get<Scene::MeshComponent>(rocker).emissiveScale.a < pointed);

	// From outside they turn as well, unheard: the switch is where it is to be at once.
	REQUIRE(seat.game.Press("change-view"));
	seat.Frames(1);
	seat.shell.input.SetButton(Jettison::Input::Keys::Character('t'), true);
	seat.Frames(1);
	seat.shell.input.SetButton(Jettison::Input::Keys::Character('t'), false);
	CHECK_FALSE(lit());
	CHECK(seat.ui.Problems() == 0);
}


TEST_CASE("The pilot works the landing gear by key, pad and its lever, which goes where the gear does")
{
	Cockpit seat{-25.0};
	const auto thrown = [&seat](std::string_view model)
	{
		entt::entity found{entt::null};
		for (const auto [entity, mesh] : seat.scene.view<Scene::MeshComponent>().each())
			if (mesh.model == model)
				found = entity;
		REQUIRE(seat.scene.valid(found));
		return found;
	};
	const entt::entity lever = thrown(Manifest::Client::kGearLever.model);
	CHECK(seat.scene.all_of<Jettison::Animation::SkeletonComponent>(lever));
	CHECK(seat.scene.get<Scene::ClipPlayerComponent>(lever).problem.empty());
	const auto leans = [&] { return seat.scene.get<Scene::NodePoseComponent>(lever).rotation.x; };
	const auto glows = [&] { return seat.scene.get<Scene::MeshComponent>(lever).emissiveScale.a; };
	const auto gear = [&seat] { return seat.game.Model()->Readout().gear; };

	// Where the ship's model has it, in its clip.
	const entt::entity model = thrown("models/ships/starter-a/starter-a.glb");
	const auto shown = [&]
	{
		const auto *pLayers = seat.scene.try_get<Jettison::Animation::AnimationLayersComponent>(model);
		REQUIRE(pLayers != nullptr);
		REQUIRE(pLayers->layers.size() == 1);
		CHECK(pLayers->layers.front().player.clipName == "gear");
		return pLayers->layers.front().player.time;
	};
	CHECK(gear() == "down");
	CHECK(leans() < -0.1f);
	const float out = shown();
	CHECK(out == doctest::Approx(2.5f));
	const float lit = glows();

	// Docked, it is the docks': the lever stays.
	const auto key = Jettison::Input::Keys::Character('n');
	seat.Tap(key);
	CHECK(gear() == "down");
	CHECK(leans() < -0.1f);

	seat.Undock();
	seat.Tap(key);
	seat.Frames(20);
	CHECK(gear() == "moving");
	CHECK(leans() > 0.1f);
	CHECK(glows() < lit);
	CHECK(shown() < out);
	CHECK(shown() > 0.0f);
	seat.Frames(180);
	CHECK(gear() == "up");
	CHECK(shown() == 0.0f);
	seat.Tap(Jettison::Input::Gamepad::Guide);
	seat.Frames(180);
	CHECK(gear() == "down");
	CHECK(glows() == lit);

	// By a click on it, where it is in the frame.
	const Jettison::Render::CameraView camera = Jettison::Render::ActiveCameraView(seat.scene);
	const glm::dvec3 to =
	    glm::conjugate(glm::dquat{camera.orientation}) * (PlaceOf(seat.scene, lever) - camera.position);
	const double half = Jettison::Render::TanHalfFov(camera);
	const double aspect = double{Cockpit::kWidth} / Cockpit::kHeight;
	seat.ui.Context().ProcessMouseMove(
	    static_cast<int>((0.5 + (0.5 * to.x / -to.z / half / aspect)) * Cockpit::kWidth),
	    static_cast<int>((0.5 - (0.5 * to.y / -to.z / half)) * Cockpit::kHeight), 0);
	seat.Frames(2);
	CHECK(glows() > lit);
	seat.Tap({Jettison::Input::Device::MouseButton, 0});
	CHECK(gear() == "moving");
	CHECK_FALSE(seat.game.Model()->Readout().gearOut);
	CHECK(seat.ui.Problems() == 0);
}


// L124's exit criterion, with the screens' own flight to the clamps (CabinScreensTests.cpp): the pilot
// has the marks, the warnings and the screens, and nothing else over the view.
TEST_CASE("A pilot in the starter's cockpit follows the waypoint by the marks, the windscreen bare")
{
	namespace Pad = Jettison::Input::Gamepad;
	Cockpit seat{-2.5};
	const auto bare = [&seat]
	{
		for (const char *pPanel :
		     {"hud-frame", "hud-stores", "hud-flight", "hud-landing", "hud-alerts", "helm-speed",
		      "helm-berth"})
		{
			CAPTURE(pPanel);
			CHECK(seat.Over(pPanel) == nullptr);
		}
	};
	bare();
	CHECK(seat.Over("hud-nose") != nullptr);
	CHECK(seat.Over("hud-waypoint") == nullptr);
	CHECK(seat.Over("glass-hard") == nullptr);
	CHECK(seat.Over("undock") != nullptr);

	// The engines' heat, by the pad: the centre screen flipped to the thrust page.
	for (int press = 0; press < 3; ++press)
		seat.Tap(Pad::DpadRight);
	CHECK(seat.Kept("centre") == "thrust");
	CHECK(Manifest::Test::Read("thrust", "heat-figure") == "0");

	// Off its berth, the station it flies by is the waypoint, at the edge or in sight, and never over
	// the dash. Its place in the frame, and how far off it says it is.
	seat.Undock();
	const auto mark = [&seat](const char *pId)
	{
		const Rml::Element *pElement = seat.Over(pId);
		REQUIRE(pElement != nullptr);
		const Rml::Element *pMark = pElement;
		while (!pMark->IsClassSet("mark"))
			pMark = pMark->GetParentNode();
		const Rml::Vector2f at =
		    const_cast<Rml::Element *>(pMark)->GetAbsoluteOffset(Rml::BoxArea::Border) +
		    const_cast<Rml::Element *>(pMark)->GetBox().GetSize(Rml::BoxArea::Border) / 2.0f;
		return glm::dvec2{at.x, at.y};
	};
	const auto distance = [&seat]
	{
		const Rml::Element *pText = seat.Over("hud-waypoint-distance");
		REQUIRE(pText != nullptr);
		return std::strtod(
		    seat.ui.ElementText(seat.game.Document(ClientGame::kHud), "hud-waypoint-distance").c_str(),
		    nullptr);
	};
	for (int step = 0; step < 600 && seat.Over("hud-waypoint-distance") == nullptr; ++step)
		seat.Frames(1);
	const double from = distance();
	CHECK(from > 100.0);
	bare();

	// Turned to it by where its mark is, or its arrow's way, till the nose is on it.
	bool ahead = false;
	for (int step = 0; step < 60 * 60 && !ahead; ++step)
	{
		const bool seen = seat.Over("hud-waypoint") != nullptr;
		const glm::dvec2 nose = mark("hud-nose");
		const glm::dvec2 off = mark(seen ? "hud-waypoint" : "hud-waypoint-edge") - nose;
		CHECK(off.y + nose.y < 0.62 * Cockpit::kHeight);
		constexpr double kFullTurn = 500.0;
		const glm::dvec2 turn = glm::clamp(off / kFullTurn, -1.0, 1.0);
		seat.shell.input.SetAxis(Pad::RightX, static_cast<float>(turn.x));
		seat.shell.input.SetAxis(Pad::LeftY, static_cast<float>(-turn.y));
		seat.Frames(1);
		ahead = seen && glm::length(off) < 60.0;
	}
	seat.shell.input.SetAxis(Pad::RightX, 0.0f);
	seat.shell.input.SetAxis(Pad::LeftY, 0.0f);
	REQUIRE(ahead);

	// And flown to: the distance beside the mark goes down, the drift's mark comes, the engines warm.
	seat.Tap(Pad::DpadUp);
	for (int step = 0; step < 60 * 30 && distance() > from - 40.0; ++step)
		seat.Frames(1);
	CHECK(distance() <= from - 40.0);
	CHECK(seat.Over("hud-drift") != nullptr);
	CHECK(Manifest::Test::Figure("thrust", "throttle-figure") == 25.0);
	bare();

	// A contact too hard is said on the glass, as a line, and on every screen whatever page it is on.
	const entt::entity ship = seat.game.Model()->ShipEntity();
	seat.world.Registry().emplace_or_replace<Manifest::World::HardContact>(
	    ship, seat.world.Clock().Step(), 6.0, 16'000);
	seat.Frames(1);
	CHECK(seat.Over("glass-contact") != nullptr);
	for (int screen = 0; screen < 3; ++screen)
		CHECK(Manifest::Test::Seen("edge", "warning", screen) != nullptr);
	bare();

	// The game's own controls stay in the frame's corner, clear of the right screen, in every language.
	constexpr float kRightScreenEnds = 1540.0f;
	for (const char *pLanguage : {"fr", "de", "ja", "en"})
	{
		CAPTURE(pLanguage);
		seat.ui.SetLanguage(pLanguage);
		seat.Frames(2);
		Rml::Element *pHelm = seat.Over("helm");
		REQUIRE(pHelm != nullptr);
		Rml::ElementList buttons;
		pHelm->GetElementsByTagName(buttons, "button");
		CHECK_FALSE(buttons.empty());
		for (Rml::Element *pButton : buttons)
		{
			if (!pButton->IsVisible(true))
				continue;
			const Rml::Vector2f at = pButton->GetAbsoluteOffset(Rml::BoxArea::Border);
			const Rml::Vector2f end = at + pButton->GetBox().GetSize(Rml::BoxArea::Border);
			CHECK(at.x > kRightScreenEnds);
			CHECK(end.x <= Cockpit::kWidth);
			CHECK(end.y <= Cockpit::kHeight);
		}
	}

	// The HUD's key takes the marks away, and no panel comes in their place.
	seat.Tap(Jettison::Input::Keys::Character('h'));
	CHECK(seat.Over("hud-nose") == nullptr);
	CHECK(seat.Over("hud-waypoint-distance") == nullptr);
	bare();
	CHECK(seat.ui.Problems() == 0);
}


TEST_CASE("The client hears the ship flown from the camera, and each bus's volume is the player's")
{
	Cockpit seat{0.0};
	Jettison::Ecs::Scheduler frame;
	for (const char *pShells : {"sim.sync", "camera.sequence", "audio.update"})
		frame.Register(
		    {pShells,
		     std::string_view{pShells} == "sim.sync" ? Jettison::Ecs::TickPhase::Sync
		                                             : Jettison::Ecs::TickPhase::Presentation,
		     Jettison::Ecs::Access::Of<>(),
		     {},
		     [](entt::registry &, double) {}});
	seat.game.RegisterFrame(frame, seat.shell);
	frame.Run(Jettison::Ecs::TickPhase::Presentation, seat.scene, 0.1);
	const auto view =
	    seat.scene
	        .view<const Jettison::Audio::DrivenSoundComponent, const Scene::WorldTransformComponent>();
	std::size_t heard = 0;
	for (const auto [entity, sound, at] : view.each())
	{
		++heard;
		CHECK(PlaceOf(seat.scene, entity) == Jettison::Render::ActiveCameraView(seat.scene).position);
		CHECK(sound.drive == (sound.sound == "cabin-hum" ? 1.0f : 0.0f));
	}
	CHECK(heard == 5);

	seat.game.Show(ClientGame::kControls);
	seat.Frames(1);
	for (const Jettison::Audio::Bus bus : Jettison::Audio::kBuses)
	{
		const std::string name{Jettison::Audio::BusName(bus)};
		CAPTURE(name);
		REQUIRE(seat.Over("volume-" + name) != nullptr);
		CHECK(seat.Over("volume-" + name)->GetInnerRML() == "100%");
		REQUIRE(seat.game.Press("volume-" + name + "-less"));
		REQUIRE(seat.game.Press("volume-" + name + "-less"));
		seat.Frames(1);
		CHECK(seat.shell.audio.BusVolume(bus) == 0.8f);
		CHECK(seat.shell.settings.GetNumber("audio." + name) == 0.8);
		CHECK(seat.Over("volume-" + name)->GetInnerRML() == "80%");
	}
	REQUIRE(seat.game.Press("volume-effects-more"));
	REQUIRE(seat.game.Press("volume-effects-more"));
	REQUIRE(seat.game.Press("volume-effects-more"));
	CHECK(seat.shell.audio.BusVolume(Jettison::Audio::Bus::Effects) == 1.0f);

	// The ship left, its sounds are.
	seat.game.Model()->Helm(false);
	seat.Frames(2);
	for (int each = 0; each < 3; ++each)
		frame.Run(Jettison::Ecs::TickPhase::Presentation, seat.scene, 0.1);
	CHECK(view.begin() == view.end());
}
