#include "ClientGame.h"
#include "TestShell.h"
#include "VideoPanel.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <doctest/doctest.h>

#include <jettison/app/DisplaySettings.h>
#include <jettison/app/Fonts.h>
#include <jettison/core/Config.h>
#include <jettison/host/Session.h>
#include <jettison/input/Actions.h>
#include <jettison/input/InputCode.h>
#include <jettison/input/ShellActions.h>
#include <jettison/ui/UiSystem.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/client/ClientModel.h>
#include <manifest/host/Start.h>

namespace App = Jettison::App;
using Manifest::Client::ClientGame;
using Manifest::Client::kTrialTime;
using Manifest::Client::VideoPanel;

namespace
{
enum class Gpu
{
	Rays,
	NoRays,
	Processor
};

// A shell with the engine's display settings as its docs have them, over a device of that kind: a part
// of ray tracing is on by default but on a processor, and each is off with what it is drawn on.
class VideoShell final : public Manifest::Test::TestShell
{
  public:
	VideoShell(Jettison::Sim::SimWorld &shown, Gpu on) : TestShell{shown}, gpu{on}
	{
	}


	std::string Value(std::string_view key) const
	{
		if (const auto found = chosen.find(key); found != chosen.end())
			return found->second;
		if (key == App::kVsyncKey)
			return "mailbox";
		if (key == App::kFullscreenKey || key == App::kCinematicHairKey || key == App::kSoftShadowsKey)
			return "false";
		if (key == App::kTextureBudgetKey)
			return "2048";
		const bool part = key != App::kRayTracingKey;
		return gpu == Gpu::NoRays || (part && gpu == Gpu::Processor) || !Under(key) ? "false" : "true";
	}


	// Whether what the setting is drawn on is on.
	bool Under(std::string_view key) const
	{
		if (key == App::kRayTracingKey)
			return true;
		const bool onShadows = key == App::kRayReflectionsKey || key == App::kSoftShadowsKey;
		return Value(onShadows ? App::kRayShadowsKey : App::kRayTracingKey) == "true";
	}


	std::vector<App::DisplaySetting> DisplaySettings() const override
	{
		using Choices = std::vector<App::DisplayChoice>;
		std::vector<App::DisplaySetting> listed;
		const auto add = [&](std::string_view key, std::string name, Choices choices)
		{
			App::DisplaySetting &setting = listed.emplace_back();
			setting.key = key;
			setting.name = std::move(name);
			setting.value = setting.current = Value(key);
			setting.choices = std::move(choices);
			for (const App::DisplayChoice &choice : setting.choices)
				if (choice.value == setting.value && !choice.why.empty())
				{
					setting.current = "false";
					setting.why = choice.why;
				}
		};
		add(App::kFullscreenKey, "display.setting.fullscreen",
		    {{"true", "display.value.on", {}, {}}, {"false", "display.value.off", {}, {}}});
		add(App::kVsyncKey, "display.setting.vsync",
		    {{"on", "display.value.vsync_on", {}, {}},
		     {"mailbox", "display.value.vsync_mailbox", {}, {}},
		     {"off", "display.value.vsync_off", {}, {}}});
		for (const auto &[key, name] : std::array{
		         std::pair{App::kRayTracingKey, "display.setting.ray_tracing"},
		         std::pair{App::kRayShadowsKey, "display.setting.ray_shadows"},
		         std::pair{App::kRayOcclusionKey, "display.setting.ray_occlusion"},
		         std::pair{App::kRayReflectionsKey, "display.setting.ray_reflections"},
		         std::pair{App::kSoftShadowsKey, "display.setting.soft_shadows"}})
		{
			const bool cpu = gpu == Gpu::Processor && key != App::kRayTracingKey;
			const std::string_view why = gpu == Gpu::NoRays ? App::kWhyDevice
			                             : cpu              ? App::kWhyCpu
			                             : Under(key)       ? std::string_view{}
			                             : key == App::kRayReflectionsKey || key == App::kSoftShadowsKey
			                                 ? App::kWhyRayShadows
			                                 : App::kWhyRayTracing;
			add(key, name,
			    {{"true", "display.value.on", std::string{why}, {}},
			     {"false", "display.value.off", {}, {}}});
		}
		// Soft shadows, turned on in a run made without them, wait for the next.
		App::DisplaySetting &soft = listed.back();
		soft.restart = true;
		if (soft.value == "true" && soft.why.empty())
		{
			soft.current = "false";
			soft.why = App::kWhyRestart;
		}
		add(App::kCinematicHairKey, "display.setting.cinematic_hair",
		    {{"true", "display.value.on", {}, {}}, {"false", "display.value.off", {}, {}}});
		add(App::kTextureBudgetKey, "display.setting.texture_budget",
		    {{"1024", "display.value.mebibytes", {}, {}},
		     {"2048", "display.value.mebibytes", {}, {}},
		     {"8192", "display.value.mebibytes", std::string{App::kWhyMemory}, {}}});
		return listed;
	}


