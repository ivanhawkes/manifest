#include "ClientGame.h"
#include "Names.h"
#include "StarLines.h"
#include "src/ClientLog.h"

#include <RmlUi/Core/Variant.h>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/EventListener.h>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <exception>
#include <format>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>

#include <jettison/app/Game.h>
#include <jettison/app/SmokeSequence.h>
#include <jettison/audio/AudioSystem.h>
#include <jettison/console/Console.h>
#include <jettison/core/Config.h>
#include <jettison/core/Log.h>
#include <jettison/core/Text.h>
#include <jettison/ecs/Scheduler.h>
#include <jettison/host/WorldContent.h>
#include <jettison/input/Actions.h>
#include <jettison/input/InputCode.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/render/Camera.h>
#include <jettison/render/SceneView.h>
#include <jettison/scene/Components.h>
#include <jettison/scene/Scene.h>
#include <jettison/sim/DefinitionRegistry.h>
#include <jettison/sim/SaveGame.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/ui/DataModel.h>
#include <jettison/ui/InputNames.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/company/Company.h>
#include <manifest/host/Locations.h>
#include <manifest/host/Start.h>

namespace Manifest::Client
{
namespace
{
using Arguments = std::span<const Rml::Variant>;

// The screens' documents, each loaded once.
constexpr std::array<std::string_view, 22> kScreens{
    ClientGame::kStart,    ClientGame::kCompany,     ClientGame::kMarket,   ClientGame::kTravel,
    ClientGame::kService,  ClientGame::kAutopilot,   ClientGame::kFlight,   ClientGame::kHelm,
    ClientGame::kServers,  ClientGame::kRegions,     ClientGame::kStations, ClientGame::kPorts,
    ClientGame::kFrontier, ClientGame::kExpeditions, ClientGame::kAdmin,    ClientGame::kControls,
    ClientGame::kFreight,  ClientGame::kHud,         ClientGame::kTrees,    ClientGame::kGalaxy,
    ClientGame::kFleet,    ClientGame::kVideo};

// Those that give way to the screen they were opened over.
constexpr std::array<std::string_view, 3> kWindows{
    ClientGame::kGalaxy, ClientGame::kFleet, ClientGame::kVideo};


bool IsWindow(std::string_view screen)
{
	return std::ranges::find(kWindows, screen) != kWindows.end();
}


// Those laid beside the screen shown, not shown as one.
constexpr std::array<std::string_view, 3> kPanels{
    ClientGame::kFlight, ClientGame::kHelm, ClientGame::kHud};


bool IsPanel(std::string_view screen)
{
	return std::ranges::find(kPanels, screen) != kPanels.end();
}


std::string ScreenPath(std::string_view screen)
{
	return std::format("ui/manifest/{}.rml", screen);
}


// The screen command's usage, naming every screen it shows.
std::string ScreenUsage()
{
	return std::format("screen <{}>", Jettison::Core::Join(kScreens, "|", std::identity{}));
}


// What a frame gives the journey's fast-forward, of the 16.7 ms a frame has at 60 Hz: the rest
// draws the frame.
constexpr std::chrono::milliseconds kFrameBudget{4};

// The start screen's fields to begin with, which the player changes.
constexpr std::string_view kDefaultName = "Ada";
constexpr std::string_view kDefaultCompany = "Ada Co";
constexpr std::string_view kDefaultShip = "Kestrel";

// The forms' fields, the rest of them empty to begin with.
std::map<std::string, std::string, std::less<>> BlankForm()
{
	std::map<std::string, std::string, std::less<>> form{
	    {"name", std::string{kDefaultName}},
	    {"company", std::string{kDefaultCompany}},
	    {"ship", std::string{kDefaultShip}}};
	for (const char *pField :
	     {"accountId",     "accountEmail",    "colonyName",     "jumpPoint",
	      "targetSystem",  "targetJumpPoint", "freightItem",    "freightDestination",
	      "freightTotes",  "freightFee",      "freightBidDays", "freightDeliveryDays",
	      "forwardItem",   "forwardTotes",    "forwardPrice",   "forwardDays",
	      "loanPrincipal", "loanPercent",     "loanDays",       "creditLimit",
	      "creditPercent", "serverName",      "serverEndpoint", "serverKey",
	      "serverToken",   "newShip",         "shipName",       "banItem"})
		form.emplace(pField, std::string{});
	return form;
}


// The tenths of g each press of the acceleration's buttons moves it by.
constexpr std::int64_t kTenthStep = 1;

// The initials a node of the skill trees shows until its picture is there.
constexpr std::size_t kInitials = 2;

// The skill trees' measures in dp (TreeScreen) at their smallest, about icons of 48dp, their text the
// em manifest.rcss has a node's own measures in. Where the frame, less what is about the tree, has
// room, all are up to twice as large, by quarters, and then the rows up to half as far apart again and
// the columns up to a quarter wider, for the languages of long words.
constexpr float kTreeColumn = 186.0f;
constexpr float kTreeGap = 22.0f;
constexpr float kTreeRow = 68.0f;
constexpr float kTreeMiddle = 24.0f;
constexpr float kTreeText = 10.0f;
constexpr float kMostScale = 2.0f;
constexpr float kScaleStep = 0.25f;
constexpr float kMostRowStretch = 1.5f;
constexpr float kMostColumnStretch = 1.25f;
constexpr float kBesideTree = 460.0f;
constexpr float kAboutTreeHeight = 210.0f;

// The frame, in dp high, from which the fleet and video screens' words are larger, as on a 1440p
// monitor.
constexpr float kLargeHeight = 1300.0f;

// The scale from which the words at the side are larger too.
constexpr float kLargeScale = 1.25f;

// The setting that keeps the ship the player is with, by its ID.
constexpr std::string_view kShipSetting = "fleet.ship";

// The detail a save's list shows of a client's save: its player.
constexpr std::string_view kPlayerDetail = "manifest.player";

// Why a save is refused while connected.
constexpr const char *kServersWorld =
    "the world is the server's, which saves it: nothing is saved or loaded while connected";

// The frames the render test lets pass after an answer, so the screen has drawn it.
constexpr int kSmokeSettleFrames = 2;

// The language written with no spaces between its words.
constexpr std::string_view kUnspaced = "ja";

// How far the render test's piloting stage lifts the ship from where it began to fly, in metres: well
// clear of a stopped ship's jitter, and a few seconds of the thrusters' lift.
constexpr double kSmokeLiftMetres = 30.0;

// The most a frame moves the held throttle by: a stall of the window, a drag or a breakpoint, is not
// a long press of its trigger.
constexpr double kLongestFrameSeconds = 0.1;

// How near the frame's edge a HUD's mark in sight may stand, and how far in from the frame's sides, top
// and foot the arrows for those out of sight ride, clear of its readings, in dp (manifest.rcss).
constexpr double kMarkMargin = 16.0;
constexpr double kArrowSide = 48.0;
constexpr double kArrowTop = 130.0;
constexpr double kArrowBottom = 150.0;

// The same from top and foot on a cabin's windscreen, which has no readings: under the warnings, and
// over the sill.
constexpr double kGlassTop = 72.0;
constexpr double kGlassBottom = 40.0;

// How much further in the drift's arrow rides than the berth's, so one is not drawn over the other.
constexpr double kArrowApart = 28.0;

// A setpoint of -1 to 1 as the HUD's whole percent.
constexpr float kPercent = 100.0f;

// The presses a bus's volume takes from silent to as loud as it was made, the loudest that all of the
// ship's sounds at once are sure not to clip at.
constexpr double kVolumeSteps = 10.0;


// Why a venue cannot be travelled to, by Manifest.Command.Result's name: the status line's words but
// for those a route needs its own of.
std::string RefusalKey(std::string_view refusal)
{
	using enum Command::Result;
	for (const auto &[result, pKey] :
	     {std::pair{InvalidQuantity, "manifest.travel.tooHard"},
	      std::pair{InsufficientStock, "manifest.travel.noSupplies"},
	      std::pair{NotAuthorised, "manifest.travel.denied"},
	      std::pair{Closed, "manifest.travel.gateOut"}})
		if (refusal == Jettison::Reflect::EnumName(result))
			return pKey;
	return std::format("manifest.result.{}", refusal);
}


// The status line's words for why the connection ended.
std::string_view ClosedKey(Jettison::Net::Reason reason)
{
	using Jettison::Net::Reason;
	switch (reason)
	{
		case Reason::Closed: return "manifest.closed.closed";
		case Reason::UnknownProtocol: return "manifest.closed.unknownProtocol";
		case Reason::VersionMismatch: return "manifest.closed.versionMismatch";
		case Reason::BadCredential: return "manifest.closed.badCredential";
		case Reason::ServerFull: return "manifest.closed.serverFull";
		case Reason::HandshakeTimeout: return "manifest.closed.handshakeTimeout";
		case Reason::BadMessage: return "manifest.closed.badMessage";
		case Reason::InboundOverflow: return "manifest.closed.inboundOverflow";
		case Reason::Revoked: return "manifest.closed.revoked";
		case Reason::Shutdown: return "manifest.closed.shutdown";
		case Reason::KeyMismatch: return "manifest.closed.keyMismatch";
		case Reason::Unresolved: return "manifest.servers.refused.unknownHost";
		case Reason::TooManyAttempts: return "manifest.closed.tooManyAttempts";
		case Reason::LockedOut: return "manifest.closed.lockedOut";
	}
	return "manifest.closed.closed";
}


// The picker's words for why it would not save or connect.
std::string_view RefusalKey(PickRefusal refusal)
{
	switch (refusal)
	{
		case PickRefusal::NoName: return "manifest.servers.refused.noName";
		case PickRefusal::BadEndpoint: return "manifest.servers.refused.badEndpoint";
		case PickRefusal::NoToken: return "manifest.servers.refused.noToken";
		case PickRefusal::Unpinned: return "manifest.servers.refused.unpinned";
		case PickRefusal::BadKey: return "manifest.servers.refused.badKey";
		case PickRefusal::UnknownHost: return "manifest.servers.refused.unknownHost";
		case PickRefusal::Unreadable: return "manifest.servers.refused.unreadable";
		case PickRefusal::Unwritable: return "manifest.servers.refused.unwritable";
	}
	return "manifest.servers.refused.unreadable";
}


std::string Text(Arguments arguments)
{
	return arguments.empty() ? std::string{} : arguments.front().Get<std::string>();
}


bool Flag(Arguments arguments)
{
	return !arguments.empty() && arguments.front().GetType() == Rml::Variant::BOOL &&
	       arguments.front().Get<bool>();
}


// A whole number a form's control gives as text ("50"), or as a number; none for neither.
std::optional<std::int64_t> Number(Arguments arguments)
{
	if (arguments.empty())
		return std::nullopt;
	const Rml::Variant &argument = arguments.front();
	if (argument.GetType() == Rml::Variant::STRING)
		return Jettison::Core::ParseNumber<std::int64_t>(argument.Get<std::string>());
	// A number with a fraction is 0, not rounded: a control gives whole numbers.
	if (argument.GetType() == Rml::Variant::FLOAT || argument.GetType() == Rml::Variant::DOUBLE)
	{
		const auto number = argument.Get<double>();
		return std::trunc(number) == number ? static_cast<std::int64_t>(number) : 0;
	}
	return argument.Get<std::int64_t>();
}


// The column's word in the screen's events and its texts' keys.
constexpr std::array<std::pair<std::string_view, InputColumn>, 3> kColumns{
    {{"keyboard", InputColumn::Keyboard},
     {"gamepad", InputColumn::Gamepad},
     {"joystick", InputColumn::Joystick}}};

// The last part of the key of each heading of the controls screen's table, by ControlGroup.
constexpr std::array<std::string_view, 3> kGroupNames{"helm", "camera", "game"};

// The shell's action for a click on the scene, over no panel.
constexpr std::string_view kClickAction = "pick";

// Hears the cursor move over the UI, wherever it is: the game is not told of it, and it is in the
// frame's pixels here. The UI holds it, and lets go of it as it closes.
class CursorListener final : public Rml::EventListener
{
  public:
	explicit CursorListener(std::shared_ptr<std::optional<glm::dvec2>> pAt) : m_pAt{std::move(pAt)}
	{
	}

