#pragma once

#include <chrono>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/app/Game.h>
#include <jettison/host/Session.h>
#include <jettison/host/WorldContent.h>
#include <jettison/math/Bounds.h>
#include <jettison/ui/UiSystem.h>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <jettison/physics/Flight.h>

#include <manifest/client/Bindings.h>
#include <manifest/client/ClientModel.h>
#include <manifest/client/HelmSettings.h>
#include <manifest/client/HudMarks.h>
#include <manifest/client/PilotInput.h>
#include <manifest/client/ServerPicker.h>

#include "CabinScreens.h"
#include "FleetPanel.h"
#include "GalaxyPanel.h"
#include "HelmView.h"
#include "ShipSounds.h"
#include "VideoPanel.h"

namespace Manifest::Client
{
// The graphical client's presentation composed into Jettison's shell (docs/client.md): its screens,
// RmlUi documents under ui/manifest/ over the model's Screen, the data model "manifest", and the
// world fast-forwarded a budget a frame while a journey is under way; or, connected, a server's world
// shown and played, the shell holding no world of the game's.
class ClientGame final : public Jettison::App::Game
{
  public:
	// The screens, by the document each is in: ui/manifest/<name>.rml. The flight panel is shown
	// beside them while a journey is under way, and the helm's panel while the player holds a helm,
	// with the HUD over the view behind them while it is on.
	static constexpr std::string_view kStart = "start";
	static constexpr std::string_view kCompany = "company";
	static constexpr std::string_view kMarket = "market";
	static constexpr std::string_view kTravel = "travel";
	static constexpr std::string_view kService = "service";
	static constexpr std::string_view kAutopilot = "autopilot";
	static constexpr std::string_view kRegions = "regions";
	static constexpr std::string_view kStations = "stations";
	static constexpr std::string_view kPorts = "ports";
	static constexpr std::string_view kFrontier = "frontier";
	static constexpr std::string_view kExpeditions = "expeditions";
	static constexpr std::string_view kAdmin = "admin";
	static constexpr std::string_view kFlight = "flight";
	static constexpr std::string_view kHelm = "helm";
	static constexpr std::string_view kHud = "hud";
	static constexpr std::string_view kServers = "servers";
	static constexpr std::string_view kControls = "controls";
	static constexpr std::string_view kFreight = "freight";

	// The windows, which give way to the screen they were opened over (TurnWindow): the galaxy panel
	// and the fleet screen, each over the frame's whole width, which its own key opens and closes too;
	// and the video settings.
	static constexpr std::string_view kGalaxy = "galaxy";
	static constexpr std::string_view kFleet = "fleet";
	static constexpr std::string_view kVideo = "video";

	// The skill trees' window, apart from the screens: over them while it is shown (TurnTrees).
	static constexpr std::string_view kTrees = "trees";

	// The world is Manifest's (Host::MakeGame), which the shell's session holds and starts. With the
	// server picker the client starts on it (kServers), where the player plays that world or connects
	// to a server they saved, the world then left unplayed (D-128).
	explicit ClientGame(Jettison::Host::Game &world, std::optional<ServerPicker> picker = std::nullopt);

	// Over a server's connection, which outlives the game, and how to make another to the same
	// server when it is lost.
	ClientGame(Remote::Client &remote, ClientModel::Dial dial);

	// Manifest's, so the player's bindings, settings and saves are beside its own files
	// (Host::PlayerServers) and not the engine's.
	std::string_view UserDirectoryName() const override;

	// The client's types, before the shell closes the reflection tables to new ones.
	void Register(Jettison::App::Shell &shell) override;

	void OpenUi(Jettison::Ui::UiSystem &ui, Jettison::App::Shell &shell) override;

	// The model made once the world has started, the journey fast-forwarded, and the screens made
	// again from the snapshot.
	void UpdateUi(Jettison::App::Shell &shell) override;