	// Kept as the shell keeps it, in the settings' file, whoever sets it.
	void SetDisplaySetting(std::string_view key, std::string_view value) override
	{
		for (const App::DisplaySetting &setting : DisplaySettings())
			for (const App::DisplayChoice &choice : setting.choices)
				if (setting.key == key && choice.value == value && choice.why.empty())
				{
					chosen.insert_or_assign(std::string{key}, std::string{value});
					settings.Set(key, std::string{value});
					return;
				}
		throw std::invalid_argument{"this run cannot have it"};
	}


	void SetGameContext(std::string_view name) override
	{
		if (!context.empty())
			input.PopContext();
		context = name;
		if (!context.empty())
			input.PushContext(context);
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


	// In the file as the run started.
	void SetKept(std::string_view key, std::string_view value)
	{
		chosen.insert_or_assign(std::string{key}, std::string{value});
		settings.Set(key, std::string{value});
	}


	std::string Kept(std::string_view key) const
	{
		return settings.GetString(key).value_or("none");
	}

	Gpu gpu;
	std::map<std::string, std::string, std::less<>> chosen;
	Jettison::Input::InputSystem input;
	Jettison::Core::Config settings;
	std::string context;
	int saves{0};
};


// The client on that shell, no company founded.
struct Client
{
	explicit Client(Gpu gpu) : shell{session->World(), gpu}
	{
		files.AddMount({"engine", MANIFEST_ENGINE_ASSETS});
		files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
		(void)App::LoadShellFonts(ui);
		Jettison::Input::DefineShellActions(shell.input);
		shell.input.PushContext("shell");
		game.Register(shell);
		ui.SetLanguage("en");
		game.OpenUi(ui, shell);
		Frame();
	}


	void Frame()
	{
		shell.input.Poll();
		game.PollInput(shell.input, shell);
		session->World().Step();
		game.UpdateUi(shell);
		ui.Update(0.0);
	}


	bool Press(std::string_view element)
	{
		const bool pressed = game.Press(element);
		Frame();
		Frame();
		return pressed;
	}


	void Tap(const Jettison::Input::InputCode &code)
	{
		shell.input.SetButton(code, true);
		Frame();
		shell.input.SetButton(code, false);
		Frame();
		Frame();
	}


	void Key(Rml::Input::KeyIdentifier key)
	{
		(void)ui.Context().ProcessKeyDown(key, 0);
		(void)ui.Context().ProcessKeyUp(key, 0);
		Frame();
		Frame();
	}


	std::string Text(std::string_view element) const
	{
		return ui.ElementText(game.Document(ClientGame::kVideo), element);
	}


	Rml::Element *Element(const std::string &id)
	{
		Rml::Element *pElement = ui.Context().GetRootElement()->GetElementById(id);
		return pElement != nullptr && pElement->IsVisible(true) ? pElement : nullptr;
	}


	bool Has(const std::string &id, const char *pClass)
	{
		const Rml::Element *pElement = Element(id);
		REQUIRE(pElement != nullptr);
		return pElement->IsClassSet(pClass);
	}


	std::string Focus()
	{
		const Rml::Element *pFocus = ui.Context().GetFocusElement();
		return pFocus != nullptr ? pFocus->GetId() : std::string{};
	}