	void ProcessEvent(Rml::Event &event) override
	{
		*m_pAt = glm::dvec2{event.GetParameter("mouse_x", 0.0f), event.GetParameter("mouse_y", 0.0f)};
	}

	void OnDetach(Rml::Element * /*element*/) override
	{
		delete this;
	}

  private:
	std::shared_ptr<std::optional<glm::dvec2>> m_pAt;
};


// The first characters of the name's words, at most kInitials.
std::string InitialsOf(std::string_view name)
{
	std::string initials;
	std::size_t words = 0;
	bool starts = true;
	bool taking = false;
	for (const char byte : name)
	{
		// A byte that goes on a character of UTF-8 is taken with the one it began with.
		const bool goesOn = (static_cast<unsigned char>(byte) & 0xc0u) == 0x80u;
		if (!goesOn)
		{
			taking = starts && byte != ' ' && words < kInitials;
			words += taking ? 1 : 0;
			starts = byte == ' ' || byte == '-';
		}
		if (taking)
			initials += byte;
	}
	return initials;
}


// What a prediction has done to its world outside a step: gone back to a Flight's step, or joined at
// one.
std::uint64_t Changes(const Prediction &prediction)
{
	return prediction.Stats().corrections + prediction.Stats().joins;
}
} // namespace


ClientGame::ClientGame(Jettison::Host::Game &world, std::optional<ServerPicker> picker)
    : m_pWorld{&world}, m_picker{std::move(picker)}, m_form{BlankForm()}
{
}


ClientGame::ClientGame(Remote::Client &remote, ClientModel::Dial dial)
    : m_pRemote{&remote}, m_dial{std::move(dial)}, m_form{BlankForm()}
{
}


std::string_view ClientGame::UserDirectoryName() const
{
	return "manifest";
}


void ClientGame::Register(Jettison::App::Shell &shell)
{
	RegisterTypes();

	// Before the shell reads the player's bindings, which rebind the pilot's actions among the rest.
	UseInput(shell.Input());
}


void ClientGame::UseInput(Jettison::Input::InputSystem &input)
{
	m_pInput = &input;
	m_pilotInput.emplace(input);
	m_treesAction = DefineSkillTrees(input);
	m_galaxyAction = DefineGalaxyMap(input);
	m_galaxy.DefineInput(input);
	m_fleetAction = DefineFleet(input);
	m_fleet.DefineInput(input);
	m_video.DefineInput(input);
}


void ClientGame::OpenUi(Jettison::Ui::UiSystem &ui, Jettison::App::Shell &shell)
{
	m_pShell = &shell;
	m_controls = ReadHelmSettings(shell.UserSettings());
	m_cabinScreens.Choose(m_controls.screens);
	m_shipKept = shell.UserSettings().GetString(kShipSetting).value_or(std::string{});
	if (m_pilotInput)
		m_pilotInput->SetSettings(m_controls);

	// Before the connection is first polled, which the model does once the UI is open.
	// The session's own files, as a server describes its; connected, the shell holds no session, and
	// its assets are described, the player's writable directory left out.
	m_pAssets = &shell.Assets();
	if (m_pRemote != nullptr || m_picker)
		m_content = m_pWorld != nullptr ? Host::HostedContent(*m_pWorld)
		                                : Jettison::Host::DescribeWorldContent(shell.Assets());
	if (m_pRemote != nullptr)
		m_pRemote->Hold(*m_content);
	OpenScreens(ui, m_pAssets);
}


void ClientGame::OpenScreens(Jettison::Ui::UiSystem &ui, const Jettison::Vfs::FileSystem *pAssets)
{
	m_pUi = &ui;
	m_pAssets = pAssets;
	m_pData = &ui.CreateDataModel("manifest");
	ui.Context().AddEventListener("mousemove", new CursorListener{m_pCursor});

	// {{good.itemId | name}}: what the player reads for the ID.
	ui.Context()
	    .GetDataModel(m_pData->Name())
	    .RegisterTransformFunc(
	        "name",
	        [this](const Rml::VariantList &arguments)
	        {
		        return arguments.empty() ? Rml::Variant{}
		                                 : Rml::Variant{Shown(arguments[0].Get<std::string>())};
	        });
	m_pData->Bind("screen", &m_screen);
	m_pData->Bind("marketTab", &m_marketTab);
	m_pData->Bind("picker", &m_servers);
	m_pData->Bind("helm", &m_helm);
	m_pData->Bind("hud", &m_hud);
	m_pData->Bind("controls", &m_controls);
	m_pData->Bind("bindings", &m_bindings);
	m_pData->Bind("trees", &m_trees);
	m_galaxy.Bind(*m_pData);
	m_fleet.Bind(*m_pData);
	m_video.Bind(*m_pData, [this] { SaveControls(); });
	StarLines::Register();
	for (auto &[field, text] : m_form)
		m_pData->Bind("form_" + field, &text);
	for (const Jettison::Audio::Bus bus : Jettison::Audio::kBuses)
	{
		const std::string name{Jettison::Audio::BusName(bus)};
		m_pData->Bind(
		    "volume_" + name, &m_volumes.try_emplace(name, std::lround(kPercent)).first->second);
	}
	BindEvents(*m_pData);
	for (const std::string_view screen : kScreens)
		m_documents.emplace(screen, ui.LoadDocument(ScreenPath(screen)));
	ListServers({});
	Show(m_picker ? kServers : kStart);
}


void ClientGame::BindEvents(Jettison::Ui::DataModel &data)
{
	// Each action is the model's, so a screen sends what the console sends.
	const auto act = [this, &data](std::string_view name, auto action)
	{
		data.BindEvent(
		    name,
		    [this, action](Arguments arguments)
		    {
			    m_badField.clear();
			    if (m_model)
				    action(*m_model, arguments);
		    });
	};
	data.BindEvent("show", [this](Arguments arguments) { Show(Text(arguments)); });
	data.BindEvent(
	    "showTab",
	    [this](Arguments arguments)
	    {
		    m_marketTab = Text(arguments);
		    m_pData->Changed("marketTab");
	    });
	data.BindEvent(
	    "type",
	    [this](Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    const auto field = m_form.find(Text(arguments));
		    if (arguments.size() != kOperands || field == m_form.end())
			    return;
		    std::string text = Text(arguments.subspan(1));
		    if (field->first == "targetSystem" && field->second != text)
			    Forget({"targetJumpPoint"});
		    field->second = std::move(text);
	    });
	act("provision", [this](ClientModel &model, Arguments)
	    { model.Provision(m_form["name"], m_form["company"], m_form["ship"]); });
	act("buy", [](ClientModel &model, Arguments arguments) { model.Buy(Text(arguments)); });
	act("sell", [](ClientModel &model, Arguments arguments) { model.Sell(Text(arguments)); });
	act("consign", [](ClientModel &model, Arguments arguments) { model.Consign(Text(arguments)); });
	act("issueReceipt",
	    [](ClientModel &model, Arguments arguments) { model.IssueReceipt(Text(arguments)); });
	act("offerReceipt",
	    [](ClientModel &model, Arguments arguments) { model.OfferReceipt(Text(arguments)); });
	act("withdrawReceipt",
	    [](ClientModel &model, Arguments arguments) { model.WithdrawReceipt(Text(arguments)); });
	act("buyReceipt",
	    [](ClientModel &model, Arguments arguments) { model.BuyReceipt(Text(arguments)); });
	act("collectReceipt",
	    [](ClientModel &model, Arguments arguments) { model.CollectReceipt(Text(arguments)); });
	// A form's field as a whole number, the first that is not one named on the status line.
	const auto number = [this]<typename T>(const std::string &field, std::string_view label, T &value)
	{
		const std::optional<T> whole = Jettison::Core::ParseNumber<T>(m_form[field]);
		if (whole)
			value = *whole;
		else if (m_badField.empty())
			m_badField = label;
	};
	act("offerForward",
	    [this, number](ClientModel &model, Arguments arguments)
	    {
		    std::uint64_t totes = 0;
		    std::int64_t price = 0;
		    std::uint32_t days = 0;
		    number("forwardTotes", "manifest.market.forwardTotes", totes);
		    number("forwardPrice", "manifest.market.forwardPrice", price);
		    number("forwardDays", "manifest.market.forwardDays", days);
		    if (m_badField.empty())
			    model.OfferForward(m_form["forwardItem"], totes, price, days, Flag(arguments));
	    });
	act("acceptForward",
	    [](ClientModel &model, Arguments arguments) { model.AcceptForward(Text(arguments)); });
	act("withdrawForward",
	    [](ClientModel &model, Arguments arguments) { model.WithdrawForward(Text(arguments)); });
	act("deliverForward",
	    [](ClientModel &model, Arguments arguments) { model.DeliverForward(Text(arguments)); });
	act("askLoan",
	    [this, number](ClientModel &model, Arguments arguments)
	    {
		    std::int64_t principal = 0;
		    int percent = 0;
		    std::uint32_t days = 0;
		    number("loanPrincipal", "manifest.market.loanPrincipal", principal);
		    number("loanPercent", "manifest.market.loanPercent", percent);
		    number("loanDays", "manifest.market.loanDays", days);
		    if (m_badField.empty())
			    model.AskLoan(Text(arguments), principal, percent, days);
	    });
	act("grantLoan", [](ClientModel &model, Arguments arguments) { model.GrantLoan(Text(arguments)); });
	act("endLoan", [](ClientModel &model, Arguments arguments) { model.EndLoan(Text(arguments)); });
	act("bidAuction",
	    [](ClientModel &model, Arguments arguments) { model.BidAuction(Text(arguments)); });
	act("load", [](ClientModel &model, Arguments arguments) { model.Load(Text(arguments)); });
	act("unload", [](ClientModel &model, Arguments arguments) { model.Unload(Text(arguments)); });
	act("cancel", [](ClientModel &model, Arguments arguments) { model.Cancel(Text(arguments)); });
	act("travel", [](ClientModel &model, Arguments arguments) { model.Travel(Text(arguments)); });
	act("insure",
	    [](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (arguments.size() == kOperands)
			    model.SetInsurance(Text(arguments), Text(arguments.subspan(1)));
	    });
	act("claimInsurance",
	    [](ClientModel &model, Arguments arguments) { model.ClaimInsurance(Text(arguments)); });
	act("callFuel", [](ClientModel &model, Arguments /*arguments*/) { model.CallFuel(); });
	act("thrust",
	    [](ClientModel &model, Arguments arguments)
	    {
		    if (const std::optional<std::int64_t> percent = Number(arguments))
			    model.SetThrust(*percent);
	    });
	act("faster", [](ClientModel &model, Arguments)
	    { model.SetAcceleration(model.View().accelerationTenths + kTenthStep); });
	act("slower", [](ClientModel &model, Arguments)
	    { model.SetAcceleration(model.View().accelerationTenths - kTenthStep); });
	act("fastforward",
	    [](ClientModel &model, Arguments) { model.SetFastForward(!model.View().fastForward); });
	act("takeHelm", [](ClientModel &model, Arguments) { model.Helm(true); });
	act("leaveHelm", [](ClientModel &model, Arguments) { model.Helm(false); });
	act("undock", [](ClientModel &model, Arguments) { model.Undock(); });
	act("autoDock", [](ClientModel &model, Arguments) { model.AutoDock(); });
	act("takeBack", [](ClientModel &model, Arguments) { model.TakeBack(); });
	data.BindEvent(
	    "control",
	    [this](Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (arguments.size() == kOperands)
			    Control(Text(arguments), static_cast<int>(Number(arguments.subspan(1)).value_or(0)));
	    });
	data.BindEvent(
	    "typeControl",
	    [this](Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 3;
		    if (arguments.size() != kOperands)
			    return;
		    TypeControl(Text(arguments), Text(arguments.subspan(1)));
		    if (Flag(arguments.subspan(2)))
			    EnterControl();
	    });
	data.BindEvent("enterControl", [this](Arguments) { EnterControl(); });
	data.BindEvent(
	    "turnVolume",
	    [this](Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (arguments.size() == kOperands)
			    TurnVolume(Text(arguments), static_cast<int>(Number(arguments.subspan(1)).value_or(0)));
	    });
	data.BindEvent(
	    "listenFor",
	    [this](Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (arguments.size() == kOperands)
			    ListenFor(Text(arguments), Text(arguments.subspan(1)));
	    });
	data.BindEvent("stopListening", [this](Arguments) { StopListening(); });
	data.BindEvent("resetBinding", [this](Arguments arguments) { ResetBinding(Text(arguments)); });
	data.BindEvent("resetBindings", [this](Arguments) { ResetBindings(); });
	data.BindEvent("turnScreen", [this](Arguments) { TurnScreen(); });
	data.BindEvent("changeView", [this](Arguments) { m_helmView.TurnView(); });

	// Coming in to the station it flies by, by hand: Travel from the helm to it, which the docks clamp
	// the ship at its pad for once the pilot has set it down within the limits.
	act("land", [](ClientModel &model, Arguments) { model.Travel(model.Readout().reference); });
	act("refill", [](ClientModel &model, Arguments) { model.Refill(); });
	act("replace", [](ClientModel &model, Arguments) { model.Replace(); });
	act("refuel",
	    [](ClientModel &model, Arguments arguments)
	    {
		    const bool enabled = Flag(arguments);
		    model.SetRefuel(enabled, arguments.size() > 1 ? Text(arguments.subspan(1)) : std::string{});
	    });
	act("adjust",
	    [](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 3;
		    if (arguments.size() == kOperands)
			    model.AdjustAutopilot(
			        Text(arguments), Text(arguments.subspan(1)),
			        Number(arguments.subspan(2)).value_or(0));
	    });
	act("apply",
	    [](ClientModel &model, Arguments arguments) { model.ApplyAutopilot(Text(arguments)); });

	// A standing route's stops, by their index, which a list's row gives as a number.
	const auto stopOf = [](Arguments arguments)
	{
		return static_cast<std::size_t>(
		    std::max<std::int64_t>(Number(arguments.subspan(1)).value_or(0), 0));
	};
	act("addStop", [](ClientModel &model, Arguments arguments) { model.AddStop(Text(arguments)); });
	act("dropStop",
	    [stopOf](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (arguments.size() == kOperands)
			    model.DropStop(Text(arguments), stopOf(arguments));
	    });
	act("chooseStop",
	    [stopOf](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 4;
		    if (arguments.size() == kOperands)
			    model.ChooseStop(
			        Text(arguments), stopOf(arguments), Text(arguments.subspan(2)),
			        Text(arguments.subspan(3)));
	    });
	act("adjustStop",
	    [stopOf](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 4;
		    if (arguments.size() == kOperands)
			    model.AdjustStop(
			        Text(arguments), stopOf(arguments), Text(arguments.subspan(2)),
			        Number(arguments.subspan(3)).value_or(0));
	    });
	act("offerCredit",
	    [this, number](ClientModel &model, Arguments arguments)
	    {
		    std::int64_t limit = 0;
		    int percent = 0;
		    number("creditLimit", "manifest.regions.creditLimit", limit);
		    number("creditPercent", "manifest.regions.creditPercent", percent);
		    if (m_badField.empty())
			    model.OfferCredit(Text(arguments), limit, percent);
	    });
	act("withdrawCredit",
	    [](ClientModel &model, Arguments arguments) { model.WithdrawCredit(Text(arguments)); });
	act("buyRegion", [](ClientModel &model, Arguments arguments) { model.BuyRegion(Text(arguments)); });
	act("account",
	    [](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (arguments.size() == kOperands)
			    model.Accounts(Text(arguments), Text(arguments.subspan(1)));
	    });
	act("dismissToken", [](ClientModel &model, Arguments) { model.DismissToken(); });
	data.BindEvent(
	    "issueAccount",
	    [this](Arguments)
	    {
		    if (m_model)
			    m_model->Accounts("issue", m_form["accountId"], m_form["accountEmail"]);
	    });
	act("turnIncome",
	    [](ClientModel &model, Arguments arguments) { model.TurnBasicIncome(Text(arguments)); });
	act("adjustIncome",
	    [](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (arguments.size() == kOperands)
			    model.AdjustBasicIncome(Text(arguments), Number(arguments.subspan(1)).value_or(0));
	    });
	act("applyRegion",
	    [](ClientModel &model, Arguments arguments) { model.ApplyRegion(Text(arguments)); });
	act("adjustFines",
	    [](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (arguments.size() == kOperands)
			    model.AdjustFines(Text(arguments), Number(arguments.subspan(1)).value_or(0));
	    });
	act("adjustTax",
	    [](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (arguments.size() == kOperands)
			    model.AdjustTax(Text(arguments), Number(arguments.subspan(1)).value_or(0));
	    });
	act("adjustWage",
	    [](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (arguments.size() == kOperands)
			    model.AdjustWage(Text(arguments), Number(arguments.subspan(1)).value_or(0));
	    });
	act("setShare",
	    [](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 3;
		    if (arguments.size() != kOperands)
			    return;
		    if (const std::optional<std::int64_t> step = Number(arguments.subspan(2)))
			    model.SetShare(Text(arguments), Text(arguments.subspan(1)), *step);
	    });
	act("adjustVenue",
	    [](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 3;
		    if (arguments.size() == kOperands)
			    model.AdjustVenue(
			        Text(arguments), Text(arguments.subspan(1)),
			        Number(arguments.subspan(2)).value_or(0));
	    });
	data.BindEvent(
	    "denyId",
	    [this](Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (arguments.size() != kOperands)
			    return;

		    // In its row as well at once: a list read again sends back what its row holds.
		    const std::string venueId = Text(arguments);
		    const std::string companyId = Text(arguments.subspan(1));
		    m_denyIds[venueId] = companyId;
		    if (const auto venue = std::ranges::find(m_screen.venues, venueId, &VenueRow::venueId);
		        venue != m_screen.venues.end())
			    venue->denyId = companyId;
	    });
	act("deny", [this](ClientModel &model, Arguments arguments)
	    { model.Deny(Text(arguments), m_denyIds[Text(arguments)], true); });
	act("allow",
	    [](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (arguments.size() == kOperands)
			    model.Deny(Text(arguments), Text(arguments.subspan(1)), false);
	    });
	act("applyVenue",
	    [](ClientModel &model, Arguments arguments) { model.ApplyVenue(Text(arguments)); });
	act("adjustFare",
	    [](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (arguments.size() == kOperands)
			    model.AdjustFare(Text(arguments), Number(arguments.subspan(1)).value_or(0));
	    });
	act("applyFare", [](ClientModel &model, Arguments arguments) { model.ApplyFare(Text(arguments)); });
	act("startPort", [](ClientModel &model, Arguments arguments) { model.StartPort(Text(arguments)); });
	act("deliverPort",
	    [](ClientModel &model, Arguments arguments) { model.DeliverPort(Text(arguments)); });
	act("abandonPort",
	    [](ClientModel &model, Arguments arguments) { model.AbandonPort(Text(arguments)); });
	act("book", [](ClientModel &model, Arguments arguments)
	    { model.Book(Text(arguments), arguments.size() > 1 && Flag(arguments.subspan(1))); });
	act("cancelBooking", [](ClientModel &model, Arguments) { model.CancelBooking(); });
	act("startExtraction",
	    [](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (arguments.size() == kOperands)
			    model.StartExtraction(Text(arguments), Text(arguments.subspan(1)));
	    });
	act("deliverExtraction",
	    [](ClientModel &model, Arguments arguments) { model.DeliverExtraction(Text(arguments)); });
	act("startColony", [this](ClientModel &model, Arguments arguments)
	    { model.StartColony(Text(arguments), m_form["colonyName"]); });
	act("deliverColony",
	    [](ClientModel &model, Arguments arguments) { model.DeliverColony(Text(arguments)); });
	act("abandonColony",
	    [](ClientModel &model, Arguments arguments) { model.AbandonColony(Text(arguments)); });
	act("fundExpedition",
	    [this](ClientModel &model, Arguments)
	    {
		    model.FundExpedition(
		        m_form["jumpPoint"], m_form["targetSystem"], m_form["targetJumpPoint"]);
	    });
	act("deliverExpedition",
	    [](ClientModel &model, Arguments arguments) { model.DeliverExpedition(Text(arguments)); });
	act("launchExpedition",
	    [](ClientModel &model, Arguments arguments) { model.LaunchExpedition(Text(arguments)); });
	act("adjustBid",
	    [](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 3;
		    if (arguments.size() == kOperands)
			    model.AdjustBid(
			        Text(arguments), Text(arguments.subspan(1)),
			        Number(arguments.subspan(2)).value_or(0));
	    });
	act("placeBid", [](ClientModel &model, Arguments arguments) { model.PlaceBid(Text(arguments)); });
	act("exchange", [](ClientModel &model, Arguments) { model.ExchangeTank(); });
	data.BindEvent("turnTrees", [this](Arguments) { TurnTrees(); });
	data.BindEvent("turnGalaxy", [this](Arguments) { TurnWindow(kGalaxy); });
	data.BindEvent("turnFleet", [this](Arguments) { TurnWindow(kFleet); });
	data.BindEvent("turnVideo", [this](Arguments) { TurnWindow(kVideo); });
	data.BindEvent(
	    "setVideo",
	    [this](Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (m_pShell != nullptr && arguments.size() == kOperands)
			    m_video.Set(
			        *m_pShell, Text(arguments), Text(arguments.subspan(1)), VideoPanel::Clock::now());
	    });
	data.BindEvent(
	    "setVideoPreset",
	    [this](Arguments arguments)
	    {
		    if (m_pShell != nullptr)
			    m_video.SetPreset(*m_pShell, Text(arguments));
	    });
	data.BindEvent(
	    "keepVideo",
	    [this](Arguments)
	    {
		    if (m_pShell != nullptr)
			    m_video.Keep(*m_pShell);
	    });
	data.BindEvent(
	    "putVideoBack",
	    [this](Arguments)
	    {
		    if (m_pShell != nullptr)
			    m_video.PutBack(*m_pShell);
	    });
	act("chooseShip",
	    [](ClientModel &model, Arguments arguments) { model.ChooseShip(Text(arguments)); });
	act("chooseTree",
	    [](ClientModel &model, Arguments arguments) { model.ChooseTree(Text(arguments)); });
	act("chooseNode",
	    [](ClientModel &model, Arguments arguments) { model.ChooseNode(Text(arguments)); });
	act("fitSystem", [](ClientModel &model, Arguments arguments) { model.FitSystem(Text(arguments)); });
	act("fitStation",
	    [](ClientModel &model, Arguments arguments) { model.FitStation(Text(arguments)); });
	act("buyShip", [this](ClientModel &model, Arguments arguments)
	    { model.BuyShip(Text(arguments), m_form["newShip"]); });
	act("askName",
	    [this](ClientModel &model, Arguments arguments)
	    {
		    model.AskName(Text(arguments));
		    const auto ship = std::ranges::find(m_screen.ships, Text(arguments), &ShipRow::shipId);
		    m_form["shipName"] = ship != m_screen.ships.end() ? ship->displayName : std::string{};
		    m_pData->Changed("form_shipName");
	    });
	act("renameShip", [this](ClientModel &model, Arguments) { model.RenameShip(m_form["shipName"]); });
	act("askSale", [](ClientModel &model, Arguments arguments) { model.AskSale(Text(arguments)); });
	act("sellShip", [](ClientModel &model, Arguments arguments) { model.SellShip(Text(arguments)); });
	act("treesOf", [](ClientModel &model, Arguments arguments) { model.ShowTreesOf(Text(arguments)); });
	act("queueProject",
	    [](ClientModel &model, Arguments arguments) { model.QueueProject(Text(arguments)); });
	act("cancelProject",
	    [](ClientModel &model, Arguments arguments) { model.CancelProject(Text(arguments)); });
	act("setDevelopment",
	    [](ClientModel &model, Arguments arguments) { model.SetDevelopment(Flag(arguments)); });
	act("adjustSpendingLimit", [](ClientModel &model, Arguments arguments)
	    { model.AdjustSpendingLimit(Number(arguments).value_or(0)); });

	// The freight screen's post form, sent only with every number whole, and a contract's actions.
	act("postFreight",
	    [this, number](ClientModel &model, Arguments)
	    {
		    std::uint64_t totes = 0;
		    std::int64_t fee = 0;
		    std::uint32_t bidDays = 0;
		    std::uint32_t deliveryDays = 0;
		    number("freightTotes", "manifest.freight.load", totes);
		    number("freightFee", "manifest.freight.mostFee", fee);
		    number("freightBidDays", "manifest.freight.bidDays", bidDays);
		    number("freightDeliveryDays", "manifest.freight.deliveryDays", deliveryDays);
		    if (m_badField.empty())
			    model.PostFreight(
			        m_form["freightItem"], m_form["freightDestination"], totes, fee, bidDays,
			        deliveryDays);
	    });
	act("cancelFreight",
	    [](ClientModel &model, Arguments arguments) { model.CancelFreight(Text(arguments)); });
	act("adjustFreightBid",
	    [](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (arguments.size() == kOperands)
			    model.AdjustFreightBid(Text(arguments), Number(arguments.subspan(1)).value_or(0));
	    });
	act("bidFreight",
	    [](ClientModel &model, Arguments arguments) { model.BidFreight(Text(arguments)); });
	act("withdrawFreight",
	    [](ClientModel &model, Arguments arguments) { model.WithdrawFreight(Text(arguments)); });
	act("collectFreight",
	    [](ClientModel &model, Arguments arguments) { model.CollectFreight(Text(arguments)); });
	act("deliverFreight",
	    [](ClientModel &model, Arguments arguments) { model.DeliverFreight(Text(arguments)); });
	act("abandonFreight",
	    [](ClientModel &model, Arguments arguments) { model.AbandonFreight(Text(arguments)); });
	act("boardParty",
	    [](ClientModel &model, Arguments arguments) { model.BoardParty(Text(arguments)); });
	act("putOffParty",
	    [](ClientModel &model, Arguments arguments) { model.PutOffParty(Text(arguments)); });
	act("buyReport", [](ClientModel &model, Arguments arguments) { model.BuyReport(Text(arguments)); });
	act("readReport",
	    [](ClientModel &model, Arguments arguments) { model.ReadReport(Text(arguments)); });
	act("adjustOperationBid",
	    [](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (arguments.size() == kOperands)
			    model.AdjustOperationBid(Text(arguments), Number(arguments.subspan(1)).value_or(0));
	    });
	act("bidOperation",
	    [](ClientModel &model, Arguments arguments) { model.BidOperation(Text(arguments)); });
	act("resetFines",
	    [](ClientModel &model, Arguments arguments) { model.ResetFines(Text(arguments)); });
	act("ban", [this](ClientModel &model, Arguments arguments)
	    { model.Ban(Text(arguments), m_form["banItem"], true); });
	act("allowGood",
	    [](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (arguments.size() == kOperands)
			    model.Ban(Text(arguments), Text(arguments.subspan(1)), false);
	    });
	act("forgive",
	    [](ClientModel &model, Arguments arguments)
	    {
		    constexpr std::size_t kOperands = 2;
		    if (arguments.size() == kOperands)
			    model.Forgive(Text(arguments), Text(arguments.subspan(1)));
	    });

	// The picker's, whose token is never shown in full (a password input) nor logged.
	data.BindEvent("addServer", [this](Arguments) { AddServer(); });
	data.BindEvent("removeServer", [this](Arguments arguments) { RemoveServer(Text(arguments)); });
	data.BindEvent("connectServer", [this](Arguments arguments) { Pick(Text(arguments)); });
	data.BindEvent("playHere", [this](Arguments) { PlayHere(); });
}


void ClientGame::AddServer()
{
	if (!m_picker || m_pUi == nullptr)
		return;
	try
	{
		m_picker->Add(
		    m_form["serverName"], m_form["serverEndpoint"], m_form["serverKey"], m_form["serverToken"]);
		ListServers(m_pUi->Strings().Text("manifest.servers.added"));
	}
	catch (const Refused &error)
	{
		Jettison::Core::Log(Jettison::Core::Severity::Warning, kClient, "{}", error.what());
		ListServers(m_pUi->Strings().Text(RefusalKey(error.Reason())));
	}
}


void ClientGame::RemoveServer(std::string_view endpoint)
{
	if (!m_picker || m_pUi == nullptr)
		return;
	try
	{
		m_picker->Remove(endpoint);
		ListServers(m_pUi->Strings().Text("manifest.servers.removed"));
	}
	catch (const Refused &error)
	{
		Jettison::Core::Log(Jettison::Core::Severity::Warning, kClient, "{}", error.what());
		ListServers(m_pUi->Strings().Text(RefusalKey(error.Reason())));
	}
}


void ClientGame::Pick(const std::string &endpoint)
{
	if (!m_picker || m_pUi == nullptr || m_pRemote != nullptr)
		return;
	try
	{
		m_pPicked = m_picker->Connect(endpoint);
	}
	catch (const Refused &error)
	{
		Jettison::Core::Log(Jettison::Core::Severity::Warning, kClient, "{}", error.what());
		ListServers(m_pUi->Strings().Text(RefusalKey(error.Reason())));
		return;
	}

	// The model over the connection is made at the next frame, as the first is; a lost one is dialled
	// again with the token the list holds by then.
	if (m_content)
		m_pPicked->Hold(*m_content);
	m_pRemote = m_pPicked.get();
	m_dial = [this, endpoint] { return m_picker->Connect(endpoint); };
	m_model.reset();
	m_connecting = true;
	ListServers(m_pUi->Strings().Format("manifest.servers.connecting", endpoint));
}


void ClientGame::TakePicked(Jettison::Sim::SimWorld &world)
{
	if (!m_connecting || !m_model)
		return;
	if (m_model->Connection()->Welcomed())
	{
		m_connecting = false;
		ListServers({});
		Show(kStart);
		return;
	}
	const std::optional<Jettison::Net::Reason> closed = m_model->Closed();
	if (!closed)
		return;

	// Refused before its welcome: the picker says why, and the world here is the player's again.
	const Jettison::Ui::StringTable &strings = m_pUi->Strings();
	const std::optional<std::string> refused = m_model->Refused();
	ListServers(
	    refused ? strings.Format("manifest.closed.content", *refused)
	            : strings.Text(ClosedKey(*closed)));
	DropPicked();
	Attach(world);
}


void ClientGame::DropPicked()
{
	m_connecting = false;
	m_model.reset();
	m_pRemote = nullptr;
	m_dial = {};
	m_pPicked.reset();
}


void ClientGame::PlayHere()
{
	// The model over the world here is made at the next frame, as the first is.
	if (m_connecting)
	{
		DropPicked();
		ListServers({});
	}
	Show(kStart);
}


void ClientGame::ListServers(std::string_view status)
{
	ServerScreen servers;
	if (m_picker)
		servers.servers = m_picker->Servers();
	servers.status = status;
	if (servers != m_servers && m_pData != nullptr)
	{
		m_servers = std::move(servers);
		m_pData->Changed("picker");
	}
}


void ClientGame::Attach(Jettison::Sim::SimWorld &world)
{
	if (m_pRemote != nullptr)
	{
		// The server's scenario over the content the shell holds, which the server has checked is its.
		ClientModel::Contents contents;
		if (m_pAssets != nullptr)
			contents = [this](std::string_view scenario)
			{
				Jettison::Sim::DefinitionRegistry definitions{*m_pAssets};
				return Content::LoadScenario(definitions, scenario);
			};
		m_model.emplace(
		    *m_pRemote,
		    [this]
		    {
			    // Held before the model first polls it, as the first connection is.
			    std::unique_ptr<Remote::Client> pRemote = m_dial();
			    if (m_content)
				    pRemote->Hold(*m_content);
			    return pRemote;
		    },
		    std::move(contents));
	}
	else
		m_model.emplace(world, Host::HostedServices(*m_pWorld));
	m_model->ChooseShip(m_shipKept);
	m_sortKeys.clear();
	if (m_pUi != nullptr)
		m_model->SortBy([this](const std::string &id) -> const std::string & { return SortKey(id); });
	Present();
}


void ClientGame::UpdateUi(Jettison::App::Shell &shell)
{
	// Reached through the shell, which waits for steps it takes beside the frame, before the Flights
	// go into a world it shows.
	Jettison::Sim::SimWorld &world = shell.World();
	if (!m_model)
		Attach(world);

	// The steps passed over are the world's own, which the shell's snapshots take again.
	if (m_model->FastForward(kFrameBudget) > 0)
		shell.Resync();
	m_model->Refresh();
	TakePicked(world);
	ShowPrediction(shell);
	Present();
	UpdateHelm(shell);
}


void ClientGame::ShowPrediction(Jettison::App::Shell &shell)
{
	std::shared_ptr<Prediction> pPrediction = m_model ? m_model->Predicting() : nullptr;
	if (pPrediction == m_pShown)
	{
		if (m_pShown && Changes(*m_pShown) != m_shownChanges)
		{
			m_shownChanges = Changes(*m_pShown);
			shell.Resync();
		}
		return;
	}

	// The steps hold the prediction, so its world lasts as long as the shell shows it.
	m_pShown = pPrediction;
	if (!pPrediction)
	{
		shell.Show(nullptr, {});
		return;
	}
	m_shownChanges = Changes(*pPrediction);
	Jettison::Sim::SimWorld &predicted = pPrediction->World();
	shell.Show(
	    &predicted,
	    Jettison::App::ShownSteps{
	        .seconds = [pPrediction, &shell](double /*realSeconds*/)
	        { return pPrediction->Seconds(shell.Alpha()); },
	        .step = [pPrediction] { pPrediction->Step(); }});
}


void ClientGame::UpdateHelm(Jettison::App::Shell &shell)
{
	// The windows' inputs are the helm's too, so the ship is not flown from under them.
	const std::string_view context = WindowShown(kGalaxy)  ? GalaxyPanel::kContext
	                                 : WindowShown(kFleet) ? FleetPanel::kContext
	                                 : WindowShown(kVideo) ? VideoPanel::kContext
	                                 : m_helm.held         ? PilotInput::kContext
	                                                       : std::string_view{};
	if (context != m_gameContext)
	{
		shell.SetGameContext(context);
		m_gameContext = context;
	}
	if (m_helm.held != m_helmHeld)
	{
		m_helmHeld = m_helm.held;
		if (m_pilotInput)
			m_pilotInput->ResetThrottle();
	}

	m_helmView.Update(shell, *m_model);
	const entt::registry &world = shell.World().Registry();
	entt::registry &scene = shell.Scene().Registry();
	CabinButtons &buttons = m_helmView.Buttons();
	for (const CabinPlace place : kPlaces)
		if (const std::optional<CabinPage> page = buttons.Down(scene, place))
			m_cabinScreens.Press(place, *page);
	m_cabinScreens.Update(
	    *m_pUi, scene, m_helmView.CabinModel(),
	    {.helm = m_helm,
	     .nearStation = [this](bool last) { return NearStation(m_model->View(), m_helm, last); },
	     .scope =
	         [this, &world](const Scope &last)
	     {
		     return ReadScope(
		         world, *m_model->Fleet(), m_model->ShipEntity(), m_model->StationEntity(), m_helm,
		         m_helmView.NearbyAt(world), last);
	     },
	     .map = [this](const MapReadings &last) { return ReadMap(*m_model, m_helm, last); },
	     .named = [this](const std::string &id) { return Named(id); }});
	buttons.Light(scene, m_cabinScreens.Pages(), m_cabinScreens.Chosen(), m_pointed);
	m_helmView.Lamps().Light(scene, m_controls.lamps, m_pointedLamps);
	if (const CabinThrow &lever = m_helmView.GearLever(); lever.In(scene))
		lever.Light(scene, m_helm.gear == "down", m_pointedGear);
	if (m_cabinScreens.Chosen() != m_controls.screens)
	{
		m_controls.screens = m_cabinScreens.Chosen();
		KeepControls();
	}
	PlaceMarks(shell);
}


void ClientGame::PollCabin(const Jettison::Input::InputSystem &input, Jettison::App::Shell &shell)
{
	entt::registry &scene = shell.Scene().Registry();
	for (const CabinPlace place : kPlaces)
		if (m_pilotInput->ScreenFlipped(input, place))
			PressCabin(scene, place, std::nullopt);
	if (!*m_pCursor)
		return;
	const std::optional<Jettison::Math::DRay> ray = CursorRay(scene);
	m_pointed = ray ? m_helmView.Buttons().Under(scene, *ray) : std::nullopt;
	if (m_pointed && input.WasPressedThisFrame(input.Action(kClickAction)))
		PressCabin(scene, m_pointed->screen, m_pointed->page);
}


std::optional<Jettison::Math::DRay> ClientGame::CursorRay(const entt::registry &scene) const
{
	if (m_pUi->WantsMouse())
		return std::nullopt;
	const Rml::Vector2i frame = m_pUi->Context().GetDimensions();
	return Jettison::Render::ScreenRay(
	    Jettison::Render::ActiveCameraView(scene), **m_pCursor, glm::dvec2{frame.x, frame.y});
}


void ClientGame::PollLamps(const Jettison::Input::InputSystem &input, entt::registry &scene)
{
	if (m_pilotInput->LampsToggled(input))
		TurnLamps(scene);
	if (!m_seated)
		m_pointedLamps = false;
	else if (*m_pCursor)
	{
		const std::optional<Jettison::Math::DRay> ray = CursorRay(scene);
		m_pointedLamps = ray && m_helmView.Lamps().Under(scene, *ray);
		if (m_pointedLamps && input.WasPressedThisFrame(input.Action(kClickAction)))
			TurnLamps(scene);
	}
}


void ClientGame::TurnLamps(entt::registry &scene)
{
	Control("lamps", 1);
	if (m_seated)
		m_helmView.Lamps().Throw(scene, m_controls.lamps);
}


void ClientGame::PollGear(const Jettison::Input::InputSystem &input, const entt::registry &scene)
{
	if (m_pilotInput->GearToggled(input))
		TurnGear();
	if (!m_seated)
		m_pointedGear = false;
	else if (*m_pCursor)
	{
		const std::optional<Jettison::Math::DRay> ray = CursorRay(scene);
		m_pointedGear = ray && m_helmView.GearLever().Under(scene, *ray);
		if (m_pointedGear && input.WasPressedThisFrame(input.Action(kClickAction)))
			TurnGear();
	}
}


void ClientGame::TurnGear()
{
	if (!m_helm.gear.empty())
		(void)m_model->Gear(!m_helm.gearOut);
}


void ClientGame::PressCabin(entt::registry &scene, CabinPlace place, std::optional<CabinPage> page)
{
	// A press before it that is not down yet is let through first, so that two quick ones are two
	// pages.
	CabinButtons &buttons = m_helmView.Buttons();
	if (const std::optional<CabinPage> before = buttons.Down(scene, place, true))
		m_cabinScreens.Press(place, *before);
	const CabinPage pressed = page.value_or(m_cabinScreens.Next(place));
	if (!buttons.Press(scene, {place, pressed}))
		m_cabinScreens.Press(place, pressed);
}


void ClientGame::PollInput(const Jettison::Input::InputSystem &input, Jettison::App::Shell &shell)
{
	HearBinding();
	if (m_treesAction && input.WasPressedThisFrame(*m_treesAction))
		TurnTrees();
	if (m_galaxyAction && input.WasPressedThisFrame(*m_galaxyAction))
		TurnWindow(kGalaxy);
	else if (m_fleetAction && input.WasPressedThisFrame(*m_fleetAction))
		TurnWindow(kFleet);
	const auto now = std::chrono::steady_clock::now();
	const double seconds =
	    m_polledAt
	        ? std::min(std::chrono::duration<double>(now - *m_polledAt).count(), kLongestFrameSeconds)
	        : 0.0;
	m_polledAt = now;
	if (WindowShown(kGalaxy) && m_galaxy.Poll(input, m_pUi->Context(), seconds))
		TurnWindow(kGalaxy);
	else if (WindowShown(kFleet) && m_fleet.Poll(input, m_pUi->Context()))
		TurnWindow(kFleet);
	else if (WindowShown(kVideo) && m_video.Poll(input, m_pUi->Context()))
		TurnWindow(kVideo);
	if (!m_model || !m_pilotInput || !m_helm.held)
		return;
	if (m_pilotInput->HudToggled(input))
		Control("hud", 1);
	if (m_hud.cabin)
		PollCabin(input, shell);
	else
		m_pointed.reset();
	PollLamps(input, shell.Scene().Registry());
	m_pointedGear = false;
	if (m_helm.autoDocking)
	{
		if (m_pilotInput->DockToggled(input) || m_pilotInput->TakesBack(input))
			(void)m_model->TakeBack();
		return;
	}
	if (m_pilotInput->DockToggled(input))
	{
		(void)m_model->AutoDock();
		return;
	}
	if (m_pilotInput->AssistToggled(input))
		m_assist = !m_assist;
	PollGear(input, shell.Scene().Registry());
	if (m_pilotInput->ViewToggled(input))
		m_helmView.TurnView();
	Jettison::Physics::FlightControls controls =
	    m_smokeControls ? *m_smokeControls : m_pilotInput->Read(input, seconds);
	controls.assist = m_assist;
	(void)m_model->Pilot(controls);
}


void ClientGame::Control(std::string_view name, int direction)
{
	if (AdjustHelmSetting(m_controls, name, direction))
		KeepControls();
}


void ClientGame::TypeControl(std::string name, std::string typed)
{
	m_typedControl.emplace(std::move(name), std::move(typed));
}


void ClientGame::EnterControl()
{
	const auto entered = std::exchange(m_typedControl, std::nullopt);
	if (!entered)
		return;
	if (TypeHelmSetting(m_controls, entered->first, entered->second))
		KeepControls();
	else
		m_pData->Changed("controls"); // Its box shows the setting again, not what was typed.
}


void ClientGame::TurnVolume(std::string_view bus, int direction)
{
	Jettison::Audio::AudioSystem *pAudio = m_pShell != nullptr ? m_pShell->Audio() : nullptr;
	const std::optional<Jettison::Audio::Bus> which = Jettison::Audio::BusFromName(bus);
	if (pAudio == nullptr || !which)
		return;
	const double step =
	    std::round(double{pAudio->BusVolume(*which)} * kVolumeSteps) + (direction > 0 ? 1.0 : -1.0);
	const double volume = std::clamp(step / kVolumeSteps, 0.0, 1.0);
	pAudio->SetBusVolume(*which, static_cast<float>(volume));
	m_pShell->UserSettings().SetNumber(std::format("audio.{}", bus), volume);
	SaveControls();
}


void ClientGame::PresentVolumes()
{
	const Jettison::Audio::AudioSystem *pAudio = m_pShell != nullptr ? m_pShell->Audio() : nullptr;
	if (pAudio == nullptr)
		return;
	for (const Jettison::Audio::Bus bus : Jettison::Audio::kBuses)
	{
		const std::string name{Jettison::Audio::BusName(bus)};
		const std::int64_t percent = std::lround(double{pAudio->BusVolume(bus)} * kPercent);
		if (std::exchange(m_volumes.at(name), percent) != percent)
			m_pData->Changed("volume_" + name);
	}
}


void ClientGame::KeepControls()
{
	m_pData->Changed("controls");
	if (m_pilotInput)
		m_pilotInput->SetSettings(m_controls);
	if (m_pShell != nullptr)
		WriteHelmSettings(m_pShell->UserSettings(), m_controls);
	SaveControls();
}


void ClientGame::SaveControls()
{
	if (m_pShell == nullptr)
		return;
	try
	{
		m_pShell->SaveSettings();
	}
	catch (const std::exception &error)
	{
		Jettison::Core::Log(
		    Jettison::Core::Severity::Warning, kClient, "The player's settings are not saved: {}",
		    error.what());
	}
}


void ClientGame::ListenFor(std::string_view control, std::string_view column)
{
	const auto found = std::ranges::find(kColumns, column, [](const auto &each) { return each.first; });
	const PlayerControl *pControl = FindControl(control);
	if (m_pInput == nullptr || pControl == nullptr || found == kColumns.end())
		return;
	m_pListening = pControl;
	m_listeningColumn = found->second;
	m_pChanged = nullptr;
	m_pInput->Listen();
}


void ClientGame::StopListening()
{
	if (m_pListening == nullptr)
		return;
	m_pListening = nullptr;
	m_pInput->StopListening();
}


void ClientGame::HearBinding()
{
	if (m_pListening == nullptr)
		return;
	if (!m_pUi->IsShown(Document(kControls)))
	{
		StopListening();
		return;
	}
	const std::optional<Jettison::Input::HeardInput> heard = m_pInput->TakeHeard();
	if (!heard)
		return;
	if (heard->input == Jettison::Input::Keys::Escape)
	{
		StopListening();
		return;
	}
	if (!Takes(*m_pListening, m_listeningColumn, *heard))
	{
		m_pInput->Listen();
		return;
	}
	m_lost = AssignInput(*m_pInput, *m_pListening, *heard);
	m_pChanged = std::exchange(m_pListening, nullptr);
	SaveControls();
}


void ClientGame::ResetBinding(std::string_view control)
{
	const PlayerControl *pControl = FindControl(control);
	if (m_pInput == nullptr || pControl == nullptr)
		return;
	StopListening();
	m_lost = ResetControl(*m_pInput, *pControl);
	m_pChanged = pControl;
	SaveControls();
}


void ClientGame::ResetBindings()
{
	if (m_pInput == nullptr)
		return;
	StopListening();
	ResetControls(*m_pInput);
	m_pChanged = nullptr;
	SaveControls();
}


void ClientGame::ListBindings()
{
	if (m_pInput == nullptr || m_shown != kControls)
		return;
	const Jettison::Ui::StringTable &strings = m_pUi->Strings();
	const auto name = [&](const PlayerControl &control)
	{
		return std::string{
		    strings.Text(std::format("manifest.controls.action.{}", ControlName(control, m_controls)))};
	};
	const auto cell = [&](const PlayerControl &control, InputColumn column) -> std::string
	{
		if (&control == m_pListening && column == m_listeningColumn)
		{
			// A button control takes no stick.
			const auto found =
			    std::ranges::find(kColumns, column, [](const auto &each) { return each.second; });
			const bool button = control.direction == 0 && column != InputColumn::Keyboard;
			return std::string{strings.Text(
			    std::format("manifest.controls.press.{}", button ? "button" : found->first))};
		}
		const auto inputs = InputsOf(*m_pInput, control, column);
		if (inputs.empty())
			return "-";
		return Jettison::Core::Join(
		    inputs, ", ", [&](const auto &input) { return Jettison::Ui::InputName(strings, input); });
	};
	BindingScreen screen;
	const PlayerControl *pLast = nullptr;
	for (const PlayerControl &control : Controls())
	{
		if (pLast == nullptr || pLast->group != control.group)
			screen.groups.push_back(
			    {std::string{strings.Text(
			         std::format(
			             "manifest.controls.group.{}",
			             kGroupNames[static_cast<std::size_t>(control.group)]))},
			     {}});
		pLast = &control;
		BindingRow row;
		row.id = control.id;
		row.name = name(control);
		row.keyboard = cell(control, InputColumn::Keyboard);
		row.gamepad = cell(control, InputColumn::Gamepad);
		row.joystick = cell(control, InputColumn::Joystick);
		row.listening = &control == m_pListening;
		if (&control == m_pChanged && !m_lost.empty())
			row.note = strings.Format(
			    "manifest.controls.taken",
			    Jettison::Core::Join(
			        m_lost, ", ", [&](const PlayerControl *pLost) { return name(*pLost); }));
		screen.groups.back().rows.push_back(std::move(row));
	}
	if (screen != m_bindings)
	{
		m_bindings = std::move(screen);
		m_pData->Changed("bindings");
	}
}


void ClientGame::RegisterFrame(Jettison::Ecs::Scheduler &frame, Jettison::App::Shell &shell)
{
	frame.Register(
	    {"manifest.thrusters",
	     Jettison::Ecs::TickPhase::Sync,
	     Jettison::Ecs::Access::Of<>()
	         .Writing<
	             Jettison::Scene::ParticleEmitterComponent, Jettison::Scene::MeshComponent,
	             Jettison::Scene::ScreensComponent>(),
	     {"sim.sync"},
	     [this, &shell](entt::registry &scene, double deltaTime)
	     {
		     m_helmView.Animate(scene, shell.World().Registry(), deltaTime);
		     m_cabinScreens.Animate(scene, deltaTime);
	     }});

	// Where the listener is once every camera has moved, and before the shell plays the scene's sounds.
	// It makes and destroys entities, so it declares no access.
	frame.Register(
	    {"manifest.sounds",
	     Jettison::Ecs::TickPhase::Presentation,
	     {},
	     {"camera.sequence"},
	     [this, &shell](entt::registry &scene, double deltaTime)
	     {
		     const entt::entity ship = m_helmView.Flown();
		     const entt::registry &world = shell.World().Registry();
		     const Manifest::Travel::Fleet *pFleet = m_model ? m_model->Fleet() : nullptr;
		     m_shipSounds.Update(
		         scene, Jettison::Render::ActiveCameraView(scene).position,
		         pFleet != nullptr && world.valid(ship)
		             ? std::optional{m_shipSounds.Listen(world, pFleet->Physics(), ship, m_helm)}
		             : std::nullopt,
		         deltaTime);
	     },
	     {"audio.update"}});
}


void ClientGame::SceneUnloading(Jettison::App::Shell & /*shell*/)
{
	m_helmView.Forget();
	m_shipSounds.Forget();
}


void ClientGame::Present()
{
	if (!m_model || m_pUi == nullptr)
		return;
	m_model->WatchMarket(m_shown == kMarket || m_shown == kFreight);
	m_model->WatchRoutes(
	    m_shown == kTravel || m_shown == kGalaxy || (m_shown == kMarket && m_marketTab == "tenders"));
	m_model->WatchRegions(m_shown == kRegions);
	m_model->WatchTrees(m_treesShown);
	Screen screen = m_model->View();
	if (!screen.provisioned)
	{
		screen.principal = m_form["name"];
		screen.companyName = m_form["company"];
	}
	const auto held = m_held.find("targetSystem");
	if (const auto target = std::ranges::find(
	        screen.systems, held != m_held.end() ? held->second : m_form["targetSystem"],
	        &SystemRow::systemId);
	    target != screen.systems.end())
		screen.targetJumpPoints = target->jumpPoints;
	KeepChoices(screen);
	for (VenueRow &venue : screen.venues)
		if (const auto typed = m_denyIds.find(venue.venueId); typed != m_denyIds.end())
			venue.denyId = typed->second;
	const Jettison::Ui::StringTable &strings = m_pUi->Strings();
	for (MarkRow &mark : screen.marks)
		mark.reason =
		    strings.Format(std::format("manifest.social.mark.{}", mark.conduct), Named(mark.otherId));

	// Kept on each document, since a language chosen reads them all again (manifest.rcss).
	for (int at = 0; at < m_pUi->Context().GetNumDocuments(); ++at)
		m_pUi->Context().GetDocument(at)->SetClass("unspaced", strings.Language() == kUnspaced);
	for (RouteGroup &group : screen.routes)
		for (RouteRow &route : group.venues)
			if (!route.refusal.empty())
				route.reason = strings.Text(RefusalKey(route.refusal));
	if (const std::optional<std::string> refused = m_model->Refused())
		screen.status = strings.Format("manifest.closed.content", *refused);
	else if (m_model->Reconnecting())
		screen.status = strings.Text("manifest.reconnecting");
	else if (const std::optional<Jettison::Net::Reason> closed = m_model->Closed())
		screen.status = strings.Text(ClosedKey(*closed));
	else if (!m_badField.empty())
		screen.status = strings.Format("manifest.freight.wholeNumber", strings.Text(m_badField));
	else if (m_model->Waiting())
		screen.status = strings.Text("manifest.result.waiting");
	else if (const std::optional<Command::Result> result = m_model->LastResult())
	{
		const std::string key = std::format("manifest.result.{}", Jettison::Reflect::EnumName(*result));
		// The bound a name is refused at is the rule's, not the table's.
		screen.status = *result == Command::Result::NameTooLong
		                    ? strings.Format(key, Company::kMaxNameCodePoints)
		                    : strings.Text(key);
	}

	// A ship named anew shows so at once in the rows that have its ID alone.
	const bool renamed = m_names != m_model->GivenNames();
	if (renamed)
	{
		m_names = m_model->GivenNames();
		m_sortKeys.clear();
	}
	if (screen != m_screen || renamed)
	{
		m_screen = std::move(screen);
		m_pData->Changed("screen");
	}

	ListBindings();
	PresentTrees();
	PresentFleet();
	PresentGalaxy();
	PresentVideo();
	PresentVolumes();

	// The start screen gives way to the company's once the player has a company.
	if (m_screen.provisioned && m_shown == kStart)
		Show(kCompany);
	const auto show = [this](std::string_view panel, bool shown)
	{
		if (shown == m_pUi->IsShown(Document(panel)))
			return;
		if (shown)
			m_pUi->Show(Document(panel));
		else
			m_pUi->Hide(Document(panel));
	};

	// The skill trees and the windows are shown alone.
	const bool covered = m_treesShown || WindowShown();
	const ShipRow *pShip = ChosenShip(m_screen);
	show(kFlight, !covered && pShip != nullptr && pShip->underWay);

	// The helm's HUD, while the player holds a helm.
	HelmReadout readout = m_model->Readout();
	if (m_pilotInput)
	{
		// The throttle held as the docks take the ship is not the pilot's when they give it back.
		if (readout.autoDocking && !m_helm.autoDocking)
			m_pilotInput->ResetThrottle();
		readout.throttle = std::lround(m_pilotInput->Throttle() * kPercent);
	}
	readout.engineWarmth = m_helmView.EngineWarmth();
	if (readout != m_helm)
	{
		m_helm = std::move(readout);
		m_pData->Changed("helm");
	}
	if (m_helm.held != m_viewClear)
	{
		// The screen shown gives way to the view, which it would cover, until the helm is left: under
		// the skill trees, once they are closed.
		m_viewClear = m_helm.held;
		if (m_treesShown)
			m_underTrees = !m_viewClear;
		else
			show(m_shown, !m_viewClear);
	}
	show(kHelm, m_helm.held && !m_treesShown && !WindowShown());

	// The HUD, unless a screen is over the view: the panel has the readings then, and with the HUD off,
	// but in a cabin whose screens have them.
	const bool clear = m_helm.held && !m_treesShown && !m_pUi->IsShown(Document(m_shown));
	const bool hud = clear && m_controls.hud;
	m_seated = clear && m_helmView.View() == kCockpitView;
	const bool cabin = m_seated && m_helmView.CabinModel() != entt::null;
	if (hud == m_hud.on && cabin == m_hud.cabin)
		return;
	m_hud = {};
	m_hud.on = hud;
	m_hud.cabin = cabin;
	m_pData->Changed("hud");
	if (hud)
		m_pUi->Show(Document(kHud));
	else
		m_pUi->Hide(Document(kHud));
}


std::string ClientGame::Named(const std::string &id) const
{
	return NameOf(m_pUi->Strings(), id, m_model ? m_model->GivenName(id) : std::string_view{});
}


std::string ClientGame::Shown(const std::string &id) const
{
	const std::optional<int> score = m_model ? m_model->ScoreBeside(id) : std::nullopt;
	return score ? m_pUi->Strings().Format("manifest.social.beside", Named(id), *score) : Named(id);
}


const std::string &ClientGame::SortKey(const std::string &id)
{
	if (const std::string &language = m_pUi->Strings().Language(); language != m_sortLanguage)
	{
		m_sortKeys.clear();
		m_sortLanguage = language;
	}
	const auto [key, added] = m_sortKeys.try_emplace(id);
	if (added)
		key->second = SortKeyOf(Named(id));
	return key->second;
}


void ClientGame::Forget(std::initializer_list<std::string_view> fields)
{
	for (const std::string_view field : fields)
		if (const auto held = m_form.find(field); held != m_form.end() && !held->second.empty())
		{
			held->second.clear();
			m_pData->Changed(std::format("form_{}", field));
		}
}


void ClientGame::KeepChoices(const Screen &screen)
{
	for (auto &[field, value] : std::exchange(m_held, {}))
	{
		m_form[field] = std::move(value);
		m_pData->Changed(std::format("form_{}", field));
	}
	const auto keep = [this](std::string_view field, const auto &now, const auto &before, auto id)
	{
		const std::string &value = m_form.find(field)->second;
		if (value.empty() || std::ranges::equal(now, before, {}, id, id))
			return;
		if (std::ranges::find(now, value, id) != now.end())
			m_held.emplace(field, value);
		Forget({field});
	};
	keep("forwardItem", screen.goods, m_screen.goods, &GoodRow::itemId);
	keep("freightItem", screen.goods, m_screen.goods, &GoodRow::itemId);
	keep("banItem", screen.bannable, m_screen.bannable, std::identity{});
	keep("freightDestination", screen.reports, m_screen.reports, &ReportRow::venueId);
	keep("jumpPoint", screen.jumpPoints, m_screen.jumpPoints, std::identity{});
	keep("targetJumpPoint", screen.targetJumpPoints, m_screen.targetJumpPoints, std::identity{});
	keep("targetSystem", screen.systems, m_screen.systems, &SystemRow::systemId);
	if (screen.companies != m_screen.companies)
		m_denyIds.clear();
}


void ClientGame::PlaceMarks(Jettison::App::Shell &shell)
{
	if (!m_hud.on)
		return;
	const entt::registry &scene = shell.Scene().Registry();
	const entt::entity camera = shell.ActiveCamera();
	HudView placed;
	placed.on = true;
	placed.cabin = m_hud.cabin;
	const auto *pose = scene.try_get<Jettison::Scene::CameraPoseComponent>(camera);
	const auto *pilot = scene.try_get<Jettison::Scene::PilotCameraComponent>(camera);
	if (pose != nullptr && pilot != nullptr)
	{
		const double fov = Jettison::Scene::CameraOf(scene, camera).verticalFovDegrees;
		const Rml::Context &context = m_pUi->Context();
		const Rml::Vector2i size = context.GetDimensions();
		const double dp = context.GetDensityIndependentPixelRatio();
		HudFrame frame{
		    .size = {size.x, size.y},
		    .tanHalfFov = std::tan(glm::radians(fov) / 2.0),
		    .margin = kMarkMargin * dp,
		    .side = kArrowSide * dp,
		    .top = kArrowTop * dp,
		    .bottom = kArrowBottom * dp};
		const glm::dquat toCamera = glm::conjugate(pose->orientation);
		if (m_hud.cabin)
		{
			// The ship as it is shown: its nose, and its dash, which no mark is drawn over.
			const auto &ship =
			    scene.get<Jettison::Scene::WorldTransformComponent>(m_helmView.CabinModel()).matrix;
			const glm::dquat turned = glm::normalize(glm::quat_cast(glm::dmat3{ship}));
			frame.top = kGlassTop * dp;
			frame.bottom = kGlassBottom * dp;
			frame.dash = DashUnder(
			    m_helmView.Cameras().sillPitch, glm::conjugate(turned) * pose->orientation, frame);
			placed.nose =
			    PlaceMark(toCamera * (turned * glm::dvec3{0.0, 0.0, -1.0}), frame, m_hud.nose);
		}

		// The berth where the station is shown, between its steps.
		const auto *station =
		    scene.valid(pilot->frame)
		        ? scene.try_get<Jettison::Scene::WorldTransformComponent>(pilot->frame)
		        : nullptr;
		if (m_helm.berth && m_helm.flown && station != nullptr)
			placed.berth = PlaceMark(
			    toCamera *
			        (glm::dvec3{station->matrix * glm::dvec4{m_helm.berthAt, 1.0}} - pose->position),
			    frame, m_hud.berth);
		else if (m_helm.station && m_helm.flown && station != nullptr)
			placed.waypoint = PlaceMark(
			    toCamera * (glm::dvec3{station->matrix[3]} - pose->position), frame, m_hud.waypoint);

		frame.side += kArrowApart * dp;
		frame.top += kArrowApart * dp;
		frame.bottom += kArrowApart * dp;
		if (MarksDrift(m_helm.speed, m_hud.drift.shown))
			placed.drift = PlaceMark(toCamera * m_helm.drift, frame, m_hud.drift);
	}
	if (placed == m_hud)
		return;
	m_hud = placed;
	m_pData->Changed("hud");
}


void ClientGame::TurnScreen()
{
	if (m_pUi->IsShown(Document(m_shown)))
		m_pUi->Hide(Document(m_shown));
	else
		m_pUi->Show(Document(m_shown));
}


void ClientGame::TurnTrees()
{
	// Over the start screen and the server picker there is no company to have a tree.
	if (m_pUi == nullptr ||
	    (!m_treesShown && (!m_screen.provisioned || m_shown == kStart || m_shown == kServers)))
		return;
	if (m_treesShown)
	{
		m_pUi->Hide(Document(kTrees));
		if (m_underTrees)
			m_pUi->Show(Document(m_shown));
	}
	else
	{
		m_underTrees = m_pUi->IsShown(Document(m_shown));
		m_pUi->Hide(Document(m_shown));
		m_pUi->Show(Document(kTrees));
	}
	m_treesShown = !m_treesShown;
	if (m_model)
		m_model->WatchTrees(m_treesShown);
}


bool ClientGame::WindowShown(std::string_view window) const
{
	return m_pUi != nullptr && m_shown == window && !m_treesShown && m_pUi->IsShown(Document(window));
}


bool ClientGame::WindowShown() const
{
	return IsWindow(m_shown) && WindowShown(m_shown);
}


void ClientGame::TurnWindow(std::string_view window)
{
	// Only the video settings are for a player with no company yet.
	if (m_pUi == nullptr ||
	    (window != kVideo && (!m_screen.provisioned || m_shown == kStart || m_shown == kServers)))
		return;
	if (!WindowShown(window))
		Show(window);
	else if (m_helm.held)
		TurnScreen();
	else
		Show(m_underWindow);
}


Rml::ElementDocument *ClientGame::DocumentOf(std::string_view screen)
{
	const std::string source = ScreenPath(screen);
	Rml::Context &context = m_pUi->Context();
	for (int at = 0; at < context.GetNumDocuments(); ++at)
		if (Rml::ElementDocument *pDocument = context.GetDocument(at);
		    pDocument->GetSourceURL() == source)
			return pDocument;
	return nullptr;
}


void ClientGame::PresentGalaxy()
{
	if (Rml::ElementDocument *pDocument = WindowShown(kGalaxy) ? DocumentOf(kGalaxy) : nullptr)
		m_galaxy.Present(
		    *pDocument, m_model->Map(), m_screen, m_pUi->Strings().Language(),
		    [this](const std::string &id) { return Named(id); });
}


void ClientGame::PresentFleet()
{
	if (m_model->ShipId() != m_shipKept)
	{
		m_shipKept = m_model->ShipId();
		if (m_pShell != nullptr)
			m_pShell->UserSettings().Set(kShipSetting, m_shipKept);
		SaveControls();
	}
	FleetScreen fleet = m_model->Ships();
	fleet.large = Large();
	m_fleet.Present(std::move(fleet));
	if (Rml::ElementDocument *pDocument = WindowShown(kFleet) ? DocumentOf(kFleet) : nullptr)
		m_fleet.KeepFocus(*pDocument);
}


void ClientGame::PresentVideo()
{
	if (m_pShell != nullptr)
		m_video.Present(
		    *m_pShell, m_pUi->Strings(), WindowShown(kVideo) ? DocumentOf(kVideo) : nullptr, Large(),
		    VideoPanel::Clock::now());
}


bool ClientGame::Large() const
{
	const Rml::Context &context = m_pUi->Context();
	return static_cast<float>(context.GetDimensions().y) >=
	       kLargeHeight * context.GetDensityIndependentPixelRatio();
}


void ClientGame::PresentTrees()
{
	if (!m_treesShown)
		return;
	TreeScreen trees = m_model->Trees();
	const Rml::Context &context = m_pUi->Context();
	const Rml::Vector2f frame =
	    Rml::Vector2f{context.GetDimensions()} / context.GetDensityIndependentPixelRatio();
	const Rml::Vector2f room = frame - Rml::Vector2f{kBesideTree, kAboutTreeHeight};
	const auto columns = static_cast<float>(std::max(trees.columns, 1));
	const auto rows = static_cast<float>(std::max(trees.rows, 1));
	const float fits = std::min(room.x / (columns * kTreeColumn), room.y / (rows * kTreeRow));
	const float scale = std::clamp(std::floor(fits / kScaleStep) * kScaleStep, 1.0f, kMostScale);
	trees.large = scale >= kLargeScale;
	trees.textSize = scale * kTreeText;
	trees.columnWidth =
	    std::clamp(room.x / columns, scale * kTreeColumn, scale * kTreeColumn * kMostColumnStretch);
	trees.gap = scale * kTreeGap;
	trees.rowHeight = std::clamp(room.y / rows, scale * kTreeRow, scale * kTreeRow * kMostRowStretch);
	trees.middle = scale * kTreeMiddle;
	const Jettison::Ui::StringTable &strings = m_pUi->Strings();

	// The language's name for the item, or the content's own for one its tables lack.
	const auto named = [&strings](std::string_view id, std::string &name)
	{ name = NameOf(strings, id, name); };
	for (TreeSubject &subject : trees.subjects)
		named(subject.id, subject.name);
	for (TreeNode &node : trees.nodes)
	{
		named(node.id, node.name);
		node.picture = PictureOf(node);
		node.initials = InitialsOf(node.name);
	}
	TreeDetail &detail = trees.detail;
	named(detail.id, detail.name);
	if (const auto about = strings.Find(std::format("manifest.trees.about.{}", detail.id)))
		detail.about = *about;
	for (TreeNeed &need : detail.needs)
	{
		named(need.id, need.name);
		for (std::string other : need.others)
		{
			named(std::string{other}, other);
			need.name += " / " + other;
		}
	}
	for (TreeProject &project : trees.queue)
		named(project.itemId, project.name);

	// How many credits short is said by itself, in the language's number.
	std::erase(detail.refusals, "credits");
	for (std::string &refusal : detail.refusals)
		refusal = strings.Text(std::format("manifest.trees.refused.{}", refusal));
	const auto worded = [&strings](auto &rows)
	{
		for (auto &row : rows)
			for (std::string &refusal : row.refusals)
				refusal = strings.Text(std::format("manifest.trees.yard.refused.{}", refusal));
	};
	worded(detail.hulls);
	worded(detail.ships);

	// Put in the field once for each ship bought, and not over what the player has typed since.
	if (!detail.newName.empty() && detail.newName != m_newShipName)
	{
		m_newShipName = detail.newName;
		m_form["newShip"] = detail.newName;
		m_pData->Changed("form_newShip");
	}
	if (trees == m_trees)
		return;
	m_trees = std::move(trees);
	m_pData->Changed("trees");
}


std::string ClientGame::PictureOf(const TreeNode &node)
{
	if (m_pAssets == nullptr)
		return {};
	std::string picture =
	    std::format("icons/{}-{}.png", node.id, node.rank >= node.ranks ? "full" : "start");
	const auto [known, added] = m_pictures.try_emplace(picture, false);
	if (added)
		known->second = m_pAssets->Exists("ui/manifest/" + picture);
	return known->second ? picture : std::string{};
}


void ClientGame::Show(std::string_view screen)
{
	if (m_pUi == nullptr || !m_documents.contains(screen) || IsPanel(screen))
		return;
	if (screen == kTrees)
	{
		if (!m_treesShown)
			TurnTrees();
		return;
	}
	if (screen == kServers)
	{
		if (!m_picker || (m_pRemote != nullptr && !m_connecting))
			return;
	}
	else if (screen != kStart && screen != kControls && screen != kVideo && !m_screen.provisioned)
		screen = kStart;
	else if (screen == kAdmin)
	{
		if (!m_model || !m_screen.admin)
			return;
		m_model->Accounts("list");
	}

	// From one window to another, the screen under both is the same.
	if (IsWindow(screen) && !IsWindow(m_shown))
		m_underWindow = m_shown;
	for (const auto &[name, document] : m_documents)
		if (!IsPanel(name) && name != screen)
			m_pUi->Hide(document);
	m_pUi->Show(Document(screen));
	m_shown = screen;
	m_treesShown = false;
}


void ClientGame::AddCommands(Jettison::Console::Console &console, Jettison::App::Shell & /*shell*/)
{
	console.RegisterCommand(
	    "screen", ScreenUsage() + ": show a screen of the client's",
	    [this](Jettison::Console::Console &, std::span<const std::string> arguments)
	    {
		    if (arguments.size() != 1 || !m_documents.contains(arguments.front()))
			    throw std::runtime_error{"usage: " + ScreenUsage()};
		    Show(arguments.front());
	    });
	console.RegisterCommand(
	    "press",
	    "press <element>: click an element of the screen shown, the flight panel or the helm's",
	    [this](Jettison::Console::Console &, std::span<const std::string> arguments)
	    {
		    if (arguments.size() != 1 || !Press(arguments.front()))
			    throw std::runtime_error{"usage: press <element of the screen shown>"};
	    });
	console.RegisterCommand(
	    "read",
	    "read <element>: log what an element of the screen shown, the flight panel or the helm's holds",
	    [this](Jettison::Console::Console &, std::span<const std::string> arguments)
	    {
		    if (arguments.size() != 1 || m_pUi == nullptr)
			    throw std::runtime_error{"usage: read <element of the screen shown>"};
		    const std::string_view shown = m_treesShown ? kTrees : std::string_view{m_shown};
		    std::string text = m_pUi->ElementText(Document(shown), arguments.front());
		    for (const std::string_view panel : kPanels)
			    if (text.empty() && m_pUi->IsShown(Document(panel)))
				    text = m_pUi->ElementText(Document(panel), arguments.front());
		    Jettison::Core::Log(
		        Jettison::Core::Severity::Info, kClient, "{} {}: {}", shown, arguments.front(), text);
	    });
	console.RegisterCommand(
	    "camera",
	    "camera view <name>: see the ship flown by a view of its own; camera pan <degrees a second>: "
	    "pan a "
	    "fixed view, either way, 0 to hold it; camera: list the views",
	    [this](Jettison::Console::Console &, std::span<const std::string> arguments)
	    { Camera(arguments); });
	console.RegisterCommand(
	    "fly",
	    "fly <ahead> [right] [up] [pitch] [yaw] [roll]: hold the helm's controls so, each -1 to 1; fly "
	    "off: give them back to the pilot's inputs",
	    [this](Jettison::Console::Console &, std::span<const std::string> arguments)
	    { FlyBy(arguments); });
	console.RegisterCommand(
	    "cabin",
	    "cabin <left|centre|right> <page|next>: press the button of a page, or of the next, on a "
	    "screen "
	    "of the cabin; cabin lamps: turn its lamps on or off by their switch; cabin gear: throw the "
	    "landing gear's lever; cabin point "
	    "<left|centre|right> <page>, or cabin point lamps: point at a button or the switch, as the "
	    "cursor does",
	    [this](Jettison::Console::Console &, std::span<const std::string> arguments)
	    {
		    const bool points = !arguments.empty() && arguments.front() == "point";
		    if (points)
			    arguments = arguments.subspan(1);
		    if (arguments.size() == 1 && arguments.front() == "lamps")
		    {
			    if (m_pShell == nullptr || !m_helm.held)
				    throw std::runtime_error{"cabin: no helm is held"};
			    if (points)
				    m_pointedLamps = true;
			    else
				    TurnLamps(m_pShell->Scene().Registry());
			    return;
		    }
		    if (arguments.size() == 1 && arguments.front() == "gear" && !points)
		    {
			    if (!m_helm.held)
				    throw std::runtime_error{"cabin: no helm is held"};
			    TurnGear();
			    return;
		    }
		    const bool named = arguments.size() == 2;
		    const auto place = named ? FindPlace(arguments[0]) : std::nullopt;
		    const auto page = named ? FindPage(arguments[1]) : std::nullopt;
		    if (m_pShell == nullptr || !place || (!page && (points || arguments[1] != "next")))
			    throw std::runtime_error{"usage: cabin <left|centre|right> <page|next>, cabin lamps, "
			                             "cabin gear, cabin point "
			                             "<left|centre|right> <page>, or cabin point lamps"};
		    if (!m_hud.cabin)
			    throw std::runtime_error{"cabin: no screens of a cabin are in view"};
		    if (points)
			    m_pointed = {*place, *page};
		    else
			    PressCabin(m_pShell->Scene().Registry(), *place, page);
	    });
	console.RegisterCommand(
	    "found",
	    "found <company name> <ship name>: name your company and its ship and start trading, as the "
	    "start screen does",
	    [this](Jettison::Console::Console &, std::span<const std::string> arguments)
	    {
		    if (arguments.size() != 2)
			    throw std::runtime_error{
			        "usage: found <company name> <ship name>, each in double quotes for spaces"};
		    if (!m_model)
			    throw std::runtime_error{"found: the game has not started yet"};
		    m_form["company"] = arguments[0];
		    m_form["ship"] = arguments[1];
		    m_pData->Changed("form_company");
		    m_pData->Changed("form_ship");
		    const Command::Receipt receipt =
		        m_model->Provision(m_form["name"], m_form["company"], m_form["ship"]);
		    if (receipt.status == Command::Receipt::Status::Refused)
			    throw std::runtime_error{
			        std::format("found: refused, {}", Jettison::Reflect::EnumName(receipt.result))};
		    Present();
	    });
}


void ClientGame::FlyBy(std::span<const std::string> arguments)
{
	std::array<float, 6> demands{};
	if (arguments.size() == 1 && arguments.front() == "off")
	{
		m_smokeControls.reset();
		return;
	}
	if (arguments.empty() || arguments.size() > demands.size())
		throw std::runtime_error{"usage: fly <ahead> [right] [up] [pitch] [yaw] [roll], or fly off"};
	for (std::size_t each = 0; each < arguments.size(); ++each)
	{
		const std::optional<float> demand = Jettison::Core::ParseNumber<float>(arguments[each]);
		if (!demand || !(std::abs(*demand) <= 1.0f))
			throw std::runtime_error{
			    std::format("fly: '{}' is not a demand of -1 to 1", arguments[each])};
		demands[each] = *demand;
	}
	const auto [ahead, right, up, pitch, yaw, roll] = demands;
	m_smokeControls =
	    Jettison::Physics::FlightControls{.linear = {right, up, -ahead}, .angular = {pitch, yaw, roll}};
}


void ClientGame::Camera(std::span<const std::string> arguments)
{
	std::string views = std::format("{}, {}", kFollowView, kCockpitView);
	for (const FixedView &view : m_helmView.Cameras().views)
		views += ", " + view.name;
	if (arguments.empty())
	{
		Jettison::Core::Log(
		    Jettison::Core::Severity::Info, kClient, "camera: {}, of {}", m_helmView.View(), views);
		return;
	}
	if (arguments.size() == 2 && arguments[0] == "view")
	{
		if (!m_helmView.SetView(arguments[1]))
			throw std::runtime_error{std::format("camera: no view '{}', of {}", arguments[1], views)};
		return;
	}
	const std::optional<double> degrees = arguments.size() == 2 && arguments[0] == "pan"
	                                          ? Jettison::Core::ParseNumber<double>(arguments[1])
	                                          : std::nullopt;
	if (!degrees || !std::isfinite(*degrees))
		throw std::runtime_error{"usage: camera [view <name> | pan <degrees a second>]"};
	if (!m_helmView.SetPan(*degrees))
		throw std::runtime_error{std::format("camera: the {} view does not pan", m_helmView.View())};
}


bool ClientGame::Press(std::string_view element)
{
	if (m_pUi == nullptr)
		return false;
	const auto clicked = [&](std::string_view screen)
	{
		Rml::ElementDocument *pDocument = DocumentOf(screen);
		const Rml::Element *pElement =
		    pDocument != nullptr ? pDocument->GetElementById(std::string{element}) : nullptr;
		return pElement != nullptr && pElement->IsVisible(true) &&
		       m_pUi->Click(Document(screen), element);
	};
	return clicked(m_treesShown ? kTrees : std::string_view{m_shown}) || clicked(kFlight) ||
	       clicked(kHelm);
}


void ClientGame::WriteSave(Jettison::Sim::SaveGame &save, Jettison::App::Shell &shell)
{
	if (m_pRemote != nullptr)
		throw std::runtime_error{kServersWorld};
	if (!m_model)
		Attach(shell.World());
	save.AddSection(std::string{kSaveSection}, WriteState(m_model->State()));
	save.info.details.push_back({std::string{kPlayerDetail}, m_model->Principal()});
}


void ClientGame::ReadSave(const Jettison::Sim::SaveGame &save, Jettison::App::Shell & /*shell*/)
{
	if (m_pRemote != nullptr)
		throw std::runtime_error{kServersWorld};
	const Jettison::Sim::SaveSection *section = save.FindSection(kSaveSection);
	if (section == nullptr)
		throw std::runtime_error{"the save is not the Manifest client's: it has no Manifest.Client"};
	m_loading = ReadState(section->data);
}


void ClientGame::Loaded(Jettison::App::Shell &shell)
{
	// Made again, so nothing of the world before it, an edit not yet sent or a landing under way, is
	// taken into the one loaded.
	m_model.reset();
	Attach(shell.World());
	if (m_loading)
		m_model->Restore(*std::exchange(m_loading, std::nullopt));
	Present();
	Show(m_screen.provisioned ? kCompany : kStart);
}


void ClientGame::DriveSmoke(Jettison::App::SmokeActions &actions, Jettison::App::Shell &shell)
{
	// The piloting stages fly the ship by hand, with no pilot's hands to read (SmokeFlies).
	actions.pilot = [this](bool cockpit)
	{
		if (!m_model || m_pRemote != nullptr)
			return false;
		(void)m_helmView.SetView(cockpit ? kCockpitView : kFollowView);
		m_smokeLands = cockpit;
		m_smokeFrom.reset();
		return true;
	};
	actions.piloting = [this, &shell] { return SmokeFlies(shell); };

	// The market's cheapest good offered, by its row: the first by name may cost more than a founder
	// has.
	const auto cheapest = [this]
	{
		const auto cost = [](const GoodRow &good)
		{ return good.askRaw > 0 ? good.askRaw : std::numeric_limits<std::int64_t>::max(); };
		return std::ranges::min_element(m_screen.goods, {}, cost) - m_screen.goods.begin();
	};

	// Provisioning, if the piloting stages have not, then a tote bought of the cheapest good at its
	// ask: each pressed as the player would, and waited for until its step has answered and a frame has
	// shown it.
	actions.gameUi = [this, &shell, cheapest]() -> std::optional<bool>
	{
		if (m_pUi == nullptr)
			return std::nullopt;
		if (!m_model)
			Attach(shell.World());
		m_smokeFrames = 0;
		if (m_screen.provisioned)
		{
			m_smokePresses = 1;
			Show(kMarket);
			return Press(std::format("buy-{}", cheapest()));
		}
		Show(kStart);
		if (m_pUi->ElementText(Document(kStart), "provision").empty())
			return false;
		m_smokePresses = 2;
		return Press("provision");
	};
	actions.gameUiWaiting = [this, cheapest]
	{
		if (!m_model || m_model->Waiting() || ++m_smokeFrames < kSmokeSettleFrames)
			return true;
		if (--m_smokePresses == 0)
			return false;
		Show(kMarket);
		m_smokeFrames = 0;
		return Press(std::format("buy-{}", cheapest()));
	};
	actions.gameUiAnswered = [this, cheapest]
	{
		const std::string held =
		    m_pUi->ElementText(Document(kMarket), std::format("held-{}", cheapest()));
		Jettison::Core::Log(
		    Jettison::Core::Severity::Info, kClient, "The render test's purchase: {}, {} held",
		    m_screen.status, held);
		return m_model && m_model->LastResult() == Command::Result::Succeeded && held == "1";
	};
}


bool ClientGame::SmokeFlies(Jettison::App::Shell &shell)
{
	ClientModel &model = *m_model;
	const Screen &screen = model.View();

	// One request at a time, each answered by a step and shown by the refresh after it.
	if (model.Waiting())
		return true;
	if (!screen.provisioned)
	{
		(void)model.Provision(m_form["name"], m_form["company"], m_form["ship"]);
		return true;
	}
	const ShipRow &ship = *ChosenShip(screen);
	if (m_smokeLanding == SmokeLanding::LeavingHelm)
	{
		// Left in the air over its pad, the docks fly it in.
		const bool landed = !ship.dockedAt.empty() && !model.AtHelm();
		if (landed)
		{
			m_smokeControls.reset();
			m_smokeLanding = SmokeLanding::Flying;
			m_smokeUndocked = false;
		}
		return !landed;
	}
	if (!model.AtHelm())
	{
		(void)model.Helm(true);
		return true;
	}
	if (!ship.dockedAt.empty())
	{
		if (!m_smokeUndocked)
			(void)model.Undock();
		m_smokeUndocked = true;
		return true;
	}

	// Lifted off, it flies up from where it was lifted to, which the pad's headroom allows, and holds
	// there on its assist.
	const auto *at = shell.World().Registry().try_get<Jettison::Sim::Transform>(model.ShipEntity());
	if (at == nullptr)
		return true;
	if (!m_smokeFrom)
		m_smokeFrom = at->position;
	if (glm::distance(at->position, *m_smokeFrom) < kSmokeLiftMetres)
	{
		Jettison::Physics::FlightControls climb;
		climb.linear.y = 1.0f;
		m_smokeControls = climb;
		return true;
	}
	m_smokeControls = Jettison::Physics::FlightControls{};

	// Until the ship it flies is drawn, which the stage waits on and the watchdog ends.
	if (!m_helmView.ShipPosed(shell.Scene().Registry()))
		return true;
	if (!m_smokeLands)
		return false;

	// Then in by hand to the pad it left: asked for with Travel from the helm, which is left to the
	// docks to fly in.
	if (m_smokeLanding == SmokeLanding::Flying)
	{
		(void)model.Travel(model.Readout().reference);
		m_smokeLanding = SmokeLanding::Approaching;
		return true;
	}
	(void)model.Helm(false);
	m_smokeLanding = SmokeLanding::LeavingHelm;
	return true;
}


bool ClientGame::Back(Jettison::App::Shell & /*shell*/)
{
	if (m_treesShown)
	{
		TurnTrees();
		return true;
	}
	if (WindowShown())
	{
		TurnWindow(std::string_view{m_shown});
		return true;
	}
	if (m_helm.held)
	{
		TurnScreen();
		return true;
	}
	if (m_shown == kStart || m_shown == kCompany || m_shown == kServers)
		return false;
	Show(kCompany);
	return true;
}


Jettison::Ui::DocumentHandle ClientGame::Document(std::string_view screen) const
{
	const auto found = m_documents.find(screen);
	return found != m_documents.end() ? found->second : Jettison::Ui::DocumentHandle{};
}
} // namespace Manifest::Client