	// The client's section in the shell's saves (kSaveSection) and its player as a detail; a save with
	// no section, not the client's, is refused, and what a load read is applied once it has loaded.
	// Connected, both are refused: the world is the server's, which saves it.
	void WriteSave(Jettison::Sim::SaveGame &save, Jettison::App::Shell &shell) override;

	void ReadSave(const Jettison::Sim::SaveGame &save, Jettison::App::Shell &shell) override;

	void Loaded(Jettison::App::Shell &shell) override;

	// The render test's stages: the piloting stages take the helm, undock, fly the ship up from its pad
	// and land it again (provisioning the player first, if need be); the game UI stage, the start
	// screen provisions the player if that has not been done, then the market screen buys a tote at the
	// ask, and the screen shows it held.
	void DriveSmoke(Jettison::App::SmokeActions &actions, Jettison::App::Shell &shell) override;

	// The helm's actions, read once a frame while the player holds one: the pilot's controls sent to
	// the model, the flight assist, the seat the camera is in and the HUD turned over, and an auto-dock
	// begun; while one is under way, only the HUD and what hands the ship back to the pilot.
	void PollInput(const Jettison::Input::InputSystem &input, Jettison::App::Shell &shell) override;

	// What the thrusters of the ships in the helm's view fire, shown as each frame's snapshots are.
	void RegisterFrame(Jettison::Ecs::Scheduler &frame, Jettison::App::Shell &shell) override;

	// The scene is going: the helm's view made of it with it.
	void SceneUnloading(Jettison::App::Shell &shell) override;

	// Back: a screen other than the company's goes back to it; at the helm, the screen that gave way
	// to the view is shown over it, or put away again.
	bool Back(Jettison::App::Shell &shell) override;

	// screen <name> shows a screen and press <element> clicks one of the screen shown or the flight
	// panel, as the mouse would, and read <element> logs what one holds: for --run lines and captures,
	// which have no mouse. found <company name> <ship name> names the player's company and its ship and
	// starts them, as the start screen does.
	void AddCommands(Jettison::Console::Console &console, Jettison::App::Shell &shell) override;

	// The fly command's words: the demands ahead, right, up, pitch, yaw and roll, each -1 to 1 and 0
	// for those left out, held in place of the pilot's until off. Throws std::runtime_error, which the
	// console shows, for anything else.
	void FlyBy(std::span<const std::string> arguments);

	// The camera command's words: view <name>, pan <degrees a second>, or none, which lists the views.
	// Throws std::runtime_error, which the console shows, for a view the ship has not or words it does
	// not know.
	void Camera(std::span<const std::string> arguments);

	// A helm setting moved a step, or turned over (AdjustHelmSetting), flown by from now on and saved
	// in the player's settings.
	void Control(std::string_view name, int direction);

	// What is being typed into a helm setting's box, taken (TypeHelmSetting) once it is entered: by
	// Enter, or as the box is left.
	void TypeControl(std::string name, std::string typed);
	void EnterControl();

	// The input system whose bindings the controls screen lists and changes, the helm's actions defined
	// on it: the shell's, or with no shell a test's, which has the shell's actions too.
	void UseInput(Jettison::Input::InputSystem &input);

	// A bus's volume (Jettison::Audio::BusName) a step up (direction above 0) or down, heard at once
	// and kept in the player's settings, where the shell reads it as it starts.
	void TurnVolume(std::string_view bus, int direction);

	// What the controls screen listens for, taken once the frame's input is polled: the control is put
	// on it and the player's settings saved. Escape, or the screen put away, stops the listening.
	void HearBinding();

	// A click on the element of the screen shown, or of the flight panel or the helm's; false for none
	// the player could click: one hidden, or in a document that is.
	bool Press(std::string_view element);

	// The data model and the documents loaded into the UI, as OpenUi does: the screens check's way
	// in, with no shell.
	void OpenScreens(Jettison::Ui::UiSystem &ui, const Jettison::Vfs::FileSystem *pAssets = nullptr);