	std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	VideoShell shell;
	Jettison::Vfs::FileSystem files;
	Jettison::Ui::UiSystem ui{files, 1920, 1080};
	ClientGame game{session->GetGame()};
};
} // namespace


TEST_CASE("The video screen opens with no company and over any window, and sets what the shell lists")
{
	Client client{Gpu::Rays};
	REQUIRE(client.Press("nav-video"));
	CHECK(client.game.Shown() == ClientGame::kVideo);

	// Beside the settings, in every language, what each gives; and why this run cannot have a choice.
	for (const std::string_view language : {"fr", "de", "ja", "en"})
	{
		CAPTURE(language);
		client.ui.SetLanguage(language);
		client.Frame();
		client.Frame();
		for (const App::DisplaySetting &setting : client.shell.DisplaySettings())
			if (setting.key != App::kCinematicHairKey)
				CHECK(
				    client.ui.Strings()
				        .Find("manifest.video.about." + setting.key.substr(setting.key.rfind('.') + 1))
				        .has_value());
	}
	CHECK(client.Text("video-textureBudget-note") == "8192 MiB: it is more than the graphics card has");
	CHECK(client.Has("video-textureBudget-8192", "disabled"));
	(void)client.Press("video-textureBudget-8192");
	CHECK(client.shell.Kept(App::kTextureBudgetKey) == "none");

	// By the mouse, and one refused as the others stand says so.
	CHECK(client.Has("video-high", "chosen"));
	REQUIRE(client.Press("video-rayShadows-false"));
	CHECK(client.shell.Kept(App::kRayShadowsKey) == "false");
	CHECK(client.Has("video-rayShadows-false", "chosen"));
	CHECK(client.Text("video-rayReflections-note") == "On: it needs ray-traced shadows on");
	CHECK(client.Element("video-custom") != nullptr);

	// Closed, the start screen is back; over the fleet screen, the screen under both.
	REQUIRE(client.Press("video-close"));
	CHECK(client.game.Shown() == ClientGame::kStart);
	REQUIRE(client.Press("provision"));
	client.game.Show(ClientGame::kMarket);
	client.game.TurnWindow(ClientGame::kFleet);
	client.Frame();
	REQUIRE(client.Press("fleet-video"));
	CHECK(client.game.Shown() == ClientGame::kVideo);
	CHECK(client.game.Back(client.shell));
	CHECK(client.game.Shown() == ClientGame::kMarket);
	CHECK(client.ui.Problems() == 0);
}


TEST_CASE("The video screen is worked by the keyboard and by a gamepad")
{
	Client client{Gpu::Rays};
	client.game.TurnWindow(ClientGame::kVideo);
	client.Frame();
	client.Frame();
	CHECK(client.shell.context == VideoPanel::kContext);
	CHECK(client.Focus() == "video-fullscreen-false");

	// A change to how frames reach the monitor asks to be kept, with the keys on the answer.
	client.Key(Rml::Input::KI_DOWN);
	client.Key(Rml::Input::KI_RIGHT);
	REQUIRE(client.Focus().starts_with("video-vsync-"));
	REQUIRE(client.Element("video-vsync-off")->Focus());
	client.Key(Rml::Input::KI_RETURN);
	CHECK(client.shell.Value(App::kVsyncKey) == "off");
	CHECK(client.shell.Kept(App::kVsyncKey) == "none");
	CHECK(client.Focus() == "video-keep");
	client.Key(Rml::Input::KI_RETURN);
	CHECK(client.shell.Kept(App::kVsyncKey) == "off");
	CHECK(client.Element("video-keep") == nullptr);
	CHECK(client.Focus() == "video-vsync-off");

	namespace Pad = Jettison::Input::Gamepad;
	client.Tap(Pad::DpadLeft);
	CHECK(client.Focus() == "video-vsync-mailbox");
	client.Tap(Pad::A);
	CHECK(client.shell.Value(App::kVsyncKey) == "mailbox");
	CHECK(client.Focus() == "video-keep");
	client.Tap(Pad::DpadRight);
	CHECK(client.Focus() == "video-back");
	client.Tap(Pad::A);
	CHECK(client.shell.Value(App::kVsyncKey) == "off");
	CHECK(client.shell.Kept(App::kVsyncKey) == "off");

	// Closed with a change still on trial, it is put back.
	REQUIRE(client.Press("video-fullscreen-true"));
	CHECK(client.shell.Value(App::kFullscreenKey) == "true");
	client.Tap(Pad::B);
	CHECK(client.game.Shown() == ClientGame::kStart);
	CHECK(client.shell.Value(App::kFullscreenKey) == "false");
	CHECK(client.shell.Kept(App::kFullscreenKey) == "none");
	CHECK(client.ui.Problems() == 0);
}


TEST_CASE("A change on trial goes back by itself, and the player's file never has it before it is kept")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	VideoShell shell{session->World(), Gpu::Rays};
	Jettison::Vfs::FileSystem files;
	files.AddMount({"engine", MANIFEST_ENGINE_ASSETS});
	files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
	Manifest::Client::RegisterTypes();
	Jettison::Ui::UiSystem ui{files, 1920, 1080};
	(void)App::LoadShellFonts(ui);
	ui.SetLanguage("en");
	Jettison::Ui::DataModel &data = ui.CreateDataModel("manifest");
	for (const char *pEvent : {"turnVideo", "setVideo", "setVideoPreset", "keepVideo", "putVideoBack"})
		data.BindEvent(pEvent, [](const Rml::VariantList &) {});
	VideoPanel panel;
	panel.Bind(data, [&shell] { shell.SaveSettings(); });
	const Jettison::Ui::DocumentHandle document = ui.LoadDocument("ui/manifest/video.rml");
	ui.Show(document);
	const VideoPanel::Clock::time_point start{};
	const auto present = [&](std::chrono::milliseconds at)
	{
		panel.Present(shell, ui.Strings(), ui.Context().GetDocument(0), false, start + at);
		ui.Update(0.0);
	};
	present({});
	shell.settings.Set(App::kVsyncKey, "on");
	shell.chosen.insert_or_assign(std::string{App::kVsyncKey}, "on");
	panel.Set(shell, App::kVsyncKey, "off", start);
	CHECK(shell.Value(App::kVsyncKey) == "off");
	CHECK(shell.Kept(App::kVsyncKey) == "on");
	CHECK(shell.saves == 1);
	present(kTrialTime - std::chrono::milliseconds{1500});
	CHECK(
	    ui.ElementText(document, "video-trial-text") ==
	    "Vertical sync: Off. Can you see this well? It goes back by itself in 2 s.");
	present(kTrialTime);
	CHECK(shell.Value(App::kVsyncKey) == "on");
	CHECK(shell.Kept(App::kVsyncKey) == "on");

