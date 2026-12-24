#include "CabinButtons.h"
#include "ClientGame.h"
#include "HelmView.h"
#include "TestShell.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <RmlUi/Core/Context.h>
#include <doctest/doctest.h>
#include <entt/entt.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/trigonometric.hpp>

#include <jettison/animation/Components.h>
#include <jettison/app/Fonts.h>
#include <jettison/audio/EventSounds.h>
#include <jettison/core/Config.h>
#include <jettison/dock/Docks.h>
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

	entt::entity camera;
	Jettison::Input::InputSystem input;
	Jettison::Core::Config settings;
	int saves{0};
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
	CHECK(sounds.Sounds() == 2);
	for (const char *pSound : {"audio/cabin-button-down.wav", "audio/cabin-button-up.wav"})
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
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Sim::SimWorld &world = session->World();
	ClientShell shell{world};
	Jettison::Vfs::FileSystem files;
	files.AddMount({"engine", MANIFEST_ENGINE_ASSETS});
	files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
	constexpr int kWidth = 1920;
	constexpr int kHeight = 1080;
	Jettison::Ui::UiSystem ui{files, kWidth, kHeight};
	(void)Jettison::App::LoadShellFonts(ui);
	Jettison::Input::DefineShellActions(shell.input);
	shell.input.PushContext("shell");
	ClientGame game{session->GetGame()};
	game.Register(shell);
	ui.SetLanguage("en");
	game.OpenUi(ui, shell);
	entt::registry &scene = shell.scene.Registry();
	const auto frame = [&]
	{
		shell.input.Poll();
		game.PollInput(shell.input, shell);
		world.Step();
		(void)shell.Frame(kFrame);

		// The pilot's eye goes with the ship, in the seat, looking down at the dash.
		for (const auto [cabin, screens, at] :
		     scene.view<Scene::ScreensComponent, Scene::WorldTransformComponent>().each())
			scene.emplace_or_replace<Scene::CameraPoseComponent>(
			    shell.camera, EyeIn(scene, cabin),
			    glm::normalize(glm::quat_cast(glm::dmat3{at.matrix})) *
			        glm::angleAxis(glm::radians(-25.0), glm::dvec3{1.0, 0.0, 0.0}));
		game.UpdateUi(shell);
		ui.Update(0.0);
	};
	const auto frames = [&](int count)
	{
		for (int each = 0; each < count; ++each)
			frame();
	};
	const auto kept = [&](std::string_view place)
	{ return shell.settings.GetString(std::format("helm.screens.{}", place)).value_or("none"); };
	frame();
	REQUIRE(game.Press("provision"));
	frame();
	game.Show(ClientGame::kTravel);
	ui.Update(0.0);
	REQUIRE(game.Press("take-helm"));
	frame();
	REQUIRE(game.Press("change-view"));
	frames(3);
	shell.input.PushContext(Manifest::Client::PilotInput::kContext);
	frame();

	// By the key: the button of the next page is pressed, and the screen turns once it is down.
	shell.input.SetButton(Character('1'), true);
	frame();
	CHECK(kept("left") == "none");
	shell.input.SetButton(Character('1'), false);
	frames(10);
	CHECK(kept("left") == "docking");

	// Two quick presses are two pages on.
	for (int press = 0; press < 2; ++press)
	{
		shell.input.SetButton(Character('1'), true);
		frame();
		shell.input.SetButton(Character('1'), false);
		frame();
	}
	frames(10);
	CHECK(kept("left") == "stores");

	// Off its berth with the throttle held at a quarter, as a pilot has it who reaches for a button.
	REQUIRE(game.Press("undock"));
	const auto held = [&]
	{ return world.Registry().all_of<Jettison::Dock::Docking>(game.Model()->ShipEntity()); };
	for (int step = 0; step < 600 && held(); ++step)
		frame();
	REQUIRE_FALSE(held());
	shell.input.SetButton(Jettison::Input::Gamepad::DpadUp, true);
	frame();
	shell.input.SetButton(Jettison::Input::Gamepad::DpadUp, false);
	frame();
	const auto throttle = [&]
	{ return ui.ElementText(game.Document(ClientGame::kHelm), "helm-throttle"); };
	REQUIRE(throttle() == "25");

	// Where a button is in the frame.
	entt::entity cabin = entt::null;
	for (const auto [entity, screens] : scene.view<Scene::ScreensComponent>().each())
		cabin = entity;
	REQUIRE(scene.valid(cabin));
	Jettison::Vfs::FileSystem looks;
	looks.AddMount({"base", MANIFEST_MOD_DIRECTORY});
	const auto look = Manifest::Client::ReadShipLook(looks, kHull);
	const auto button = std::ranges::find_if(
	    look.buttons, [](const auto &each)
	    { return each.screen == CabinPlace::Right && each.page == CabinPage::Thrust; });
	REQUIRE(button != look.buttons.end());
	const auto point = [&]
	{
		const Jettison::Render::CameraView camera = Jettison::Render::ActiveCameraView(scene);
		const glm::dvec3 at = glm::conjugate(glm::dquat{camera.orientation}) *
		                      (glm::dvec3{
		                           scene.get<Scene::WorldTransformComponent>(cabin).matrix *
		                           glm::dvec4{button->at * kLength, 1.0}} -
		                       camera.position);
		const double half = Jettison::Render::TanHalfFov(camera);
		const double aspect = double{kWidth} / kHeight;
		ui.Context().ProcessMouseMove(
		    static_cast<int>((0.5 + (0.5 * at.x / -at.z / half / aspect)) * kWidth),
		    static_cast<int>((0.5 - (0.5 * at.y / -at.z / half)) * kHeight), 0);
	};

	point();
	frames(2);
	const auto lit = [&]
	{
		int count = 0;
		for (const auto [entity, press, mesh] :
		     scene.view<Scene::ClipPlayerComponent, Scene::MeshComponent>().each())
			count += mesh.emissiveScale.a > 0.39f && mesh.emissiveScale.a < 0.41f;
		return count;
	};
	CHECK(lit() == 1);
	CHECK(kept("right") == "auto");
	const Jettison::Input::InputCode click{Jettison::Input::Device::MouseButton, 0};
	shell.input.SetButton(click, true);
	frame();
	shell.input.SetButton(click, false);
	frames(10);
	CHECK(kept("right") == "thrust");
	CHECK(kept("left") == "stores");
	CHECK(shell.saves > 0);
	CHECK(throttle() == "25");
	CHECK(game.Model()->Readout().assist);
	CHECK(game.Model()->AtHelm());

	// Pressed again it is back on automatic.
	shell.input.SetButton(click, true);
	frame();
	shell.input.SetButton(click, false);
	frames(10);
	CHECK(kept("right") == "auto");
	CHECK(ui.Problems() == 0);
}