	// The model, over the world once a session has started it, or over the connection; and the
	// screens made from it.
	void Attach(Jettison::Sim::SimWorld &world);

	void Present();

	// The helm's input context kept to whether the player holds a helm, and its view.
	void UpdateHelm(Jettison::App::Shell &shell);

	// The cabin's screens and their buttons in the pilot's view: flipped by the pilot's inputs, and by
	// a click on the button that the cursor is over.
	void PollCabin(const Jettison::Input::InputSystem &input, Jettison::App::Shell &shell);

	// The page's button on the screen, or with no page the next's, pressed, which turns the screen once
	// it is down; at once where the cabin has no such button.
	void PressCabin(entt::registry &scene, CabinPlace place, std::optional<CabinPage> page);

	// The cabin's lamps in any view, by the pilot's input or a click on their switch.
	void PollLamps(const Jettison::Input::InputSystem &input, entt::registry &scene);

	// The lamps turned on or off, and kept so; from the seat their switch is seen and heard to go over.
	void TurnLamps(entt::registry &scene);

	// The landing gear, by the pilot's input or a click on its lever in the cabin, which goes over as
	// the gear is driven the other way (HelmView::GearLever).
	void PollGear(const Jettison::Input::InputSystem &input, const entt::registry &scene);

	// The gear driven the other way, if the ship flown has any.
	void TurnGear();

	// The ray under the cursor in the scene's frame, none while it is over a panel.
	std::optional<Jettison::Math::DRay> CursorRay(const entt::registry &scene) const;

	// The HUD's marks placed in the view by the scene's camera, as it stands this frame.
	void PlaceMarks(Jettison::App::Shell &shell);

	// The world the model predicts shown in place of the shell's, stepped at the prediction's pace and
	// through it alone, while there is one; the shell's own world shown again when there is none.
	void ShowPrediction(Jettison::App::Shell &shell);

	// The screen shown, the start screen until the player is provisioned; the server picker only while
	// no server is connected.
	void Show(std::string_view screen);

	// The skill trees' window opened over the screen shown, which is hidden with the panels beside it,
	// or closed, and the screen as it was: hidden still, at the helm. The key's, Back's and its own
	// button's.
	void TurnTrees();

	// A window shown, or the screen before it shown again; at the helm, the view. Its key's, its
	// navigation button's and its own button's.
	void TurnWindow(std::string_view window);

	const std::string &Shown() const
	{
		return m_shown;
	}

	ClientModel *Model()
	{
		return m_model ? &*m_model : nullptr;
	}

	Jettison::Ui::DocumentHandle Document(std::string_view screen) const;

  private:
	void BindEvents(Jettison::Ui::DataModel &data);

	// The screen shown put away, so the view is clear, or shown again.
	void TurnScreen();

	// Whether the window, or any of them, is what the player sees.
	bool WindowShown(std::string_view window) const;
	bool WindowShown() const;

	void PresentGalaxy();

	// Each bus's volume as the shell has it, which its console sets too.
	void PresentVolumes();

	// The company's ships, and the one the player is with kept in their settings once they choose
	// another.
	void PresentFleet();

	void PresentVideo();

	// Whether the frame has room for larger words.
	bool Large() const;

	// The document shown for a screen, null before it is loaded.
	Rml::ElementDocument *DocumentOf(std::string_view screen);

	// The skill trees' screen with its words and pictures, while it is shown; and the node's picture by
	// its path from the documents, its full one once it is complete, empty for one the package has not.
	void PresentTrees();

	std::string PictureOf(const TreeNode &node);

	// What the player reads for the ID (NameOf), in the language now read.
	std::string Named(const std::string &id) const;

	// The same with the social score beside it, for another company or its government (L122): what
	// every screen writes for an ID (the transform "name").
	std::string Shown(const std::string &id) const;

	// The name in lower case with no accents, which a list is sorted by, kept until the language
	// changes.
	const std::string &SortKey(const std::string &id);