	// Another put on trial keeps the one before it; pressed back to what it was, it ends.
	panel.Set(shell, App::kVsyncKey, "off", start);
	panel.Set(shell, App::kFullscreenKey, "true", start);
	CHECK(shell.Kept(App::kVsyncKey) == "off");
	CHECK(shell.Kept(App::kFullscreenKey) == "none");
	panel.Set(shell, App::kFullscreenKey, "false", start);
	CHECK(shell.Value(App::kFullscreenKey) == "false");
	present(kTrialTime * 2);
	CHECK(shell.Kept(App::kFullscreenKey) == "none");
	CHECK(shell.Kept(App::kVsyncKey) == "off");
}


TEST_CASE("Soft shadows are under ray-traced shadows, and wait for the next start")
{
	Client client{Gpu::Rays};
	client.game.TurnWindow(ClientGame::kVideo);
	client.Frame();
	client.Frame();
	CHECK(client.Has("video-softShadows-false", "chosen"));
	CHECK(client.Element("video-pending") == nullptr);

	// The row under ray-traced shadows', though the engine lists it after the reflections.
	REQUIRE(client.Element("video-rayShadows-true")->Focus());
	client.Key(Rml::Input::KI_DOWN);
	REQUIRE(client.Focus().starts_with("video-softShadows-"));
	REQUIRE(client.Element("video-softShadows-true")->Focus());
	client.Key(Rml::Input::KI_RETURN);
	CHECK(client.shell.Kept(App::kSoftShadowsKey) == "true");
	CHECK(client.Has("video-softShadows-true", "chosen"));
	CHECK(client.Text("video-softShadows-note") == "Now Off: it takes a restart");
	CHECK(client.Element("video-pending") != nullptr);
	CHECK(client.Element("video-custom") != nullptr);

	// No picture is at stake before then, so nothing is on trial.
	CHECK(client.Element("video-keep") == nullptr);
	client.Tap(Jettison::Input::Gamepad::DpadRight);
	CHECK(client.Focus() == "video-softShadows-false");
	client.Tap(Jettison::Input::Gamepad::A);
	CHECK(client.shell.Kept(App::kSoftShadowsKey) == "false");
	CHECK(client.Element("video-pending") == nullptr);

	// No preset has them on.
	REQUIRE(client.Press("video-softShadows-true"));
	REQUIRE(client.Press("video-high"));
	CHECK(client.shell.Kept(App::kSoftShadowsKey) == "false");
	CHECK(client.Has("video-high", "chosen"));

	// Hair at its best is the engine's to list and not yet the game's to offer.
	CHECK(client.Element("video-cinematicHair-true") == nullptr);
	CHECK(client.ui.Problems() == 0);
}


