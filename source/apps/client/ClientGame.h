#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include <jettison/app/Game.h>
#include <jettison/host/Session.h>
#include <jettison/host/WorldContent.h>
#include <jettison/ui/UiSystem.h>

#include <manifest/client/ClientModel.h>
#include <manifest/client/ServerPicker.h>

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
	// beside them while a journey is under way.
	static constexpr std::string_view kStart = "start";
	static constexpr std::string_view kCompany = "company";
	static constexpr std::string_view kMarket = "market";
	static constexpr std::string_view kTravel = "travel";
	static constexpr std::string_view kService = "service";
	static constexpr std::string_view kAutopilot = "autopilot";
	static constexpr std::string_view kRegions = "regions";
	static constexpr std::string_view kAdmin = "admin";
	static constexpr std::string_view kFlight = "flight";
	static constexpr std::string_view kServers = "servers";

	// The world is Manifest's (Host::MakeGame), which the shell's session holds and starts. With the
	// server picker the client starts on it (kServers), where the player plays that world or connects
	// to a server they saved, the world then left unplayed (D-128).
	explicit ClientGame(Jettison::Host::Game &world, std::optional<ServerPicker> picker = std::nullopt);

	// Over a server's connection, which outlives the game, and how to make another to the same
	// server when it is lost.
	ClientGame(Remote::Client &remote, ClientModel::Dial dial);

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

	// The render test's game UI stage: the start screen provisions the player, then the market
	// screen buys a tote at the ask, and the screen shows it held.
	void DriveSmoke(Jettison::App::SmokeActions &actions, Jettison::App::Shell &shell) override;

	// Escape: a screen other than the company's goes back to it.
	bool Back(Jettison::App::Shell &shell) override;

	// screen <name> shows a screen and press <element> clicks one of the screen shown or the flight
	// panel, as the mouse would, and read <element> logs what one holds: for --run lines and captures,
	// which have no mouse. found <company name> <ship name> names the player's company and its ship and
	// starts them, as the start screen does.
	void AddCommands(Jettison::DevTools::Console &console, Jettison::App::Shell &shell) override;

	// A click on the element of the screen shown, or of the flight panel; false for neither.
	bool Press(std::string_view element);

	// The data model and the documents loaded into the UI, as OpenUi does: the screens check's way
	// in, with no shell.
	void OpenScreens(Jettison::Ui::UiSystem &ui);

	// The model, over the world once a session has started it, or over the connection; and the
	// screens made from it.
	void Attach(Jettison::Sim::SimWorld &world);

	void Present();

	// The screen shown, the start screen until the player is provisioned; the server picker only while
	// no server is connected.
	void Show(std::string_view screen);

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

	// The server picker's actions, each refusal shown in its status line, and a connection it made
	// taken once welcomed or dropped once refused, the world here played again.
	void AddServer();

	void RemoveServer(std::string_view endpoint);

	void Pick(const std::string &endpoint);

	void TakePicked(Jettison::Sim::SimWorld &world);

	// The picker's list made again from its servers, and its status line.
	void ListServers(std::string_view status);

	// One of them, or both while a server picked is connecting.
	Jettison::Host::Game *m_pWorld{nullptr};
	Remote::Client *m_pRemote{nullptr};
	ClientModel::Dial m_dial;

	// The server picker, what it shows, what its form's fields hold, a connection it made, and whether
	// that is still waiting for its welcome.
	std::optional<ServerPicker> m_picker;
	ServerScreen m_servers;
	std::string m_serverName;
	std::string m_serverEndpoint;
	std::string m_serverKey;
	std::string m_serverToken;
	std::unique_ptr<Remote::Client> m_pPicked;
	bool m_connecting{false};

	// The world content each connection holds to check the server's against: its session's, or with
	// none, the shell's.
	std::optional<Jettison::Host::WorldContent> m_content;
	std::optional<ClientModel> m_model;
	Jettison::Ui::UiSystem *m_pUi{nullptr};
	Jettison::Ui::DataModel *m_pData{nullptr};
	std::map<std::string, Jettison::Ui::DocumentHandle, std::less<>> m_documents;
	std::string m_shown;

	// What the screens read, the model's with the client's words for the last answer; and what the
	// start screen's fields hold until the player is provisioned.
	Screen m_screen;
	std::string m_name;
	std::string m_companyName;
	std::string m_shipName;

	// The admin panel's fields for an account to issue.
	std::string m_accountId;
	std::string m_accountEmail;

	// What a save being loaded holds of the client, until the world has loaded.
	std::optional<ClientState> m_loading;

	// The render test's presses still to be answered, and the frames since the last was.
	int m_smokePresses{0};
	int m_smokeFrames{0};
};
} // namespace Manifest::Client