	// A choice made from a list that is other in the screen than it was: let go for one present and
	// made again in the next where the list has it still. RmlUi keeps an option's place in its list, so
	// until then what stands there now would show as chosen.
	void KeepChoices(const Screen &screen);

	// The forms' fields emptied, and the documents told of it.
	void Forget(std::initializer_list<std::string_view> fields);

	// The helm's settings as they now are, shown, flown by and saved in the player's settings.
	void KeepControls();

	// The player's settings written, the bindings among them; a failure is logged.
	void SaveControls();

	// The controls screen's table of inputs: a cell pressed, which listens for its input, that given
	// up, a control or every one put back to its defaults, and the rows made again.
	void ListenFor(std::string_view control, std::string_view column);

	void StopListening();

	void ResetBinding(std::string_view control);

	void ResetBindings();

	void ListBindings();

	// The server picker's actions, each refusal shown in its status line, and a connection it made
	// taken once welcomed or dropped once refused, the world here played again.
	void AddServer();

	void RemoveServer(std::string_view endpoint);

	void Pick(const std::string &endpoint);

	void TakePicked(Jettison::Sim::SimWorld &world);

	// The connection picked let go before its welcome, the model over it with it.
	void DropPicked();

	// The world here played alone, a connection still waiting for its welcome given up.
	void PlayHere();

	// One step of the render test's piloting stages, which says whether they are still to be done:
	// the player provisioned, at the helm, undocked, lifted a way off the pad and, in the second
	// stage, brought back to it.
	bool SmokeFlies(Jettison::App::Shell &shell);

	// The picker's list made again from its servers, and its status line.
	void ListServers(std::string_view status);

	// One of them, or both while a server picked is connecting.
	Jettison::Host::Game *m_pWorld{nullptr};
	Remote::Client *m_pRemote{nullptr};
	ClientModel::Dial m_dial;

	// The server picker, what it shows, a connection it made, and whether
	// that is still waiting for its welcome.
	std::optional<ServerPicker> m_picker;
	ServerScreen m_servers;
	std::unique_ptr<Remote::Client> m_pPicked;
	bool m_connecting{false};

	// The world content each connection holds to check the server's against: its session's, or with
	// none, the shell's.
	std::optional<Jettison::Host::WorldContent> m_content;

	// The shell's asset tree, which a server's scenario is loaded from to predict a flight in.
	const Jettison::Vfs::FileSystem *m_pAssets{nullptr};
	std::optional<ClientModel> m_model;

	// The prediction the shell shows, and its corrections and joins counted when last shown, so one
	// since is not interpolated across.
	std::shared_ptr<Prediction> m_pShown;
	std::uint64_t m_shownChanges{0};
	Jettison::Ui::UiSystem *m_pUi{nullptr};
	Jettison::Ui::DataModel *m_pData{nullptr};
	std::map<std::string, Jettison::Ui::DocumentHandle, std::less<>> m_documents;
	std::string m_shown;

	// The market screen's tab, by market.rml's names, kept while another screen is shown.
	std::string m_marketTab{"goods"};

	// What the screens read, the model's with the client's words for the last answer.
	Screen m_screen;

	// The skill trees' window: its input's action, whether it is shown and the screen under it is to be
	// shown again, what it shows, and whether the package has each picture asked for.
	std::optional<Jettison::Input::ActionId> m_treesAction;
	bool m_treesShown{false};
	bool m_underTrees{false};
	TreeScreen m_trees;
	std::map<std::string, bool> m_pictures;

	// The windows: their inputs' actions and the screen they were opened over; and the ship the player
	// was last with, by ID, as their settings have it.
	std::optional<Jettison::Input::ActionId> m_galaxyAction;
	std::optional<Jettison::Input::ActionId> m_fleetAction;
	std::string m_underWindow{kCompany};
	GalaxyPanel m_galaxy;
	FleetPanel m_fleet;
	VideoPanel m_video;
	std::string m_shipKept;