TEST_CASE("A processor is offered no ray tracing, and is told why")
{
	Client processor{Gpu::Processor};
	processor.game.TurnWindow(ClientGame::kVideo);
	processor.Frame();
	processor.Frame();
	for (const std::string name :
	     {"rayTracing", "rayShadows", "softShadows", "rayOcclusion", "rayReflections"})
	{
		CAPTURE(name);
		CHECK(processor.Has("video-" + name + "-false", "chosen"));
		CHECK(processor.Has("video-" + name + "-true", "disabled"));
		(void)processor.Press("video-" + name + "-true");
	}
	CHECK(
	    processor.Text("video-rayTracing-note") ==
	    "On: this computer draws without a graphics card, far too slowly for rays");
	CHECK(processor.Element("video-rayShadows-note") == nullptr);
	CHECK(processor.shell.chosen.empty());

	// A file from a graphics card is shown as what this run has, and keeps its own for that card.
	processor.shell.SetKept(App::kRayShadowsKey, "true");
	processor.Frame();
	processor.Frame();
	CHECK(processor.Has("video-rayShadows-false", "chosen"));
	CHECK(processor.Has("video-rayShadows-true", "disabled"));
	CHECK(processor.shell.Kept(App::kRayShadowsKey) == "true");
	CHECK(processor.ui.Problems() == 0);
}


TEST_CASE("A preset sets ray tracing and memory")
{
	Client client{Gpu::Rays};
	client.game.TurnWindow(ClientGame::kVideo);
	client.Frame();
	client.Frame();
	CHECK(client.Has("video-high", "chosen"));
	REQUIRE(client.Press("video-low"));
	CHECK(client.Has("video-low", "chosen"));
	CHECK(client.shell.Value(App::kRayTracingKey) == "false");
	CHECK(client.shell.Value(App::kTextureBudgetKey) == "1024");
	REQUIRE(client.Press("video-medium"));
	CHECK(client.Has("video-medium", "chosen"));
	CHECK(client.shell.Value(App::kRayOcclusionKey) == "true");
	CHECK(client.shell.Value(App::kRayReflectionsKey) == "false");
	REQUIRE(client.Press("video-high"));
	CHECK(client.Has("video-high", "chosen"));
	CHECK(client.shell.Value(App::kRayReflectionsKey) == "true");
	CHECK(client.Element("video-custom") == nullptr);
}


TEST_CASE("Presets this machine draws alike are shown as one")
{
	for (const Gpu gpu : {Gpu::NoRays, Gpu::Processor})
	{
		Client other{gpu};
		other.game.TurnWindow(ClientGame::kVideo);
		other.Frame();
		other.Frame();
		CHECK(other.Element("video-medium") == nullptr);
		CHECK(other.Has("video-high", "chosen"));
		REQUIRE(other.Press("video-low"));
		CHECK(other.Has("video-low", "chosen"));
		CHECK(other.shell.Kept(App::kRayTracingKey) == "none");
	}
}