	// The helm: its HUD's data as the model reads it, its input (once the shell has registered it),
	// the flight assist the pilot has chosen, whether the helm's input context is on, and its view.
	HelmReadout m_helm;
	HudView m_hud;
	std::optional<PilotInput> m_pilotInput;

	// The helm's controls as the controls screen shows them, which the pilot's input flies by; the
	// shell whose settings they are kept in, once it has opened the UI; and when the helm's input was
	// last read, which the held throttle moves by.
	HelmSettings m_controls;
	Jettison::App::Shell *m_pShell{nullptr};

	// The table of inputs: what it shows, the cell listening, if one is, and the control last changed
	// with those it took its inputs from.
	Jettison::Input::InputSystem *m_pInput{nullptr};
	BindingScreen m_bindings;
	const PlayerControl *m_pListening{nullptr};
	InputColumn m_listeningColumn{InputColumn::Keyboard};
	const PlayerControl *m_pChanged{nullptr};
	std::vector<const PlayerControl *> m_lost;

	// A setting's box typed in and not yet entered: the setting's name and its text.
	std::optional<std::pair<std::string, std::string>> m_typedControl;
	std::optional<std::chrono::steady_clock::time_point> m_polledAt;
	bool m_assist{true};

	// The input context the shell was given, and whether the helm was held as the throttle was last put
	// back for it.
	std::string_view m_gameContext;
	bool m_helmHeld{false};

	// Whether the screen shown has given way to the helm's view.
	bool m_viewClear{false};
	HelmView m_helmView;
	CabinScreens m_cabinScreens;
	ShipSounds m_shipSounds;

	// Each bus's volume in percent, by its name, each bound as volume_<name>.
	std::map<std::string, std::int64_t> m_volumes;

	// Where the cursor last moved to over no panel, in the frame's pixels, as the listener on the UI
	// hears it, which may outlast this; and the cabin's button under it.
	std::shared_ptr<std::optional<glm::dvec2>> m_pCursor =
	    std::make_shared<std::optional<glm::dvec2>>();
	std::optional<CabinButtons::Named> m_pointed;

	// Whether the view is the pilot's, from the seat with no screen over it, and the cursor is on the
	// lamps' switch.
	bool m_seated{false};
	bool m_pointedLamps{false};
	bool m_pointedGear{false};

	// What the forms' fields hold, as typed or chosen, by field, each bound as form_<field>: a document
	// read again for another language shows them still. The company to deny is chosen by venue, in its
	// row.
	std::map<std::string, std::string, std::less<>> m_form;
	std::map<std::string, std::string> m_denyIds;

	// The name last offered for a ship to be bought (TreeDetail::newName), and the names given, as the
	// screens last had them.
	std::string m_newShipName;
	std::vector<Query::NameView> m_names;

	// The choices KeepChoices let go, by field, to be made again.
	std::map<std::string, std::string, std::less<>> m_held;

	// What each ID in a list sorts by, in the language it was worked out in.
	std::map<std::string, std::string, std::less<>> m_sortKeys;
	std::string m_sortLanguage;

	// The freight form's field last refused for holding no whole number, by its text's key, until the
	// next action; empty for none.
	std::string m_badField;

	// What a save being loaded holds of the client, until the world has loaded.
	std::optional<ClientState> m_loading;

	// The render test's presses still to be answered, and the frames since the last was.
	int m_smokePresses{0};
	int m_smokeFrames{0};

	// The render test's flying, and the fly command's: the controls held in place of the pilot's, where
	// the ship was when it began to move, whether the stage lands the ship again and how far it has got
	// with that, and whether it has undocked.
	enum class SmokeLanding : std::uint8_t
	{
		Flying,
		Approaching,
		LeavingHelm
	};
	std::optional<Jettison::Physics::FlightControls> m_smokeControls;
	std::optional<glm::dvec3> m_smokeFrom;
	bool m_smokeLands{false};
	bool m_smokeUndocked{false};
	SmokeLanding m_smokeLanding{SmokeLanding::Flying};
};
} // namespace Manifest::Client
