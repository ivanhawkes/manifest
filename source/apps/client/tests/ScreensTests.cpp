#include "TestHelpers.h"
#include "TestShell.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <regex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/Plugin.h>

#include <jettison/app/Fonts.h>
#include <jettison/dock/Docks.h>
#include <jettison/host/Session.h>
#include <jettison/input/Actions.h>
#include <jettison/input/InputCode.h>
#include <jettison/input/ShellActions.h>
#include <jettison/net/Key.h>
#include <jettison/net/Token.h>
#include <jettison/physics/Flight.h>
#include <jettison/sim/SaveGame.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/test/Scratch.h>
#include <jettison/ui/StringTable.h>
#include <jettison/ui/UiSystem.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/client/Bindings.h>
#include <manifest/client/ClientModel.h>
#include <manifest/client/ServerPicker.h>
#include <manifest/company/Company.h>
#include <manifest/host/Start.h>
#include <manifest/space/Cruise.h>
#include <manifest/world/State.h>

#include "ClientGame.h"
#include "Names.h"

using Manifest::Client::ClientGame;
using Manifest::Client::ServerPicker;

namespace
{
// The frame the screens are laid out in, the shell's default window's.
constexpr int kWidth = 1920;
constexpr int kHeight = 1080;

// The fallback faces the game's content gives the shell: its Japanese face.
constexpr std::size_t kGameFonts = 1;


// The UI over the engine's assets and the package, in English, as the shell makes it, the client's
// types registered as they are at its start.
std::unique_ptr<Jettison::Ui::UiSystem> MakeUi(Jettison::Vfs::FileSystem &files)
{
	Manifest::Client::RegisterTypes();
	files.AddMount({"engine", MANIFEST_ENGINE_ASSETS});
	files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
	auto pUi = std::make_unique<Jettison::Ui::UiSystem>(files, kWidth, kHeight);
	CHECK(Jettison::App::LoadShellFonts(*pUi) == kGameFonts);
	pUi->SetLanguage("en");
	return pUi;
}


// The document's field typed over, as a player does.
void Type(Jettison::Ui::UiSystem &ui, const std::string &field, const std::string &text)
{
	Rml::Element *pField = ui.Context().GetRootElement()->GetElementById(field);
	REQUIRE(pField != nullptr);
	REQUIRE(pField->Focus());
	(void)ui.Context().ProcessKeyDown(Rml::Input::KI_A, Rml::Input::KM_CTRL);
	(void)ui.Context().ProcessTextInput(Rml::String{text});
	ui.Update(0.0);
}


// The list's choice of that value taken, as a press on it does.
void Choose(Jettison::Ui::UiSystem &ui, const std::string &list, const std::string &value)
{
	auto *pList = rmlui_dynamic_cast<Rml::ElementFormControlSelect *>(
	    ui.Context().GetRootElement()->GetElementById(list));
	REQUIRE(pList != nullptr);
	bool offered = false;
	for (int at = 0; at < pList->GetNumOptions(); ++at)
		offered = offered || pList->GetOption(at)->GetAttribute<Rml::String>("value", "") == value;
	CAPTURE(value);
	REQUIRE(offered);
	pList->SetValue(value);
	ui.Update(0.0);
}


// Every text the documents hold, shown or not, the lists' choices among them.
void Texts(Rml::Element &element, std::vector<std::string> &texts)
{
	if (const auto *pText = rmlui_dynamic_cast<const Rml::ElementText *>(&element))
		texts.push_back(pText->GetText());
	constexpr bool kWithParts = true;
	for (int at = 0; at < element.GetNumChildren(kWithParts); ++at)
		Texts(*element.GetChild(at), texts);
}


// No document reads an ID to the player (L65): a kind and what follows it with no space, as ItemSteel,
// VenueFrontier1B and Company2 are.
void CheckNamed(Jettison::Ui::UiSystem &ui)
{
	static const std::regex kId{
	    R"(\b(Item|Hull|Region|Venue|Planet|Star|System|Gate|Moongate|Organisation|Civilisation)"
	    R"(|Skill|Facility|Project|Recipe|Offer|Grant|Tank|Drive|Category|Age|Principal|Company)"
	    R"(|Ship|Order|Bid|Tender|Freight|Warrant|Forward|Loan|Auction|Colony|Extraction)"
	    R"(|Expedition|Concession)[A-Z0-9])"};
	std::vector<std::string> texts;
	Texts(*ui.Context().GetRootElement(), texts);
	CHECK(texts.size() > 100);
	CAPTURE(ui.Strings().Language());
	for (const std::string &text : texts)
	{
		CAPTURE(text);
		CHECK_FALSE(std::regex_search(text, kId));
	}
}


// Counts the elements RmlUi makes while it is registered.
struct ElementCounter : Rml::Plugin
{
	int made{0};

	ElementCounter()
	{
		Rml::RegisterPlugin(this);
	}


	~ElementCounter() override
	{
		Rml::UnregisterPlugin(this);
	}


	int GetEventClasses() override
	{
		return EVT_ELEMENT;
	}


	void OnElementCreate(Rml::Element *) override
	{
		++made;
	}
};


std::string Shown(Jettison::Ui::UiSystem &ui, const std::string &field)
{
	const Rml::Element *pField = ui.Context().GetRootElement()->GetElementById(field);
	REQUIRE(pField != nullptr);
	return pField->GetAttribute<Rml::String>("value", "");
}
} // namespace


// Every screen over the scenario the client plays by default, in every language: the market's tabs, the
// lists by name, and the lists chosen from. The Japanese a font lacks would count as a problem.
TEST_CASE("No screen of the stargates world shows an ID, in any language, and its lists go by name")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "stargates"});
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(session->World());
	const auto redraw = [&]
	{
		session->World().Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	redraw();
	REQUIRE(game.Press("provision"));
	redraw();
	for (const std::string_view language : {"en", "fr", "de", "ja"})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		for (const std::string_view screen :
		     {ClientGame::kCompany, ClientGame::kMarket, ClientGame::kTravel, ClientGame::kService,
		      ClientGame::kAutopilot, ClientGame::kRegions, ClientGame::kStations, ClientGame::kPorts,
		      ClientGame::kFrontier, ClientGame::kExpeditions, ClientGame::kFreight,
		      ClientGame::kGalaxy, ClientGame::kFleet, ClientGame::kTrees})
		{
			CAPTURE(screen);
			game.Show(screen);
			redraw();
			redraw();
			CheckNamed(ui);
		}
		REQUIRE(game.Press("trees-close"));
		const Manifest::Client::Screen &view = game.Model()->View();
		const auto key = [&ui](const Manifest::Client::GoodRow &good)
		{ return Manifest::Client::SortKeyOf(Manifest::Client::NameOf(ui.Strings(), good.itemId)); };
		REQUIRE(view.goods.size() > 1);
		CHECK(std::ranges::is_sorted(view.goods, {}, key));
	}
	CHECK(ui.Problems() == 0);

	// A system to found a gate in chosen, its jump points are the next list's; another chosen, they are
	// that one's, and none of the first's is kept.
	ui.SetLanguage("en");
	game.Show(ClientGame::kExpeditions);
	redraw();
	const std::vector<Manifest::Client::SystemRow> systems = game.Model()->View().systems;
	const auto &first = systems.at(0);
	REQUIRE_FALSE(first.jumpPoints.empty());
	Choose(ui, "target-system", first.systemId);
	redraw();
	Choose(ui, "target-jump-point", first.jumpPoints.front());
	CHECK(Shown(ui, "target-jump-point") == first.jumpPoints.front());
	REQUIRE(systems.size() > 1);
	Choose(ui, "target-system", systems.at(1).systemId);
	redraw();
	CHECK(Shown(ui, "target-jump-point").empty());
	CHECK(ui.Problems() == 0);
}


// The screens check: every document loads and is laid out with nothing RmlUi or the string table
// counts as a problem, bound to the model of a started world, and a press reaches the world.
TEST_CASE("Every screen of the client loads and shows its world with no problem")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;

	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(session->World());
	ui.Update(0.0);
	CHECK(game.Shown() == ClientGame::kStart);
	CHECK(ui.IsShown(game.Document(ClientGame::kStart)));
	CHECK(ui.ElementText(game.Document(ClientGame::kStart), "provision") == "Start trading");

	// A name past the rule's bound is refused in the rule's words, the bound the rule's own.
	game.Model()->Provision(
	    "Ada", "Ada Co", std::string(Manifest::Company::kMaxNameCodePoints + 1, 'x'));
	session->World().Step();
	game.Model()->Refresh();
	game.Present();
	ui.Update(0.0);
	CHECK(game.Shown() == ClientGame::kStart);
	CHECK(
	    ui.ElementText(game.Document(ClientGame::kStart), "status") ==
	    std::format(
	        "A name can be at most {} characters long.", Manifest::Company::kMaxNameCodePoints));

	// Before a company, every screen but the start's gives way to it.
	game.Show(ClientGame::kMarket);
	CHECK(game.Shown() == ClientGame::kStart);

	REQUIRE(game.Press("provision"));
	session->World().Step();
	game.Model()->Refresh();
	game.Present();
	ui.Update(0.0);
	CHECK(game.Shown() == ClientGame::kCompany);
	CHECK(ui.ElementText(game.Document(ClientGame::kCompany), "company-name") == "Ada Co");
	CHECK(ui.ElementText(game.Document(ClientGame::kCompany), "ship-0") == "Kestrel");
	CHECK(ui.ElementText(game.Document(ClientGame::kCompany), "status") == "Done.");

	for (const std::string_view screen :
	     {ClientGame::kMarket, ClientGame::kTravel, ClientGame::kService, ClientGame::kAutopilot,
	      ClientGame::kRegions, ClientGame::kFreight, ClientGame::kCompany})
	{
		CAPTURE(screen);
		REQUIRE(game.Press(std::string{"nav-"} + std::string{screen}));
		ui.Update(0.0);
		CHECK(game.Shown() == screen);
		CHECK(ui.IsShown(game.Document(screen)));
	}

	// The controls screen steps a helm setting at a press; with no shell, no settings file is written.
	REQUIRE(game.Press("nav-controls"));
	ui.Update(0.0);
	CHECK(game.Shown() == ClientGame::kControls);
	Rml::Element *pScale = nullptr;
	for (int at = 0; at < ui.Context().GetNumDocuments() && pScale == nullptr; ++at)
		pScale = ui.Context().GetDocument(at)->GetElementById("rotationScale");
	REQUIRE(pScale != nullptr);
	const auto shown = [&] { return pScale->GetAttribute<Rml::String>("value", ""); };
	CHECK(shown() == "1.00");
	REQUIRE(game.Press("rotationScale-more"));
	ui.Update(0.0);
	CHECK(shown() == "1.01");

	// Typed over, it is the setting once entered, by Enter or by leaving the box; what is no number
	// leaves the setting, and its box shows it again.
	const auto type = [&](const char *pText)
	{
		REQUIRE(pScale->Focus());
		(void)ui.Context().ProcessKeyDown(Rml::Input::KI_A, Rml::Input::KM_CTRL);
		(void)ui.Context().ProcessTextInput(Rml::String{pText});
		ui.Update(0.0);
		CHECK(shown() == pText);
	};
	type("0,876");
	(void)ui.Context().ProcessKeyDown(Rml::Input::KI_RETURN, 0);
	ui.Update(0.0);
	CHECK(shown() == "0.88");
	type("1.5");
	pScale->Blur();
	ui.Update(0.0);
	CHECK(shown() == "1.50");
	type("fast");
	pScale->Blur();
	ui.Update(0.0);
	CHECK(shown() == "1.50");

	// The ship's least margin and its thrust changed, which the world hears of once they are applied.
	game.Show(ClientGame::kAutopilot);
	ui.Update(0.0);
	const Jettison::Ui::DocumentHandle autopilot = game.Document(ClientGame::kAutopilot);
	for (const char *pButton :
	     {"margin-more-0", "margin-more-0", "margin-more-0", "margin-less-0", "thrust-more-0",
	      "target-less-0"})
		REQUIRE(game.Press(pButton));
	game.Model()->Refresh();
	game.Present();
	ui.Update(0.0);
	CHECK(ui.ElementText(autopilot, "margin-0") == "2");
	CHECK(ui.ElementText(autopilot, "target-0") == "0");
	CHECK_FALSE(game.Model()->Snapshot().companies.at(0).ships.at(0).policy);
	REQUIRE(game.Press("apply-0"));
	session->World().Step();
	game.Model()->Refresh();
	game.Present();
	ui.Update(0.0);
	CHECK(
	    game.Model()->Snapshot().companies.at(0).ships.at(0).policy ==
	    Manifest::World::Policy{false, 0, 0, 500, true, 200});
	CHECK_FALSE(game.Model()->View().ships.at(0).edited);

	const auto redraw = [&]
	{
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};

	// A region's basic income, the player's to set once they govern it, sent by Apply.
	game.Show(ClientGame::kRegions);
	redraw();
	const Jettison::Ui::DocumentHandle regions = game.Document(ClientGame::kRegions);
	CHECK(ui.ElementText(regions, "income-0") == "0.00");
	game.Model()->TurnBasicIncome(game.Model()->View().regions.at(0).regionId);
	redraw();
	CHECK_FALSE(game.Model()->View().regions.at(0).edited);
	entt::registry &registry = session->World().Registry();
	for (const auto &[entity, region, identity] :
	     registry.view<const Manifest::World::Region, const Manifest::World::Identity>().each())
		if (identity.id == "RegionPhestosVale")
			for (const auto &[at, organisation, named] :
			     registry.view<Manifest::World::Organisation, const Manifest::World::Identity>().each())
				if (named.id == region.governorId)
					organisation.principalId = game.Model()->View().principal;
	redraw();
	CHECK(ui.ElementText(regions, "region-0") == "Vale, Phestos");
	CHECK(game.Model()->View().regions.at(0).corruption == "Low");
	// The element's markup, its other four bands hidden.
	CHECK(ui.ElementText(regions, "corruption-0").find("'Low'\">Low</span>") != std::string::npos);
	for (const char *pButton : {"income-turn-0", "income-more-0", "income-more-0", "income-less-0"})
		REQUIRE(game.Press(pButton));
	redraw();
	CHECK(ui.ElementText(regions, "income-0") == "0.05");
	REQUIRE(game.Press("income-apply-0"));
	session->World().Step();
	redraw();
	const Manifest::Client::RegionRow &vale = game.Model()->View().regions.at(0);
	CHECK(vale.basicIncomeOn);
	CHECK(vale.basicIncome == 0.05);
	CHECK_FALSE(vale.edited);

	// Its fine for an override, in percent of the tuning's, sent by the same Apply and put back by
	// Reset.
	const auto fine = [&]
	{
		return std::ranges::find(
		           game.Model()->Snapshot().regions, "RegionPhestosVale",
		           &Manifest::Query::RegionView::regionId)
		    ->overrideFineBps;
	};
	CHECK(ui.ElementText(regions, "fines-0") == "100");
	for (const char *pButton : {"fines-more-0", "fines-more-0"})
		REQUIRE(game.Press(pButton));
	redraw();
	CHECK(ui.ElementText(regions, "fines-0") == "120");
	CHECK(fine() == Manifest::World::kDefaultFineBps);
	REQUIRE(game.Press("income-apply-0"));
	session->World().Step();
	redraw();
	CHECK(fine() == 12'000);
	CHECK_FALSE(game.Model()->View().regions.at(0).edited);
	REQUIRE(game.Press("fines-reset-0"));
	session->World().Step();
	redraw();
	CHECK(fine() == Manifest::World::kDefaultFineBps);
	CHECK(ui.ElementText(regions, "fines-0") == "100");

	// A region the AI runs shows its price, and Buy makes it the player's, their company paying it.
	const std::size_t offered = static_cast<std::size_t>(
	    std::ranges::find_if(game.Model()->View().regions, &Manifest::Client::RegionRow::forSale) -
	    game.Model()->View().regions.begin());
	REQUIRE(offered < game.Model()->View().regions.size());
	const Manifest::Client::RegionRow bought = game.Model()->View().regions.at(offered);
	CHECK_FALSE(ui.ElementText(regions, std::format("price-{}", offered)).empty());
	for (auto [entity, account, identity] :
	     registry.view<Manifest::World::Account, const Manifest::World::Identity>().each())
		if (identity.id == game.Model()->View().companyId)
			account.balance = 10 * bought.price;
	redraw();
	REQUIRE(game.Press(std::format("buy-{}", offered)));
	session->World().Step();
	redraw();
	const auto row = std::ranges::find(
	    game.Model()->View().regions, bought.regionId, &Manifest::Client::RegionRow::regionId);
	REQUIRE(row != game.Model()->View().regions.end());
	CHECK(row->governed);
	CHECK_FALSE(row->forSale);
	CHECK(game.Model()->View().credits < 10 * bought.price);

	game.Show(ClientGame::kMarket);
	ui.Update(0.0);
	CHECK(ui.ElementText(game.Document(ClientGame::kMarket), "venue") == "Kaupangr");
	CHECK_FALSE(ui.ElementText(game.Document(ClientGame::kMarket), "ask-0").empty());

	// Its tenders come once the model hears the market is shown: none as the world starts.
	game.Present();
	game.Model()->Refresh();
	game.Present();
	ui.Update(0.0);
	CHECK(ui.ElementText(game.Document(ClientGame::kMarket), "no-tenders") == "No open tenders here.");

	// Prices, numbers and the time of day in the language's form.
	CHECK(ui.ElementText(game.Document(ClientGame::kTravel), "acceleration") == "1.0");
	CHECK(ui.ElementText(game.Document(ClientGame::kMarket), "clock") == "Day 1, 12:00 AM");
	ui.SetLanguage("de");
	ui.Update(0.0);
	CHECK(ui.ElementText(game.Document(ClientGame::kTravel), "acceleration") == "1,0");
	CHECK(ui.ElementText(game.Document(ClientGame::kMarket), "clock") == "Tag 1, 00:00");
	CHECK(ui.ElementText(game.Document(ClientGame::kMarket), "ask-0").find(',') != std::string::npos);
	ui.SetLanguage("en");
	ui.Update(0.0);

	// A journey begun shows the flight panel beside the screen.
	game.Show(ClientGame::kTravel);
	redraw();
	redraw();
	const Jettison::Ui::DocumentHandle travel = game.Document(ClientGame::kTravel);
	const std::vector<Manifest::Client::RouteGroup> &routes = game.Model()->View().routes;
	REQUIRE(routes.size() == 2);
	CHECK(routes[0].planet == "PlanetPhestos");
	CHECK(routes[0].reach == "Planet");
	CHECK(routes[0].venues.size() == 5);
	CHECK(routes[1].planet == "PlanetBriseis");
	CHECK(routes[1].system == "SystemAlba");
	CHECK(routes[1].reach == "System");
	CHECK(routes[1].venues.size() == 6);

	// Its cargo insured on every journey, as the button pressed shows.
	CHECK(game.Model()->View().raiders);
	REQUIRE(game.Press("insure-always"));
	session->World().Step();
	redraw();
	CHECK(game.Model()->View().ships.at(0).insure == "Always");

	// With its tanks dry, no venue can be gone to, each saying why.
	const Manifest::World::Fuel full =
	    registry.get<Manifest::World::Fuel>(registry.view<Manifest::World::Fuel>().front());
	auto &fuel = registry.get<Manifest::World::Fuel>(registry.view<Manifest::World::Fuel>().front());
	fuel = {};
	auto &refuel = registry.emplace_or_replace<Manifest::World::Refuel>(
	    registry.view<Manifest::World::Fuel>().front(), false);
	redraw();
	CHECK(ui.ElementText(travel, "refused-1-0") == "Not enough fuel for that burn.");
	CHECK_FALSE(game.Press("travel-1-0"));
	fuel = full;
	refuel.enabled = true;
	redraw();
	REQUIRE(game.Press("travel-1-0"));
	session->World().Step();
	game.Model()->Refresh();
	game.Present();
	ui.Update(0.0);
	CHECK(ui.IsShown(game.Document(ClientGame::kFlight)));
	CHECK(ui.ElementText(game.Document(ClientGame::kFlight), "to-0").starts_with("Kestrel: to "));
	CHECK(ui.Problems() == 0);

	// Every screen again in each language the client ships, its translations all taken.
	for (const std::string_view language : {"fr", "de", "ja"})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		for (const std::string_view screen :
		     {ClientGame::kMarket, ClientGame::kTravel, ClientGame::kService, ClientGame::kAutopilot,
		      ClientGame::kRegions, ClientGame::kCompany})
		{
			CAPTURE(screen);
			game.Show(screen);
			ui.Update(0.0);
			CheckNamed(ui);
			CHECK(ui.IsShown(game.Document(screen)));
		}
		CHECK(ui.Problems() == 0);
	}
	ui.SetLanguage("ja");
	game.Present();
	ui.Update(0.0);
	CHECK(ui.ElementText(game.Document(ClientGame::kCompany), "status") == "完了。");
}


// The owners' screens: a venue's fees and a gate's fare on the stations screen, a wage tax on the
// regions screen and a port started on the ports screen, each applied as its command is, a refusal
// shown in the player's words; and every screen of them in each language.
TEST_CASE("The owners' screens set a venue's fees, a gate's fare, a wage tax and start a port")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "stargates"});
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(session->World());
	const auto redraw = [&]
	{
		session->World().Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	REQUIRE(game.Press("provision"));
	redraw();
	for (const std::string_view screen : {ClientGame::kStations, ClientGame::kPorts})
	{
		CAPTURE(screen);
		REQUIRE(game.Press(std::string{"nav-"} + std::string{screen}));
		ui.Update(0.0);
		CHECK(game.Shown() == screen);
	}
	const Jettison::Ui::DocumentHandle stations = game.Document(ClientGame::kStations);
	CHECK(
	    ui.ElementText(stations, "no-stations") ==
	    "You run no station or gate. Build a port on the Ports screen.");

	// Fixture bootstrap: Alba's port authority, which runs its highports and Phestos's gates, and
	// Phestos Vale's government directed by the player.
	entt::registry &registry = session->World().Registry();
	for (const auto &[entity, organisation, identity] :
	     registry.view<Manifest::World::Organisation, const Manifest::World::Identity>().each())
		if (identity.id == "OrganisationAlbaPortAuthority" ||
		    identity.id == "OrganisationPhestosValeCouncil")
			organisation.principalId = game.Model()->View().principal;
	game.Show(ClientGame::kStations);
	redraw();
	const auto &view = game.Model()->View();
	const auto gate = static_cast<std::size_t>(
	    std::ranges::find(view.gates, "GatePhestosKeleos", &Manifest::Client::GateRow::gateId) -
	    view.gates.begin());
	REQUIRE(gate < view.gates.size());
	CHECK(ui.ElementText(stations, std::format("fare-{}", gate)) == "100");
	REQUIRE(game.Press(std::format("fare-more-{}", gate)));
	redraw();
	CHECK(ui.ElementText(stations, std::format("fare-{}", gate)) == "110");
	REQUIRE(game.Press(std::format("fare-apply-{}", gate)));
	redraw();
	CHECK(
	    std::ranges::find(
	        game.Model()->Snapshot().gates, "GatePhestosKeleos", &Manifest::World::GateFare::gateId)
	        ->scaleBps == 11'000);

	const auto venue = static_cast<std::size_t>(
	    std::ranges::find(view.venues, "VenueKaupangr", &Manifest::Client::VenueRow::venueId) -
	    view.venues.begin());
	REQUIRE(venue < view.venues.size());
	CHECK(ui.ElementText(stations, std::format("no-bookings-{}", venue)) == "No ship has booked here.");
	CHECK(ui.ElementText(stations, std::format("handling-{}", venue)) == "0.5");
	REQUIRE(game.Press(std::format("haul-more-{}", venue)));
	redraw();
	CHECK(ui.ElementText(stations, std::format("haul-{}", venue)) == "1.5");
	CHECK(ui.ElementText(stations, std::format("hauled-{}", venue))
	          .starts_with("Hauled in the last hour:"));
	const std::int64_t docking = view.venues.at(venue).fees.at(0).docking;
	REQUIRE(game.Press(std::format("docking-more-{}-0", venue)));
	redraw();
	CHECK(view.venues.at(venue).edited);
	REQUIRE(game.Press(std::format("venue-apply-{}", venue)));
	redraw();
	const auto kaupangr = std::ranges::find(
	    game.Model()->Snapshot().markets, "VenueKaupangr",
	    [](const Manifest::Query::MarketView &market) { return market.report.venueId; });
	CHECK(kaupangr->fees.classes.at(0).docking == docking + std::max<std::int64_t>(1, docking / 10));
	CHECK_FALSE(view.venues.at(venue).edited);
	CHECK(ui.ElementText(stations, "status") == "Done.");

	// The wage tax of a region the player governs, a percent a press, sent by Apply.
	game.Show(ClientGame::kRegions);
	redraw();
	const Jettison::Ui::DocumentHandle regions = game.Document(ClientGame::kRegions);
	REQUIRE(view.regions.at(0).regionId == "RegionPhestosVale");
	const std::int64_t tax = view.regions.at(0).taxPercent;
	REQUIRE(game.Press("tax-more-0"));
	redraw();
	CHECK(ui.ElementText(regions, "tax-0") == std::to_string(tax + 1));
	REQUIRE(game.Press("income-apply-0"));
	redraw();
	CHECK(
	    std::ranges::find(
	        game.Model()->Snapshot().regions, "RegionPhestosVale",
	        &Manifest::Query::RegionView::regionId)
	        ->wageTaxBps == (tax + 1) * 100);
	CHECK_FALSE(view.regions.at(0).edited);

	// Its minimum wage, five percent a press, with another change in the same Apply.
	CHECK(ui.ElementText(regions, "wages-0") == "100");
	REQUIRE(game.Press("wage-more-0"));
	REQUIRE(game.Press("tax-more-0"));
	redraw();
	CHECK(ui.ElementText(regions, "wage-0") == "105");
	REQUIRE(game.Press("income-apply-0"));
	redraw();
	CHECK(ui.ElementText(regions, "wages-0") == "105");
	CHECK(view.regions.at(0).taxPercent == tax + 2);
	CHECK_FALSE(view.regions.at(0).edited);

	// A port started on the first site: refused for its cost, then started once the company can pay.
	game.Show(ClientGame::kPorts);
	redraw();
	const Jettison::Ui::DocumentHandle ports = game.Document(ClientGame::kPorts);
	CHECK(ui.ElementText(ports, "site-state-0").find(">Open<") != std::string::npos);
	REQUIRE(game.Press("start-0"));
	redraw();
	CHECK(ui.ElementText(ports, "status") == "Not enough credits.");
	for (auto [entity, account, identity] :
	     registry.view<Manifest::World::Account, const Manifest::World::Identity>().each())
		if (identity.id == view.companyId)
			account.balance = 10 * view.portCost;
	redraw();
	REQUIRE(game.Press("start-0"));
	redraw();
	CHECK(view.sites.at(0).own);
	CHECK(view.sites.at(0).phase == "Gathering");
	CHECK(ui.IsShown(ports));
	CHECK(ui.Problems() == 0);

	for (const std::string_view language : {"fr", "de", "ja"})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		for (const std::string_view screen :
		     {ClientGame::kStations, ClientGame::kPorts, ClientGame::kRegions, ClientGame::kTravel,
		      ClientGame::kFrontier, ClientGame::kExpeditions, ClientGame::kMarket,
		      ClientGame::kService})
		{
			CAPTURE(screen);
			game.Show(screen);
			ui.Update(0.0);
			CheckNamed(ui);
			CHECK(ui.IsShown(game.Document(screen)));
		}
		CHECK(ui.Problems() == 0);
	}
}


// A governor bans a good and allows it on the regions screen; the travel screen names what is banned
// where, warns of contraband aboard before a ship sets out, and says what customs did as it docked.
TEST_CASE("The ban control, the warning before a smuggler sets out, and what customs did are shown")
{
	namespace World = Manifest::World;
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(session->World());
	const auto redraw = [&]
	{
		session->World().Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	REQUIRE(game.Press("provision"));
	redraw();
	const auto &view = game.Model()->View();
	entt::registry &registry = session->World().Registry();
	for (const auto &[entity, organisation, identity] :
	     registry.view<World::Organisation, const World::Identity>().each())
		if (identity.id == "OrganisationPhestosValeCouncil")
			organisation.principalId = view.principal;
	game.Show(ClientGame::kRegions);
	redraw();
	redraw();
	REQUIRE(view.regions.at(0).regionId == "RegionPhestosVale");
	REQUIRE(view.regions.at(0).bans.empty());
	CHECK(std::ranges::find(view.bannable, "ItemGlassware") != view.bannable.end());
	CHECK(std::ranges::find(view.bannable, "ItemOxygen") == view.bannable.end());

	// Banned, allowed and banned again.
	Choose(ui, "ban-item", "ItemGlassware");
	REQUIRE(game.Press("ban-0"));
	redraw();
	REQUIRE(view.regions.at(0).bans == std::vector<std::string>{"ItemGlassware"});
	CHECK(ui.ElementText(game.Document(ClientGame::kRegions), "ban-0-0") == "Glassware");
	REQUIRE(game.Press("allow-0-0"));
	redraw();
	CHECK(view.regions.at(0).bans.empty());
	Choose(ui, "ban-item", "ItemGlassware");
	REQUIRE(game.Press("ban-0"));
	redraw();

	// Five totes aboard: a warning beside the station it is banned at, and at no other.
	for (const auto &[ship, cargo] : registry.view<World::Cargo>().each())
		cargo.lots = {{"ItemGlassware", 5}};
	game.Show(ClientGame::kTravel);
	for (int at = 0; at < 90; ++at)
		redraw();
	std::size_t warned = 0;
	std::string place;
	for (std::size_t group = 0; group < view.routes.size(); ++group)
		for (std::size_t at = 0; at < view.routes[group].venues.size(); ++at)
		{
			const Manifest::Client::RouteRow &route = view.routes[group].venues[at];
			CHECK((route.venueId == "VenueThingvellir") == !route.contraband.empty());
			if (route.contraband.empty())
				continue;
			++warned;
			CHECK(route.searchPercent > 0);
			CHECK(route.searchFine > 0);
			place = std::format("{}-{}", group, at);
		}
	REQUIRE(warned == 1);
	const Jettison::Ui::DocumentHandle travel = game.Document(ClientGame::kTravel);
	CHECK(ui.ElementText(travel, "contraband-" + place).find("Contraband at Thingvellir") == 0);
	CHECK(ui.ElementText(travel, "bans-" + place).find("Banned at Thingvellir") == 0);

	// The galaxy panel warns of it beside the journey, at that station alone.
	game.Show(ClientGame::kGalaxy);
	redraw();
	redraw();
	REQUIRE(game.Press("place-SystemAlba"));
	redraw();
	redraw();
	const auto beside = [&](const char *pStation, const char *pElement)
	{
		REQUIRE(game.Press(std::string{"station-"} + pStation));
		redraw();
		redraw();
		return ui.Context().GetRootElement()->GetElementById(pElement)->IsVisible(true);
	};
	CHECK(beside("VenueThingvellir", "galaxy-contraband"));
	CHECK(
	    ui.ElementText(game.Document(ClientGame::kGalaxy), "galaxy-contraband")
	        .find("Contraband at Thingvellir") == 0);
	CHECK(beside("VenueThingvellir", "galaxy-bans"));
	CHECK_FALSE(beside("VenueBreidablik", "galaxy-contraband"));
	game.Show(ClientGame::kTravel);
	redraw();
	redraw();

	// What happened as it docked, in every language.
	for (const auto &[ship, record] : registry.view<World::Ship>().each())
	{
		World::Journey &journey = registry.get_or_emplace<World::Journey>(ship);
		journey.venueId = "VenueKaupangr";
		journey.leg = World::Leg::Arrived;
		journey.customs = World::Customs{true, {{"ItemGlassware", 5}}, 1'234};
	}
	redraw();
	const std::string smuggler = view.ships.front().shipId;
	const std::string notice = "searched-" + smuggler;
	CHECK(
	    ui.ElementText(travel, notice).find("Customs at Kaupangr searched the ship") !=
	    std::string::npos);
	CHECK(ui.ElementText(travel, notice).find("1,234 credits") != std::string::npos);

	// With a second ship chosen, the notice names the ship searched, and the warning, of cargo it has
	// none of, is gone until the smuggler is chosen again. Fixture state: a dry dock, and credits.
	const World::Identities &identities = Manifest::Host::HostedServices(*session).identities;
	registry.get<World::Systems>(identities.Require(World::Kind::Market, "VenueKaupangr")).fitted = {
	    {"SkillYardDrydock", 1}, {"SkillYardOutfitting", 1}};
	registry.get<World::Account>(identities.Require(World::Kind::CompanyAccount, view.companyId))
	    .balance = 1'000'000;
	game.Model()->ShowTreesOf(std::string{Manifest::Client::kStationTrees});
	game.Model()->ChooseTree("VenueKaupangr");
	const auto named = [&]
	{ return ui.Context().GetRootElement()->GetElementById(notice)->GetFirstChild()->IsVisible(true); };
	CHECK_FALSE(named());
	(void)game.Model()->BuyShip("HullLoneTraderStarter");
	redraw();
	REQUIRE(view.ships.size() == 2);
	const auto warnedOf = [&](const std::string &shipId)
	{
		REQUIRE(game.Press("with-" + shipId));
		for (int at = 0; at < 90; ++at)
			redraw();
		return std::ranges::any_of(
		    view.routes,
		    [](const Manifest::Client::RouteGroup &group)
		    {
			    return std::ranges::any_of(
			        group.venues,
			        [](const Manifest::Client::RouteRow &route) { return !route.contraband.empty(); });
		    });
	};
	CHECK_FALSE(warnedOf(view.ships.back().shipId));
	CHECK(named());
	CHECK(ui.ElementText(travel, notice).find(view.ships.front().displayName) != std::string::npos);
	CHECK(warnedOf(smuggler));
	for (const std::string_view language : {"fr", "de", "ja", "en"})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		for (const std::string_view screen :
		     {ClientGame::kTravel, ClientGame::kRegions, ClientGame::kMarket, ClientGame::kGalaxy})
		{
			game.Show(screen);
			ui.Update(0.0);
			CheckNamed(ui);
			CHECK(ui.IsShown(game.Document(screen)));
		}
		CHECK(ui.Problems() == 0);
	}
}


// The frontier, expeditions, market, ports and service screens of L15c over the governance world: a
// refusal in the player's words as the command's is, a colony and an extraction refused as the
// console's are, a tender bid with influence, a public port's operation bid, and every one in each
// language.
TEST_CASE("The frontier, expeditions, tender, public-port and tank screens act as their commands do")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "governance"});
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(session->World());
	const auto redraw = [&]
	{
		session->World().Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	REQUIRE(game.Press("provision"));
	redraw();
	for (const std::string_view screen : {ClientGame::kFrontier, ClientGame::kExpeditions})
	{
		CAPTURE(screen);
		REQUIRE(game.Press(std::string{"nav-"} + std::string{screen}));
		ui.Update(0.0);
		CHECK(game.Shown() == screen);
	}

	// The frontier: the core region and the frontier's, its term published before any port, and a haul
	// to the public venue; an extraction there refused, a colony with no name given refused.
	game.Show(ClientGame::kFrontier);
	redraw();
	const Jettison::Ui::DocumentHandle frontier = game.Document(ClientGame::kFrontier);
	CHECK(ui.ElementText(frontier, "deposit-1") == "South Glaukos");
	CHECK(ui.ElementText(frontier, "world-1").find("Developed") != std::string::npos);
	CHECK(ui.ElementText(frontier, "reserves-1") == "480");
	CHECK(ui.ElementText(frontier, "concession-1").find("72 hours") != std::string::npos);
	CHECK(ui.ElementText(frontier, "haul-venue-0") == "Jorvik");
	REQUIRE(game.Press("extract-0"));
	redraw();
	CHECK(game.Model()->LastResult() == Manifest::Command::Result::Closed);
	CHECK(ui.ElementText(frontier, "status") == "That tender is closed.");
	REQUIRE(game.Press("found-1"));
	redraw();
	CHECK(ui.ElementText(frontier, "status") == "The request could not be read.");
	CHECK(game.Model()->View().colonies.empty());

	// An expedition from where the ship is docked, with nothing filled in, is refused.
	game.Show(ClientGame::kExpeditions);
	redraw();
	const Jettison::Ui::DocumentHandle expeditions = game.Document(ClientGame::kExpeditions);
	CHECK(ui.ElementText(expeditions, "no-expeditions") == "No expedition has been funded.");
	CHECK_FALSE(game.Press("fund")); // Docked at no jump point's venue, the form is not shown.
	game.Model()->FundExpedition({}, {}, {});
	redraw();
	CHECK(ui.ElementText(expeditions, "status") == "There is no such thing to act on.");

	// A tender's bid: the total pressed down, influence added, and sent, the bid the world's.
	game.Show(ClientGame::kMarket);
	redraw();
	redraw();
	REQUIRE(game.Press("tab-tenders"));
	redraw();
	const Jettison::Ui::DocumentHandle market = game.Document(ClientGame::kMarket);
	const auto &view = game.Model()->View();
	REQUIRE(view.tenders.size() == 2);
	const std::int64_t budget = view.tenders.at(0).budget;
	const std::int64_t step = std::max<std::int64_t>(1, budget / 100);
	REQUIRE(game.Press("bid-total-less-0"));
	REQUIRE(game.Press("bid-influence-more-0"));
	REQUIRE(game.Press("bid-influence-more-0"));
	game.Model()->Refresh();
	game.Present();
	ui.Update(0.0);
	CHECK(view.tenders.at(0).bidTotal == budget - step);
	CHECK(view.tenders.at(0).bidInfluence == 2 * step);
	REQUIRE(game.Press("place-bid-0"));
	redraw();
	CHECK(ui.ElementText(market, "status") == "Done.");
	REQUIRE(game.Model()->Snapshot().companies.front().bids.size() == 1);
	CHECK(game.Model()->Snapshot().companies.front().bids.front().bid.influence == 2 * step);
	CHECK(ui.ElementText(market, "bid-placed-0").find("credits") != std::string::npos);
	CHECK(ui.IsShown(market));

	// A public port's operation, tendered (fixture bootstrap): the share pressed up, and bid.
	constexpr std::string_view kNorth = "VenueGlaukosNorthPort";
	const auto &services = Manifest::Host::HostedServices(*session);
	entt::registry &registry = session->World().Registry();
	registry
	    .emplace<Manifest::World::Operation>(
	        services.identities.Require(Manifest::World::Kind::Market, std::string{kNorth}))
	    .bidClose = 1'000'000;
	game.Show(ClientGame::kPorts);
	redraw();
	const Jettison::Ui::DocumentHandle ports = game.Document(ClientGame::kPorts);
	const auto site = static_cast<std::size_t>(
	    std::ranges::find(view.sites, kNorth, &Manifest::Client::SiteRow::venueId) -
	    view.sites.begin());
	REQUIRE(site < view.sites.size());
	CHECK(
	    ui.ElementText(ports, std::format("site-state-{}", site)).find("Public port") !=
	    std::string::npos);
	CHECK(ui.ElementText(ports, std::format("share-{}", site)) == "10");
	for (int press = 0; press < 5; ++press)
		REQUIRE(game.Press(std::format("share-more-{}", site)));
	game.Model()->Refresh();
	game.Present();
	ui.Update(0.0);
	CHECK(ui.ElementText(ports, std::format("share-{}", site)) == "15");
	REQUIRE(game.Press(std::format("bid-{}", site)));
	redraw();
	CHECK(ui.ElementText(ports, "status") == "Done.");
	const auto &bids = game.Model()->Snapshot().operations.front().operation.bids;
	REQUIRE(bids.size() == 1);
	CHECK(bids.front().shareBps == 1'500);
	CHECK(ui.IsShown(ports));
	REQUIRE(game.Press(std::format("rebid-{}", site)));

	// The ship's tank exchanged where it is docked: refused as the command is, in words.
	game.Show(ClientGame::kService);
	redraw();
	REQUIRE(game.Press("exchange"));
	redraw();
	const Jettison::Ui::DocumentHandle service = game.Document(ClientGame::kService);
	CHECK(ui.ElementText(service, "status") != "Sent; waiting for the next step.");
	CHECK(ui.Problems() == 0);

	for (const std::string_view language : {"fr", "de", "ja"})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		for (const std::string_view screen :
		     {ClientGame::kFrontier, ClientGame::kExpeditions, ClientGame::kMarket, ClientGame::kPorts,
		      ClientGame::kService, ClientGame::kStations})
		{
			CAPTURE(screen);
			game.Show(screen);
			ui.Update(0.0);
			CheckNamed(ui);
			CHECK(ui.IsShown(game.Document(screen)));
		}
		CHECK(ui.Problems() == 0);
	}
}


// The freight screen over the trading world: another company's open post at the docked venue, bid on
// and awarded, collected by the carrier's ship, and one's own post cancelled, every state in each
// language.
// The done-when of L121 through the screens: someone taken at one station, flown to another, and their
// fare paid, each screen saying so.
TEST_CASE("The freight screen takes passengers, and the ship's other screens say where they go")
{
	namespace World = Manifest::World;
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(world);
	const auto redraw = [&]
	{
		world.Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	REQUIRE(game.Press("provision"));
	redraw();
	const auto &view = game.Model()->View();
	game.Show(ClientGame::kFreight);
	redraw();
	redraw();
	const Jettison::Ui::DocumentHandle freight = game.Document(ClientGame::kFreight);
	CHECK(ui.ElementText(freight, "nobody-waiting").find("Nobody is waiting") != std::string::npos);

	// Fixture bootstrap: two people waiting, and a ship whose journeys take minutes.
	entt::registry &registry = world.Registry();
	World::Identities &identities = Manifest::Host::HostedServices(*session).identities;
	registry
	    .get<Manifest::Space::CruiseDrive>(
	        identities.Require(World::Kind::Ship, view.ships.front().shipId))
	    .profile.reset();
	constexpr std::uint64_t kDay = std::uint64_t{60} * 60 * 60 * 24;
	registry.get_or_emplace<World::Parties>(identities.Require(World::Kind::Market, "VenueKaupangr"))
	    .parties.push_back(
	        {identities.MustIssue(World::Kind::Party), "RegionPhestosHighlands", "VenueKaupangr",
	         "VenueBreidablik", 2, 2'000, 2 * kDay, 3 * kDay});
	redraw();
	redraw();
	CHECK(ui.ElementText(freight, "waiting-to-0") == "Breidablik");
	CHECK(ui.ElementText(freight, "waiting-people-0") == "2");
	CHECK(ui.ElementText(freight, "waiting-fare-0") == "2,000");
	CHECK(ui.ElementText(freight, "waiting-hours-0") == "48 hours");
	CHECK(ui.ElementText(freight, "waiting-due-0").starts_with("day 4, "));
	REQUIRE(game.Press("board-0"));
	redraw();
	redraw();
	CHECK(ui.ElementText(freight, "status") == "Done.");
	CHECK(ui.ElementText(freight, "aboard-to-0") == "Breidablik");
	CHECK(ui.ElementText(freight, "aboard-fare-0") == "2,000");

	// The travel screen names them, and the station they want.
	game.Show(ClientGame::kTravel);
	for (int at = 0; at < 90; ++at)
		redraw();
	const Jettison::Ui::DocumentHandle travel = game.Document(ClientGame::kTravel);
	CHECK(ui.ElementText(travel, "riding-0").find("Passengers for Breidablik: 2") == 0);
	std::string place;
	for (std::size_t group = 0; group < view.routes.size(); ++group)
		for (std::size_t at = 0; at < view.routes[group].venues.size(); ++at)
			if (view.routes[group].venues[at].venueId == "VenueBreidablik")
				place = std::format("{}-{}", group, at);
	REQUIRE_FALSE(place.empty());
	CHECK(ui.ElementText(travel, "riders-" + place).find("(passengers: 2)") != std::string::npos);
	for (const std::string_view language : {"fr", "de", "ja", "en"})
	{
		ui.SetLanguage(language);
		for (const std::string_view screen :
		     {ClientGame::kFreight, ClientGame::kFleet, ClientGame::kGalaxy, ClientGame::kTravel})
		{
			CAPTURE(screen);
			game.Show(screen);
			redraw();
			redraw();
			CheckNamed(ui);
		}
	}

	// There, they have left, and the screen says what they paid.
	REQUIRE(game.Press("travel-" + place));
	for (int step = 0; step < 60 * 60 * 60 && view.ships.front().alighted == 0; ++step)
	{
		world.Step();
		game.Model()->Refresh();
	}
	redraw();
	CHECK(ui.ElementText(travel, "alighted-" + view.ships.front().shipId)
	          .ends_with("Passengers who left the ship at Breidablik: 2. They paid 2,000 credits."));
	CHECK(ui.Problems() == 0);
}


TEST_CASE("The freight screen shows the contracts, bids on one, collects it, and cancels one's own")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(world);
	const auto redraw = [&]
	{
		world.Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	REQUIRE(game.Press("provision"));
	redraw();

	// Bea, another player, posts a tote of furs from the venue Ada's ship is docked at.
	Manifest::Client::ClientModel bea{world, Manifest::Host::HostedServices(*session)};
	const auto beaDoes = [&](const Manifest::Command::Receipt &receipt)
	{
		REQUIRE(receipt.status == Manifest::Command::Receipt::Status::Queued);
		world.Step();
		bea.Refresh();
		REQUIRE(bea.LastResult() == Manifest::Command::Result::Succeeded);
	};
	beaDoes(bea.Provision("Bea", "Bea Co", "Wren"));
	beaDoes(bea.Buy("ItemFurs"));
	beaDoes(bea.PostFreight("ItemFurs", "VenueBreidablik", 1, 3'000, 1, 30));

	// Shown, the screen watches the venue, and lists the contract open for bids.
	game.Show(ClientGame::kFreight);
	redraw();
	redraw();
	const Jettison::Ui::DocumentHandle freight = game.Document(ClientGame::kFreight);
	CHECK(ui.IsShown(freight));
	CHECK(ui.ElementText(freight, "freight-0") == "Furs");
	CHECK(
	    ui.ElementText(freight, "freight-from-0").find("Bea Co (social score 500)") !=
	    std::string::npos);
	CHECK(ui.ElementText(freight, "freight-state-0").find("Open for bids") != std::string::npos);
	CHECK(ui.ElementText(freight, "freight-fee-0").find("3,000") != std::string::npos);
	CHECK(ui.ElementText(freight, "freight-bid-fee-0") == "3,000");
	CHECK(ui.Problems() == 0);

	// The fee stepped down a press at a time, then sent as a sealed bid, which stays until withdrawn.
	REQUIRE(game.Press("freight-bid-less-0"));
	redraw();
	CHECK(ui.ElementText(freight, "freight-bid-fee-0") == "2,970");
	REQUIRE(game.Press("freight-bid-0"));
	redraw();
	CHECK(ui.ElementText(freight, "status") == "Done.");
	CHECK(game.Model()->View().freight.at(0).bidPlaced);
	CHECK(ui.ElementText(freight, "freight-bid-fee-0") == "2,970");
	REQUIRE(game.Press("freight-rebid-0"));
	redraw();
	CHECK(game.Model()->View().freight.at(0).bidRevision == 2);

	// A post of one's own from the form is refused with nothing typed, or a fee typed as the screen
	// shows one, its field named; in digits it is the fee posted, and the shipper's to cancel.
	REQUIRE(game.Press("post-freight"));
	redraw();
	CHECK(ui.ElementText(freight, "status") == "Totes: give a whole number, in digits alone.");
	REQUIRE(game.Model()->Buy("ItemFurs").status == Manifest::Command::Receipt::Status::Queued);
	redraw();
	Choose(ui, "freight-item", "ItemFurs");
	Choose(ui, "freight-destination", "VenueBreidablik");
	ui.SetLanguage("de");
	redraw();
	redraw();
	CHECK(Shown(ui, "freight-item") == "ItemFurs");
	CHECK(Shown(ui, "freight-destination") == "VenueBreidablik");
	ui.SetLanguage("en");
	redraw();
	for (const auto &[field, typed] :
	     {std::pair{"freight-totes", "1"}, std::pair{"freight-fee", "3,000"},
	      std::pair{"freight-bid-days", "1"}, std::pair{"freight-delivery-days", "30"}})
		Type(ui, field, typed);
	REQUIRE(game.Press("post-freight"));
	redraw();
	CHECK(
	    ui.ElementText(freight, "status") ==
	    "Most fee, in credits: give a whole number, in digits alone.");
	CHECK(game.Model()->View().freight.size() == 1);
	Type(ui, "freight-fee", "3000");
	REQUIRE(game.Press("post-freight"));
	redraw();
	CHECK(ui.ElementText(freight, "status") == "Done.");
	REQUIRE(game.Model()->View().freight.size() == 2);
	CHECK(game.Model()->View().freight.at(1).mostFee == 3'000);
	CHECK(ui.ElementText(freight, "freight-1") == "Furs");
	REQUIRE(game.Press("freight-cancel-1"));
	redraw();
	CHECK(ui.ElementText(freight, "freight-state-1").find("Cancelled") != std::string::npos);

	// Awarded to Ada's bid at the bid close, the carrier's buttons show, and her ship collects the
	// tote.
	const std::uint64_t close = game.Model()->Snapshot().freight.front().freight.bidClose;
	while (world.Clock().Step() <= close)
		if (world.FastForward(close + 1) == 0)
			world.Step();
	redraw();
	CHECK(ui.ElementText(freight, "freight-state-0").find("Awarded") != std::string::npos);
	REQUIRE(game.Press("freight-collect-0"));
	redraw();
	CHECK(ui.ElementText(freight, "status") == "Done.");
	CHECK(ui.ElementText(freight, "freight-progress-0").find("1 collected") != std::string::npos);
	CHECK(game.Model()->View().freight.at(0).collected == 1);
	CHECK(ui.Problems() == 0);

	for (const std::string_view language : {"fr", "de", "ja"})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		for (const std::string_view screen : {ClientGame::kFreight, ClientGame::kMarket})
		{
			CAPTURE(screen);
			game.Show(screen);
			ui.Update(0.0);
			CheckNamed(ui);
			CHECK(ui.IsShown(game.Document(screen)));
		}
		CHECK(ui.Problems() == 0);
	}
}


// The market screen's price reports: each venue the ship is not docked at, the age of the report read
// and its price, bought with a press, in every language.
TEST_CASE("The market screen offers the other venues' reports and buys one at its price")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(world);
	const auto redraw = [&]
	{
		world.Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	REQUIRE(game.Press("provision"));
	redraw();
	game.Show(ClientGame::kMarket);
	redraw();
	const Jettison::Ui::DocumentHandle market = game.Document(ClientGame::kMarket);

	// Each price here says how far it is from the markets' average, which its row gives.
	const auto &goods = game.Model()->View().goods;
	REQUIRE_FALSE(goods.empty());
	for (std::size_t row = 0; row < goods.size(); ++row)
	{
		CAPTURE(goods[row].itemId);
		const std::string text = ui.ElementText(market, "ask-" + std::to_string(row));
		const int over = goods[row].askOver;
		CHECK((text.find(std::to_string(over) + "%") != std::string::npos) == (over != 0));
		CHECK((text.find('+') != std::string::npos) == (over > 0));
		CHECK_FALSE(ui.ElementText(market, "average-ask-" + std::to_string(row)).empty());
	}
	REQUIRE(game.Press("tab-reports"));
	redraw();
	const auto &reports = game.Model()->View().reports;
	const auto at =
	    std::ranges::find(reports, "VenueBreidablik", &Manifest::Client::ReportRow::venueId);
	REQUIRE(at != reports.end());
	const auto position = static_cast<std::size_t>(at - reports.begin());
	const std::string index = std::to_string(position);
	CHECK(ui.ElementText(market, "report-price").find("500 credits") != std::string::npos);
	CHECK(ui.ElementText(market, "report-" + index) == "Breidablik");
	CHECK(ui.ElementText(market, "report-age-" + index).find("minutes ago") != std::string::npos);
	CHECK_FALSE(reports[position].bought);

	// Pressed, the report is bought, and the screen says so.
	const std::int64_t credits = game.Model()->View().credits;
	REQUIRE(game.Press("buy-report-" + index));
	redraw();
	CHECK(ui.ElementText(market, "status") == "Done.");
	CHECK(game.Model()->View().credits == credits - 500);
	CHECK(reports[position].bought);
	CHECK(ui.ElementText(market, "report-bought-" + index) == "Bought.");
	CHECK(ui.ElementText(market, "read") == "Breidablik");
	CHECK(
	    ui.ElementText(market, "read-good-0") ==
	    Manifest::Client::NameOf(ui.Strings(), game.Model()->View().readGoods.front().itemId));
	REQUIRE(game.Press("read-report-0"));
	redraw();
	CHECK(
	    ui.ElementText(market, "read") ==
	    Manifest::Client::NameOf(ui.Strings(), reports.front().venueId));
	CHECK(ui.Problems() == 0);

	for (const auto &[language, bought] :
	     {std::pair<std::string_view, std::string_view>{"fr", "Acheté"},
	      {"de", "Gekauft"},
	      {"ja", "購入済み"}})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		game.Show(ClientGame::kMarket);
		ui.Update(0.0);
		CheckNamed(ui);
		CHECK(ui.IsShown(market));
		CHECK(ui.ElementText(market, "report-bought-" + index).find(bought) != std::string::npos);
		CHECK(ui.Problems() == 0);
	}
}


// The market screen's warehouse receipts (L19): another player's offered at the docked venue, bought
// whole and collected into the warehouse there, its price shown in each language.
TEST_CASE("The market screen buys a receipt another player offers there, and collects its goods")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(world);
	const auto redraw = [&]
	{
		world.Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	REQUIRE(game.Press("provision"));
	redraw();

	// Bea, another player, gives a tote of furs bought where Ada's ship is docked a receipt and offers
	// it.
	Manifest::Client::ClientModel bea{world, Manifest::Host::HostedServices(*session)};
	const auto beaDoes = [&](const Manifest::Command::Receipt &receipt)
	{
		REQUIRE(receipt.status == Manifest::Command::Receipt::Status::Queued);
		world.Step();
		bea.Refresh();
		REQUIRE(bea.LastResult() == Manifest::Command::Result::Succeeded);
	};
	beaDoes(bea.Provision("Bea", "Bea Co", "Wren"));
	beaDoes(bea.Buy("ItemFurs"));
	beaDoes(bea.IssueReceipt("ItemFurs"));
	REQUIRE(bea.View().receipts.size() == 1);
	beaDoes(bea.OfferReceipt(bea.View().receipts.front().receiptId));
	const std::int64_t price = bea.View().receipts.front().price;
	REQUIRE(price > 0);

	// Shown, the market watches the venue and lists the offer; bought, it is Ada's to collect.
	game.Show(ClientGame::kMarket);
	redraw();
	redraw();
	REQUIRE(game.Press("tab-receipts"));
	redraw();
	const Jettison::Ui::DocumentHandle market = game.Document(ClientGame::kMarket);
	CHECK(ui.ElementText(market, "receipt-0") == "Furs");
	CHECK(ui.ElementText(market, "receipt-price-0").find("credits") != std::string::npos);
	CHECK(ui.Problems() == 0);
	const auto &view = game.Model()->View();
	const auto furs = std::ranges::find(view.goods, "ItemFurs", &Manifest::Client::GoodRow::itemId);
	REQUIRE(furs != view.goods.end());
	const std::uint64_t held = furs->held;
	const std::int64_t credits = view.credits;
	REQUIRE(game.Press("buy-receipt-0"));
	redraw();
	CHECK(ui.ElementText(market, "status") == "Done.");
	CHECK(view.credits <= credits - price);
	REQUIRE(view.receipts.size() == 1);
	CHECK(view.receipts.front().own);
	REQUIRE(game.Press("collect-receipt-0"));
	redraw();
	CHECK(ui.ElementText(market, "status") == "Done.");
	CHECK(view.receipts.empty());
	CHECK(
	    std::ranges::find(view.goods, "ItemFurs", &Manifest::Client::GoodRow::itemId)->held ==
	    held + 1);

	// Bea's next offer, shown in each language.
	beaDoes(bea.Buy("ItemFurs"));
	beaDoes(bea.IssueReceipt("ItemFurs"));
	beaDoes(bea.OfferReceipt(bea.View().receipts.front().receiptId));
	redraw();
	for (const auto &[language, credit] :
	     {std::pair<std::string_view, std::string_view>{"fr", "crédits"},
	      {"de", "Credits"},
	      {"ja", "クレジット"}})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		game.Show(ClientGame::kMarket);
		ui.Update(0.0);
		CheckNamed(ui);
		CHECK(ui.ElementText(market, "receipt-price-0").find(credit) != std::string::npos);
		CHECK(ui.Problems() == 0);
	}
}


// The market screen's forward contracts (L21): the player's offered from the form, a field that is no
// number refused, and withdrawn; another's accepted; and the player's own, accepted by another,
// delivered with a receipt, its terms shown in each language.
TEST_CASE("The market screen offers, accepts and delivers forward contracts")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(world);
	const auto redraw = [&]
	{
		world.Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	REQUIRE(game.Press("provision"));
	redraw();
	Manifest::Client::ClientModel bea{world, Manifest::Host::HostedServices(*session)};
	const auto beaDoes = [&](const Manifest::Command::Receipt &receipt)
	{
		REQUIRE(receipt.status == Manifest::Command::Receipt::Status::Queued);
		world.Step();
		bea.Refresh();
		REQUIRE(bea.LastResult() == Manifest::Command::Result::Succeeded);
	};
	beaDoes(bea.Provision("Bea", "Bea Co", "Wren"));
	game.Show(ClientGame::kMarket);
	redraw();
	redraw();
	REQUIRE(game.Press("tab-forwards"));
	redraw();
	const Jettison::Ui::DocumentHandle market = game.Document(ClientGame::kMarket);
	const auto &view = game.Model()->View();
	const auto press = [&](std::string_view element)
	{
		REQUIRE(game.Press(element));
		redraw();
		CHECK(ui.ElementText(market, "status") == "Done.");
	};

	// The form with nothing in it names its first number.
	REQUIRE(game.Press("offer-forward-sale"));
	redraw();
	CHECK(ui.ElementText(market, "status").find("Totes") != std::string::npos);
	CHECK(view.forwards.empty());

	// Ada's own offer, withdrawn.
	REQUIRE(
	    game.Model()->OfferForward("ItemFurs", 1, 500, 2, true).status ==
	    Manifest::Command::Receipt::Status::Queued);
	redraw();
	REQUIRE(view.forwards.size() == 1);
	CHECK(view.forwards.front().margin == 100);
	CHECK(view.forwards.front().own);
	CHECK(view.forwards.front().offersSale);
	press("withdraw-forward-0");
	CHECK(view.forwards.empty());

	// Bea's wish to buy, which Ada accepts and delivers with a receipt for a tote she buys.
	beaDoes(bea.OfferForward("ItemFurs", 1, 500, 2, false));
	redraw();
	REQUIRE(view.forwards.size() == 1);
	CHECK_FALSE(view.forwards.front().own);
	CHECK_FALSE(view.forwards.front().offersSale);
	press("accept-forward-0");
	CHECK(view.forwards.front().selling);
	CHECK(view.forwards.front().accepted);
	CHECK(view.forwards.front().receiptId.empty());
	for (const auto &[language, credit] :
	     {std::pair<std::string_view, std::string_view>{"fr", "crédits"},
	      {"de", "Credits"},
	      {"ja", "クレジット"},
	      {"en", "credits"}})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		game.Show(ClientGame::kMarket);
		ui.Update(0.0);
		CheckNamed(ui);
		CHECK(ui.ElementText(market, "forward-price-0").find(credit) != std::string::npos);
		CHECK(ui.Problems() == 0);
	}
	REQUIRE(game.Model()->Buy("ItemFurs").status == Manifest::Command::Receipt::Status::Queued);
	redraw();
	REQUIRE(
	    game.Model()->IssueReceipt("ItemFurs").status == Manifest::Command::Receipt::Status::Queued);
	redraw();
	REQUIRE(view.receipts.size() == 1);
	CHECK(view.forwards.front().receiptId == view.receipts.front().receiptId);
	press("deliver-forward-0");
	CHECK(view.forwards.empty());
	CHECK(view.receipts.empty());
	bea.Refresh();
	REQUIRE(bea.View().receipts.size() == 1);
	CHECK(bea.View().receipts.front().own);
}


// The market screen's loans (L22): the player's asked for from the form against a receipt, a field that
// is no number refused, and withdrawn; another's lent, its terms in each language; and the player's
// own, lent by another, repaid.
TEST_CASE("The market screen borrows against a receipt and lends to another player")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(world);
	const auto redraw = [&]
	{
		world.Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	const auto queued = [](const Manifest::Command::Receipt &receipt)
	{ REQUIRE(receipt.status == Manifest::Command::Receipt::Status::Queued); };
	REQUIRE(game.Press("provision"));
	redraw();
	Manifest::Client::ClientModel bea{world, Manifest::Host::HostedServices(*session)};
	const auto beaDoes = [&](const Manifest::Command::Receipt &receipt)
	{
		queued(receipt);
		world.Step();
		bea.Refresh();
		REQUIRE(bea.LastResult() == Manifest::Command::Result::Succeeded);
	};
	beaDoes(bea.Provision("Bea", "Bea Co", "Wren"));
	beaDoes(bea.Buy("ItemFurs"));
	beaDoes(bea.IssueReceipt("ItemFurs"));
	queued(game.Model()->Buy("ItemFurs"));
	redraw();
	queued(game.Model()->IssueReceipt("ItemFurs"));
	game.Show(ClientGame::kMarket);
	redraw();
	redraw();
	REQUIRE(game.Press("tab-receipts"));
	redraw();
	const Jettison::Ui::DocumentHandle market = game.Document(ClientGame::kMarket);
	const auto &view = game.Model()->View();
	const auto press = [&](std::string_view element)
	{
		REQUIRE(game.Press(element));
		redraw();
		CHECK(ui.ElementText(market, "status") == "Done.");
	};
	REQUIRE(view.receipts.size() == 1);
	const std::string receipt = view.receipts.front().receiptId;

	// The form with nothing in it names its first number, and a rate past the limit is refused.
	REQUIRE(game.Press("ask-loan-0"));
	redraw();
	CHECK(ui.ElementText(market, "status").find("Credits to borrow") != std::string::npos);
	CHECK(view.loans.empty());
	CHECK(view.loanMostPercent == 35);
	CHECK(
	    game.Model()->AskLoan(receipt, 1'000, 36, 30).status !=
	    Manifest::Command::Receipt::Status::Queued);

	// Ada's own, withdrawn.
	queued(game.Model()->AskLoan(receipt, 1'000, 35, 30));
	redraw();
	REQUIRE(view.loans.size() == 1);
	CHECK(view.loans.front().own);
	CHECK(view.loans.front().interest == 28);
	CHECK(view.loans.front().value > 0);
	CHECK(view.receipts.front().pledged);
	press("withdraw-loan-0");
	CHECK(view.loans.empty());
	CHECK_FALSE(view.receipts.front().pledged);

	// Bea's, which Ada lends and Bea repays.
	REQUIRE(bea.View().receipts.size() == 1);
	beaDoes(bea.AskLoan(bea.View().receipts.front().receiptId, 1'000, 35, 30));
	redraw();
	REQUIRE(view.loans.size() == 1);
	CHECK_FALSE(view.loans.front().own);
	for (const auto &[language, credit] :
	     {std::pair<std::string_view, std::string_view>{"fr", "crédits"},
	      {"de", "Credits"},
	      {"ja", "クレジット"},
	      {"en", "credits"}})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		game.Show(ClientGame::kMarket);
		ui.Update(0.0);
		CheckNamed(ui);
		CHECK(ui.ElementText(market, "loan-terms-0").find(credit) != std::string::npos);
		CHECK(ui.Problems() == 0);
	}
	CHECK(
	    ui.ElementText(market, "loan-other-0").find("Bea Co (social score 500)") != std::string::npos);
	press("grant-loan-0");
	CHECK(view.loans.front().lent);
	CHECK(view.loans.front().dueDay > 0);
	bea.Refresh();
	beaDoes(bea.EndLoan(bea.View().loans.front().loanId));
	redraw();
	CHECK(view.loans.empty());

	// Ada's again, lent by Bea, who watches the market there, and repaid from the screen.
	queued(game.Model()->AskLoan(receipt, 1'000, 35, 30));
	redraw();
	bea.WatchMarket(true);
	bea.Refresh();
	REQUIRE(bea.View().loans.size() == 1);
	beaDoes(bea.GrantLoan(bea.View().loans.front().loanId));
	redraw();
	CHECK(
	    ui.ElementText(market, "loan-other-0").find("Bea Co (social score 510)") != std::string::npos);
	press("repay-loan-0");
	CHECK(view.loans.empty());

	// Her own score is on her company's screen alone, with the mark and its reason, in each language.
	CHECK(view.socialScore == 510);
	game.Show(ClientGame::kCompany);
	redraw();
	const Jettison::Ui::DocumentHandle company = game.Document(ClientGame::kCompany);
	CHECK(ui.ElementText(company, "social-score").starts_with("510 of 1000."));
	CHECK(ui.ElementText(company, "mark-0") == "Repaid a loan from Bea Co");
	for (const auto &[language, reason] :
	     {std::pair<std::string_view, std::string_view>{"fr", "Prêt remboursé à Bea Co"},
	      {"de", "Darlehen zurückgezahlt an Bea Co"},
	      {"ja", "Bea Coからの融資を返済した"}})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		redraw();
		CHECK(ui.ElementText(company, "mark-0") == reason);
		CheckNamed(ui);
		CHECK(ui.Problems() == 0);
	}
}


// The regions screen's credit (L30): the player's offered from the form, a field that is no number and
// a rate past the limit refused, its terms in each language, what the region owes and when it is
// judged, and its default, shown to them as to its other lenders; and withdrawn.
TEST_CASE("The regions screen offers a region credit and shows what it owes and its default")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(world);
	const auto redraw = [&]
	{
		world.Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	REQUIRE(game.Press("provision"));
	redraw();
	game.Show(ClientGame::kRegions);
	redraw();
	const Jettison::Ui::DocumentHandle regions = game.Document(ClientGame::kRegions);
	const Manifest::Client::RegionRow &region = game.Model()->View().regions.at(0);
	CHECK(ui.ElementText(regions, "crediting").find("25%") != std::string::npos);

	// The form with nothing in it names its first number, and a rate past the limit is refused.
	REQUIRE(game.Press("offer-credit-0"));
	redraw();
	CHECK(ui.ElementText(regions, "status").find("The most to lend") != std::string::npos);
	CHECK(
	    game.Model()->OfferCredit(region.regionId, 5'000, 36).status !=
	    Manifest::Command::Receipt::Status::Queued);
	REQUIRE(
	    game.Model()->OfferCredit(region.regionId, 5'000, 12).status ==
	    Manifest::Command::Receipt::Status::Queued);
	redraw();
	REQUIRE(region.credit.size() == 1);
	CHECK(
	    region.credit.front() ==
	    Manifest::Client::CreditRow{game.Model()->View().companyId, 0, 5'000, 12, 0, true, false});

	// Drawn on, it is judged as its month ends, and in default says so.
	Manifest::World::CreditLine &line =
	    world.Registry()
	        .get<Manifest::World::Borrowing>(Manifest::Host::HostedServices(*session).identities.Find(
	            Manifest::World::Kind::Region, region.regionId))
	        .lines.front();
	line.owed = 1'234;
	line.since = 1;
	redraw();
	CHECK(region.credit.front().judgedDay == 31);
	CHECK(ui.ElementText(regions, "credit-state-0-0").find("day 31") != std::string::npos);
	for (const auto &[language, terms] :
	     {std::pair<std::string_view, std::string_view>{"fr", "crédits au plus"},
	      {"de", "Credits geschuldet"},
	      {"ja", "クレジット"},
	      {"en", "owed 1,234 of up to 5,000 credits, at 12% a year"}})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		game.Show(ClientGame::kRegions);
		ui.Update(0.0);
		CheckNamed(ui);
		CHECK(ui.ElementText(regions, "credit-terms-0-0").find(terms) != std::string::npos);
		CHECK(ui.Problems() == 0);
	}
	line.defaulted = true;
	redraw();
	CHECK(region.credit.front().defaulted);
	CHECK(region.credit.front().judgedDay == 0);
	CHECK(ui.ElementText(regions, "credit-state-0-0").find("In default") != std::string::npos);

	// Withdrawn, what is owed stays owed.
	REQUIRE(game.Press("withdraw-credit-0-0"));
	redraw();
	CHECK(ui.ElementText(regions, "status") == "Done.");
	REQUIRE(region.credit.size() == 1);
	CHECK(region.credit.front().limit == 0);
	CHECK(region.credit.front().owed == 1'234);
}


// The market screen's auctions (L24): none shown until goods are seized there, then another's bid on at
// the least it takes, its terms in each language, and won by receipt.
TEST_CASE("The market screen bids for goods seized from another player")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	const auto &identities = Manifest::Host::HostedServices(*session).identities;
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(world);
	const auto redraw = [&]
	{
		world.Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	REQUIRE(game.Press("provision"));
	redraw();
	Manifest::Client::ClientModel bea{world, Manifest::Host::HostedServices(*session)};
	const auto beaDoes = [&](const Manifest::Command::Receipt &receipt)
	{
		REQUIRE(receipt.status == Manifest::Command::Receipt::Status::Queued);
		world.Step();
		bea.Refresh();
		REQUIRE(bea.LastResult() == Manifest::Command::Result::Succeeded);
	};
	beaDoes(bea.Provision("Bea", "Bea Co", "Wren"));
	beaDoes(bea.Buy("ItemFurs"));
	beaDoes(bea.IssueReceipt("ItemFurs"));
	game.Show(ClientGame::kMarket);
	redraw();
	redraw();
	REQUIRE(game.Press("tab-auctions"));
	redraw();
	const Jettison::Ui::DocumentHandle market = game.Document(ClientGame::kMarket);
	const auto &view = game.Model()->View();
	CHECK(view.auctions.empty());

	// Bea's account emptied, her receipt is seized as the day ends.
	world.Registry()
	    .get<Manifest::World::Account>(
	        identities.Require(Manifest::World::Kind::CompanyAccount, "Company2"))
	    .balance = 0;
	Manifest::Host::ForwardTo(world, std::uint64_t{60} * 86'400);
	redraw();
	REQUIRE(view.auctions.size() == 1);
	CHECK(view.auctions.front().bid == 0);
	CHECK_FALSE(view.auctions.front().leading);
	CHECK_FALSE(view.auctions.front().own);
	bea.Refresh();
	REQUIRE(bea.View().auctions.size() == 1);
	CHECK(bea.View().auctions.front().own);
	const std::int64_t least = view.auctions.front().least;
	REQUIRE(game.Press("bid-auction-0"));
	redraw();
	CHECK(ui.ElementText(market, "status") == "Done.");
	CHECK(view.auctions.front().bid == least);
	CHECK(view.auctions.front().leading);
	for (const auto &[language, day] :
	     {std::pair<std::string_view, std::string_view>{"fr", "jour"},
	      {"de", "Tag"},
	      {"ja", "日目"},
	      {"en", "day"}})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		game.Show(ClientGame::kMarket);
		ui.Update(0.0);
		CheckNamed(ui);
		CHECK(ui.ElementText(market, "auction-end-0").find(day) != std::string::npos);
		CHECK(ui.Problems() == 0);
	}

	// Closed, the goods are the player's.
	Manifest::Host::ForwardTo(world, 4 * std::uint64_t{60} * 86'400);
	redraw();
	CHECK(view.auctions.empty());
	REQUIRE(view.receipts.size() == 1);
	CHECK(view.receipts.front().own);
}


// The controls screen's table of inputs, in every language: a cell pressed listens, the input fed is
// its control's from then on, Escape gives it up, and each is put back to its defaults.
TEST_CASE("The controls screen lists each control's inputs and remaps one by pressing the new input")
{
	using Jettison::Input::Device;
	using Jettison::Input::InputCode;
	using Jettison::Input::Keys::Character;
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;

	// The shell's input as the client finds it, on a frame of the shell's own.
	Jettison::Input::InputSystem input;
	Jettison::Input::DefineShellActions(input);
	const Jettison::Input::ActionId quickSave = input.Action("quicksave");
	input.PushContext("shell");
	ClientGame game{session->GetGame()};
	game.UseInput(input);
	game.OpenScreens(ui);
	game.Attach(session->World());
	game.Show(ClientGame::kControls);
	const auto frame = [&]
	{
		input.Poll();
		game.HearBinding();
		game.Present();
		ui.Update(0.0);
	};
	const auto text = [&](std::string_view element)
	{ return ui.ElementText(game.Document(ClientGame::kControls), element); };
	const auto press = [&](std::string_view element)
	{
		REQUIRE(game.Press(element));
		frame();
	};
	const auto feed = [&](InputCode code, bool down)
	{
		input.SetButton(code, down);
		frame();
	};
	constexpr InputCode kCross = Jettison::Input::Gamepad::A;
	constexpr InputCode kL2 = Jettison::Input::Gamepad::LeftTrigger;
	feed(kCross, false);
	CHECK(text("bind-throttleUp-keyboard") == "W");
	CHECK(text("bind-throttleUp-gamepad") == "RT / R2");
	CHECK(text("bind-throttleUp-joystick") == "-");
	CHECK(text("bind-pitchDown-gamepad") == "Left stick up");
	CHECK(text("bind-throttleLever-joystick") == "Joystick 1 axis 2");
	CHECK(text("bind-dock-joystick") == "Joystick 1 button 3");
	CHECK(text("bind-quickSave-keyboard") == "F5");
	CHECK(text("bind-cameraLeft-keyboard") == "A");
	CHECK(text("bind-console-keyboard") == "Backtick");

	// Another device's input is passed over and the cell listens on; its own is taken, from the
	// control that had it, and the row says so.
	press("bind-assist-gamepad");
	CHECK(text("bind-assist-gamepad") == "Press a button...");
	input.SetButton(Character('t'), false);
	frame();
	feed(Character('t'), true);
	CHECK(text("bind-assist-gamepad") == "Press a button...");
	input.SetAxis(kL2, 0.0f);
	frame();
	input.SetAxis(kL2, 1.0f);
	frame();
	CHECK(text("bind-assist-gamepad") == "LT / L2");
	CHECK(text("bind-throttleDown-gamepad") == "-");
	CHECK(text("bind-assist-note") == "Taken from: Throttle down");
	input.SetAxis(kL2, 0.0f);

	// Escape gives up, and so does Cancel: the cell is as it was and the input does its own again.
	input.SetButton(Jettison::Input::Keys::Escape, false);
	press("bind-view-keyboard");
	feed(Jettison::Input::Keys::Escape, true);
	CHECK(text("bind-view-keyboard") == "V");
	CHECK_FALSE(input.Listening());
	press("bind-view-keyboard");
	press("bind-view-cancel");
	CHECK(text("bind-view-keyboard") == "V");
	CHECK_FALSE(input.Listening());

	// "Back" moved to another key leaves Escape to give up by, and no control on it; the mouse alone
	// undoes it.
	input.SetButton(Jettison::Input::Keys::Escape, false);
	input.SetButton(Character('b'), false);
	press("bind-back-keyboard");
	feed(Character('b'), true);
	CHECK(text("bind-back-keyboard") == "B");
	press("bind-view-keyboard");
	feed(Jettison::Input::Keys::Escape, true);
	CHECK(text("bind-view-keyboard") == "V");
	press("bind-back-reset");
	CHECK(text("bind-back-keyboard") == "Escape");

	// The key heard saves nothing as it is put on the quick save, and does when next pressed.
	input.SetButton(Jettison::Input::Keys::F6, false);
	press("bind-quickSave-keyboard");
	feed(Jettison::Input::Keys::F6, true);
	CHECK(text("bind-quickSave-keyboard") == "F6");
	CHECK_FALSE(input.WasPressedThisFrame(quickSave));
	frame();
	CHECK_FALSE(input.WasPressedThisFrame(quickSave));
	feed(Jettison::Input::Keys::F6, false);
	feed(Jettison::Input::Keys::F6, true);
	CHECK(input.WasPressedThisFrame(quickSave));

	// One put back takes its default from the control that has it; then every one.
	press("bind-throttleUp-reset");
	CHECK(text("bind-throttleDown-gamepad") == "LT / L2");
	CHECK(text("bind-assist-gamepad") == "-");
	press("bind-reset-all");
	CHECK(text("bind-assist-gamepad") == "Y / Triangle");
	CHECK(text("bind-quickSave-keyboard") == "F5");

	// The screen put away stops the listening.
	press("bind-view-keyboard");
	game.Show(ClientGame::kStart);
	frame();
	CHECK_FALSE(input.Listening());
	game.Show(ClientGame::kControls);

	for (const std::string_view language : {"en", "fr", "de", "ja"})
	{
		CAPTURE(language);
		ui.SetLanguage(language);

		press("bind-liftUp-joystick");
		CHECK(text("bind-liftUp-joystick") == ui.Strings().Text("manifest.controls.press.joystick"));
		press("bind-liftUp-cancel");
		press("bind-view-keyboard");
		feed(Character('g'), false);
		feed(Character('g'), true);
		CHECK_FALSE(text("bind-view-note").empty());
		feed(Character('g'), false);
		press("bind-reset-all");
		CHECK(ui.Problems() == 0);
	}
}


// A text that asks for a control names what it is on now (Jettison's docs/ui.md, "Naming an input"),
// and no text of any language names a control there is not.
TEST_CASE("The client's texts name the inputs their controls are on, remapped or not")
{
	using Jettison::Input::Keys::Character;
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	Jettison::Input::InputSystem input;
	Jettison::Input::DefineShellActions(input);
	ClientGame game{session->GetGame()};
	game.UseInput(input);
	ui.SetInput(input);
	game.OpenScreens(ui);
	game.Attach(session->World());
	game.Show(ClientGame::kControls);
	const auto text = [&](std::string_view screen, std::string_view element)
	{
		game.Present();
		ui.Update(0.0);
		return ui.ElementText(game.Document(screen), element);
	};
	const auto names = [](const std::string &shown, std::string_view key)
	{ return shown.find(std::format(">{}</key>", key)) != std::string::npos; };
	const auto action = [&input](std::string_view name) { return input.Action(name); };

	std::string intro = text(ClientGame::kControls, "controls-intro");
	for (const std::string_view key : {"W", "S", "D-pad up", "D-pad down", "X"})
		CHECK(names(intro, key));
	CHECK(names(text(ClientGame::kHelm, "helm-auto-dock"), "G"));
	CHECK(names(text(ClientGame::kHelm, "turn-screen"), "Escape"));

	input.Rebind("helm", action("throttle_ramp"), {{Character('i'), Character('k')}});
	input.Rebind("helm", action("helm_dock"), {{Character('h')}});
	input.Rebind("shell", action("back"), {});
	intro = text(ClientGame::kControls, "controls-intro");
	CHECK(names(intro, "I"));
	CHECK(names(intro, "K"));
	CHECK_FALSE(names(intro, "W"));
	CHECK(names(text(ClientGame::kHelm, "helm-auto-dock"), "H"));
	CHECK(names(text(ClientGame::kHelm, "turn-screen"), "not set"));
	input.ResetBindings("helm", action("helm_dock"));

	std::vector<std::string> keyed;
	for (const auto &[key, entry] : Jettison::Ui::StringTable::Entries(files, "en"))
		if (entry.find("<key ") != std::string::npos)
			keyed.push_back(key);
	CHECK(keyed.size() >= 5);
	for (const std::string_view language : {"en", "fr", "de", "ja"})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		CHECK(names(text(ClientGame::kHelm, "helm-auto-dock"), "G"));

		// Every text of the language that names a control: its markup read, and its action one there
		// is.
		std::string body;
		for (const auto &[key, entry] : Jettison::Ui::StringTable::Entries(files, language))
		{
			CAPTURE(key);
			const bool named = entry.find("<key ") != std::string::npos;
			CHECK(named == (std::ranges::find(keyed, key) != keyed.end()));
			if (named)
				body += std::format("<p>[[{}]]</p>", key);
		}
		Rml::ElementDocument *pDocument = ui.Context().LoadDocumentFromMemory(
		    std::format(
		        "<rml><head><link type=\"text/rcss\" "
		        "href=\"/ui/base.rcss\"/></head><body>{}</body></rml>",
		        body));
		REQUIRE(pDocument != nullptr);
		ui.Update(0.0);
		CheckNamed(ui);
		pDocument->Close();
		CHECK(ui.Problems() == 0);
	}
}


// The helm's HUD: taken from the travel screen, shown while the helm is held with the ship's speed and
// the berth it holds, its limits met or not, in every language, and gone once the helm is left.
TEST_CASE("The helm's panel shows the ship's speed and berth while the player holds a helm")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(session->World());
	const auto redraw = [&]
	{
		session->World().Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	REQUIRE(game.Press("provision"));
	redraw();

	// The HUD turned off, so the panel has the readings.
	game.Control("hud", 1);
	const Jettison::Ui::DocumentHandle helm = game.Document(ClientGame::kHelm);
	CHECK_FALSE(ui.IsShown(helm));

	game.Show(ClientGame::kTravel);
	ui.Update(0.0);
	REQUIRE(game.Press("take-helm"));
	redraw();
	REQUIRE(game.Model()->AtHelm());
	CHECK(ui.IsShown(helm));

	// The screen it was taken from gives way to the view, until it is asked for.
	const Jettison::Ui::DocumentHandle travel = game.Document(ClientGame::kTravel);
	CHECK_FALSE(ui.IsShown(travel));
	REQUIRE(game.Press("turn-screen"));
	CHECK(ui.IsShown(travel));
	REQUIRE(game.Press("turn-screen"));
	CHECK_FALSE(ui.IsShown(travel));

	// Each of a pair of spans is in the document, and RmlUi hides the one its condition refuses.
	const auto shown = [&](std::string_view id)
	{
		const Rml::Element *pElement = ui.Context().GetRootElement()->GetElementById(std::string{id});
		return pElement != nullptr && pElement->IsVisible();
	};
	CHECK(ui.ElementText(helm, "helm-speed") == "0.0");
	CHECK(ui.ElementText(helm, "helm-assist-on") == "Flight assist: on");
	CHECK(shown("helm-assist-on"));
	CHECK_FALSE(shown("helm-assist-off"));

	// Docked, it rests on its berth: every limit is met.
	CHECK_FALSE(ui.ElementText(helm, "helm-distance").empty());
	CHECK(ui.ElementText(helm, "helm-across-met") == "met");
	CHECK(shown("helm-across-met"));
	CHECK_FALSE(shown("helm-across-unmet"));
	CHECK(shown("helm-closing-met"));
	CHECK_FALSE(shown("helm-closing-unmet"));
	CHECK(ui.Problems() == 0);
	ui.SetLanguage("de");
	ui.Update(0.0);
	CHECK(ui.ElementText(helm, "helm-assist-on") == "Flugassistent: an");
	CHECK(ui.ElementText(helm, "helm-speed") == "0,0");
	ui.SetLanguage("en");

	for (const std::string_view language : {"fr", "de", "ja"})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		ui.Update(0.0);
		CheckNamed(ui);
		CHECK(ui.Problems() == 0);
	}
	ui.SetLanguage("en");

	// What its hull costs it, in each language: the last contact, the repairs it carries and what it
	// owes here, at the helm and on the travel screen, and the panel still within a frame of 720 lines.
	const entt::entity ship = game.Model()->ShipEntity();
	entt::registry &registry = session->World().Registry();
	for (const std::string_view id : {"helm-hard", "helm-contact", "helm-repairs", "helm-owed"})
		CHECK_FALSE(shown(id));
	registry.emplace<Manifest::World::Damage>(ship, 900);
	registry.emplace<Manifest::World::Arrears>(ship, 16'000);
	registry.emplace<Manifest::World::HardContact>(ship, session->World().Clock().Step(), 6.0, 16'000);

	// And, on the travel screen, that its air is running out and what a rescue would cost (D-209).
	CHECK_FALSE(shown("travel-air"));
	std::vector<double> &tanks = registry.get<Manifest::World::LifeSupport>(ship).tanks;
	const std::vector<double> full = tanks;
	std::ranges::fill(tanks, 0.0);
	tanks.front() = 2.0;

	// And that it is all but out of pellets, and what having some brought costs (L132).
	CHECK_FALSE(shown("fuel-low"));
	registry.get<Manifest::World::Fuel>(ship).pellets = 0.0;
	redraw();
	CHECK(ui.ElementText(travel, "fuel-low")
	          .starts_with(
	              "The ship has less than a quarter of its fuel pellets. Fuel can be brought to it at "
	              "once, for 8,750 credits: "));
	CHECK(
	    ui.ElementText(travel, "travel-air") ==
	    "The ship has air for 2.0 days. If it runs out in space, a tug takes the ship to the nearest "
	    "station for 5,000 credits.");
	CHECK(
	    ui.ElementText(helm, "helm-contact") == "Hard contact at 6.0 m/s: 16,000 credits of repairs.");
	CHECK(ui.ElementText(helm, "helm-repairs") == "Repairs to pay at the next dock: 900 credits.");
	CHECK(ui.ElementText(helm, "helm-owed") == "To pay here before the ship leaves: 16,000 credits.");
	ui.SetSize(1280, 720);
	REQUIRE(game.Press("turn-screen"));
	for (const std::string_view language : {"fr", "de", "ja", "en"})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		ui.Update(0.0);
		CheckNamed(ui);
		for (const std::string_view id :
		     {"helm-contact", "helm-repairs", "helm-owed", "travel-contact", "travel-repairs",
		      "travel-owed", "travel-air", "fuel-low"})
		{
			CAPTURE(id);
			CHECK(shown(id));
		}
		Rml::Element *pPanel = ui.Context().GetRootElement()->GetElementById("helm");
		REQUIRE(pPanel != nullptr);
		CHECK(pPanel->GetAbsoluteTop() >= 0.0f);
		CHECK(ui.Problems() == 0);
	}
	REQUIRE(game.Press("call-fuel"));
	redraw();
	CHECK(registry.get<const Manifest::World::Fuel>(ship).pellets == doctest::Approx(3.125));
	REQUIRE(game.Press("turn-screen"));
	ui.SetSize(kWidth, kHeight);
	registry.remove<Manifest::World::Damage, Manifest::World::Arrears, Manifest::World::HardContact>(
	    ship);
	tanks = full;
	redraw();
	for (const std::string_view id :
	     {"helm-contact", "helm-repairs", "helm-owed", "travel-air", "fuel-low"})
	{
		CAPTURE(id);
		CHECK_FALSE(shown(id));
	}

	// Let go of its pad, then the helm left: the HUD goes with it.
	REQUIRE(game.Press("undock"));
	redraw();
	CHECK(game.Model()->LastResult() == Manifest::Command::Result::Succeeded);
	REQUIRE(game.Press("leave-helm"));
	redraw();
	CHECK_FALSE(game.Model()->AtHelm());
	CHECK_FALSE(ui.IsShown(helm));
	CHECK(ui.IsShown(travel));
	CHECK(ui.Problems() == 0);
}


TEST_CASE("The HUD has the helm's readings over the view, apart in every language, and gives them back")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(session->World());
	const auto redraw = [&]
	{
		session->World().Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	const auto element = [&](std::string_view id)
	{ return ui.Context().GetRootElement()->GetElementById(std::string{id}); };
	const auto shown = [&](std::string_view id)
	{
		const Rml::Element *pElement = element(id);
		return pElement != nullptr && pElement->IsVisible(true);
	};
	REQUIRE(game.Press("provision"));
	redraw();
	const Jettison::Ui::DocumentHandle hud = game.Document(ClientGame::kHud);
	CHECK_FALSE(ui.IsShown(hud));
	game.Show(ClientGame::kTravel);
	REQUIRE(game.Press("take-helm"));
	redraw();
	REQUIRE(game.Model()->AtHelm());

	// The HUD is not a screen to be shown as one.
	game.Show(ClientGame::kHud);
	CHECK(game.Shown() == ClientGame::kTravel);

	// On from the start: the panel keeps its buttons alone. A screen over the view, or the setting
	// turned off, takes it away and gives the panel its readings back.
	const auto on = [&](bool expected)
	{
		redraw();
		CHECK(ui.IsShown(hud) == expected);
		CHECK(shown("helm-speed") == !expected);
		CHECK(shown("undock"));
	};
	on(true);
	REQUIRE(game.Press("turn-screen"));
	on(false);
	REQUIRE(game.Press("turn-screen"));
	on(true);
	game.Show(ClientGame::kControls);
	redraw();
	CHECK(shown("hud-setting"));
	REQUIRE(game.Press("hud-turn"));
	REQUIRE(game.Press("turn-screen"));
	on(false);

	// The screen put away has nothing to press.
	CHECK_FALSE(game.Press("hud-turn"));
	REQUIRE(game.Press("turn-screen"));
	REQUIRE(game.Press("hud-turn"));
	REQUIRE(game.Press("turn-screen"));
	on(true);

	// Clamped, nothing is below it, no limit is to be met and no thrust is felt.
	CHECK(ui.ElementText(hud, "hud-speed") == "0.0");
	CHECK(ui.ElementText(hud, "hud-mass") == "4,000");
	for (const std::string_view id :
	     {"hud-height", "hud-limits", "hud-felt", "hud-hard", "hud-contact", "hud-repairs", "hud-owed",
	      "hud-shield", "hud-auto-dock", "hud-drift", "hud-berth"})
	{
		CAPTURE(id);
		CHECK_FALSE(shown(id));
	}

	// Let go of its pad and come down on it too fast, owing for the last time.
	const entt::entity ship = game.Model()->ShipEntity();
	entt::registry &registry = session->World().Registry();
	REQUIRE(game.Press("undock"));
	redraw();
	for (int step = 0; step < 60 * 10 && registry.all_of<Jettison::Dock::Docking>(ship); ++step)
		redraw();
	REQUIRE_FALSE(registry.all_of<Jettison::Dock::Docking>(ship));
	REQUIRE(game.Press("land"));
	redraw();
	Jettison::Physics::FlightControls down;
	down.linear.y = -0.04f;
	const Manifest::Client::HelmReadout &readout = game.Model()->Readout();
	for (int step = 0; step < 60 * 20 && !(readout.hard && readout.low); ++step)
	{
		(void)game.Model()->Pilot(down);
		redraw();
	}
	REQUIRE(readout.hard);
	registry.emplace<Manifest::World::Damage>(ship, 900);
	registry.emplace<Manifest::World::Arrears>(ship, 16'000);
	registry.emplace<Manifest::World::HardContact>(ship, session->World().Clock().Step(), 6.0, 16'000);
	redraw();
	REQUIRE(readout.over);
	CHECK(ui.ElementText(hud, "hud-above") == std::format("{:.1f}", readout.above));
	CHECK(ui.ElementText(hud, "hud-contact") == "Hard contact at 6.0 m/s: 16,000 credits of repairs.");
	CHECK(element("hud-height")->IsClassSet("danger"));
	CHECK(element("hud-height")->IsClassSet("near"));

	// Each group within the frame, and clear of the others and of the panels, with every reading shown.
	struct Edges
	{
		float left, top, right, bottom;
	};
	const auto edges = [&](std::string_view id) -> Edges
	{
		Rml::Element *pElement = element(id);
		REQUIRE(pElement != nullptr);
		CHECK(pElement->IsVisible(true));
		const Rml::Vector2f at = pElement->GetAbsoluteOffset(Rml::BoxArea::Border);
		const Rml::Vector2f size = pElement->GetBox().GetSize(Rml::BoxArea::Border);
		return {at.x, at.y, at.x + size.x, at.y + size.y};
	};
	constexpr std::array<std::string_view, 7> kGroups{
	    "hud-stores", "hud-alerts", "hud-flight", "hud-limits", "hud-height", "helm", "flight"};
	for (const auto &[width, height] :
	     {std::pair{1280, 720}, std::pair{1920, 1080}, std::pair{2560, 1080}})
	{
		ui.SetSize(width, height);
		for (const std::string_view language : {"fr", "de", "ja", "en"})
		{
			CAPTURE(width);
			CAPTURE(language);
			ui.SetLanguage(language);
			ui.Update(0.0);
			CheckNamed(ui);
			std::array<Edges, kGroups.size()> boxes{};
			std::ranges::transform(kGroups, boxes.begin(), edges);
			for (std::size_t one = 0; one < kGroups.size(); ++one)
			{
				CAPTURE(kGroups[one]);
				CHECK(boxes[one].left >= 0.0f);
				CHECK(boxes[one].top >= 0.0f);
				CHECK(boxes[one].right <= static_cast<float>(width));
				CHECK(boxes[one].bottom <= static_cast<float>(height));
				for (std::size_t two = one + 1; two < kGroups.size(); ++two)
				{
					CAPTURE(kGroups[two]);
					const bool apart =
					    boxes[one].right <= boxes[two].left || boxes[two].right <= boxes[one].left ||
					    boxes[one].bottom <= boxes[two].top || boxes[two].bottom <= boxes[one].top;
					CHECK(apart);
				}
			}
			CHECK(ui.Problems() == 0);
		}
	}

	// The helm left, it goes.
	registry.remove<Manifest::World::Damage, Manifest::World::Arrears, Manifest::World::HardContact>(
	    ship);
	REQUIRE(game.Press("leave-helm"));
	redraw();
	CHECK_FALSE(ui.IsShown(hud));
	CHECK(ui.Problems() == 0);
}


// The server picker: shown first when the client is given one, listing the servers saved, a refusal
// shown in the player's words, and the world here played from it; in every language.
TEST_CASE("The server picker lists the servers saved, says why it refuses, and gives way to the game")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	const Manifest::Test::TempFile own{
	    "version: 1\nservers:\n  - endpoint: 127.0.0.1:47720\n    key: " +
	    Jettison::Net::GenerateServerKey().publicKey +
	    "\n    name: Home\n    token: " + Jettison::Net::GenerateToken() + "\n"};
	const Manifest::Test::TempFile shipped{"version: 1\nservers: []\n"};

	ClientGame game{session->GetGame(), ServerPicker{own.Path(), shipped.Path()}};
	game.OpenScreens(ui);
	game.Attach(session->World());
	ui.Update(0.0);
	const Jettison::Ui::DocumentHandle servers = game.Document(ClientGame::kServers);
	CHECK(game.Shown() == ClientGame::kServers);
	CHECK(ui.ElementText(servers, "server-0") == "Home");
	CHECK(ui.ElementText(servers, "endpoint-0") == "127.0.0.1:47720");

	// Saving with nothing typed is refused in the player's words.
	REQUIRE(game.Press("add-server"));
	ui.Update(0.0);
	CHECK(ui.ElementText(servers, "status") == "Give the server a name.");
	CHECK(ui.Problems() == 0);

	for (const std::string_view language : {"fr", "de", "ja"})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		ui.Update(0.0);
		CheckNamed(ui);
		CHECK(ui.Problems() == 0);
	}
	ui.SetLanguage("en");

	// Playing here gives up a connection still waiting for its welcome: no server answers this one.
	REQUIRE(game.Press("connect-0"));
	game.Attach(session->World());
	REQUIRE(game.Model()->Connection() != nullptr);
	REQUIRE(game.Press("play-here"));
	CHECK(game.Shown() == ClientGame::kStart);
	CHECK(game.Model() == nullptr);
	game.Attach(session->World());
	CHECK(game.Model()->Connection() == nullptr);
	ui.Update(0.0);
	REQUIRE(game.Press("provision"));
	session->World().Step();
	game.Model()->Refresh();
	CHECK(game.Model()->View().provisioned);
	game.Show(ClientGame::kServers);
	ui.Update(0.0);

	// Played here, the start screen follows, and the picker stays there while nothing is connected.
	REQUIRE(game.Press("play-here"));
	ui.Update(0.0);
	CHECK(game.Shown() == ClientGame::kStart);
	CHECK_FALSE(ui.IsShown(servers));
	game.Show(ClientGame::kServers);
	CHECK(game.Shown() == ClientGame::kServers);
}


// A language chosen closes every document read before, which RmlUi keeps until its next update. Before
// the engine's patch a list that grew there left its rows' names behind, for whatever element was next
// made in their memory.
TEST_CASE("A closed document's lists are not filled again as they grow")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(session->World());
	const auto present = [&]
	{
		game.Model()->Refresh();
		game.Present();
	};
	present();
	ui.Update(0.0);
	REQUIRE(game.Press("provision"));
	session->World().Step();
	present();
	ui.Update(0.0);

	// None is read in their place, so an element made is a closed one's.
	while (ui.Context().GetNumDocuments() > 0)
		ui.Context().GetDocument(0)->Close();
	game.Model()->AddStop(game.Model()->View().ships.at(0).shipId);
	present();
	const ElementCounter elements;
	ui.Update(0.0);
	CHECK(elements.made == 0);
	CHECK(ui.Problems() == 0);
}


#ifdef MANIFEST_STEADY_DIRECTORY
TEST_CASE("The autopilot screen offers the content's policy scripts, and says when one failed (L39)")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {MANIFEST_STEADY_DIRECTORY}, "trading"});
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	files.AddMount({"mod:steady", MANIFEST_STEADY_DIRECTORY});
	ui.SetLanguage("en");
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(session->World());
	const auto redraw = [&]
	{
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	// An element's words with its spans, of which one not shown is styled after its data-if.
	const auto text = [&](const std::string &element)
	{ return ui.ElementText(game.Document(ClientGame::kAutopilot), element); };
	redraw();
	REQUIRE(game.Press("provision"));
	session->World().Step();
	redraw();
	game.Show(ClientGame::kAutopilot);
	redraw();
	MANIFEST_CHECK_CONTAINS(text("script-0"), "''\">Its own judgement<");
	REQUIRE(game.Press("script-turn-0"));
	redraw();
	MANIFEST_CHECK_CONTAINS(text("script-0"), "''\">Steady hand<");
	REQUIRE(game.Press("enabled-turn-0"));
	redraw();
	REQUIRE(game.Press("apply-0"));
	session->World().Step();
	const Manifest::Query::ShipView &ship = game.Model()->Snapshot().companies.at(0).ships.at(0);
	entt::registry &registry = session->World().Registry();
	auto &job =
	    registry.get<Manifest::World::Job>(Manifest::Host::HostedServices(*session).identities.Require(
	        Manifest::World::Kind::Ship, ship.shipId));
	job = {};
	job.phase = Manifest::World::Phase::Blocked;
	job.blockage = Manifest::World::Blockage::ScriptFailed;
	redraw();
	MANIFEST_CHECK_CONTAINS(
	    text("held-by-0"), "'ScriptFailed'\">Waiting: the script that chooses its trades failed.");
	CHECK(ui.Problems() == 0);
}
#endif


// It does not count the UI's problems: as a list shrinks, RmlUi may fill a row once more before it
// takes it away, by where the two lie in memory, and warns of an index past the end.
TEST_CASE("A standing route is made on the autopilot screen, and lists drawn again leave it be (L46)")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(session->World());
	const auto redraw = [&]
	{
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	redraw();
	REQUIRE(game.Press("provision"));
	session->World().Step();
	redraw();
	REQUIRE(game.Model()->View().provisioned);
	game.Show(ClientGame::kAutopilot);
	redraw();

	REQUIRE(game.Press("stop-add-0"));
	redraw();
	REQUIRE(game.Press("stop-add-0"));
	redraw();
	redraw();
	REQUIRE(game.Press("stop-add-0"));
	redraw();
	// The lists drawn again in another language change nothing.
	for (const char *pLanguage : {"de", "ja", "en"})
	{
		ui.SetLanguage(pLanguage);
		redraw();
		redraw();
	}
	const auto unchanged = [&]
	{
		const std::vector<Manifest::Client::StopRow> &stops = game.Model()->View().ships.at(0).stops;
		REQUIRE(stops.size() == 3);
		CHECK(stops[0].venueId == "VenueKaupangr");
		CHECK(stops[1].venueId == "VenueAndvari");
		CHECK(stops[2].venueId == "VenueBreidablik");
		for (std::size_t at = 0; at < stops.size(); ++at)
			for (const auto &[list, id] :
			     {std::pair{"venue", stops[at].venueId}, std::pair{"item", stops[at].itemId}})
			{
				CAPTURE(at);
				auto *pList = rmlui_dynamic_cast<Rml::ElementFormControlSelect *>(
				    ui.Context().GetRootElement()->GetElementById(
				        std::format("stop-{}-0-{}", list, at)));
				REQUIRE(pList != nullptr);
				CHECK(pList->GetValue() == id);
				CHECK(
				    pList->GetOption(pList->GetSelection())->GetAttribute<Rml::String>("value", "") ==
				    id);
			}
	};
	unchanged();

	// Nor do markets that go and come, one of a stop's among them.
	{
		auto &held = session->World().Registry().get<Manifest::World::Reports>(
		    session->World().Registry().view<Manifest::World::Reports>().front());
		const std::vector<Manifest::World::Report> known = held.reports;
		std::erase_if(
		    held.reports, [](const Manifest::World::Report &report)
		    { return report.venueId == "VenueAndvari" || report.venueId == "VenueFensalir"; });
		redraw();
		redraw();
		unchanged();
		held.reports = known;
		redraw();
		redraw();
		unchanged();
	}
	REQUIRE(game.Press("stop-drop-0-2"));
	redraw();
	Choose(ui, "stop-item-0-0", "ItemFurs");
	redraw();
	Choose(ui, "stop-item-0-1", "ItemFurs");
	redraw();
	Choose(ui, "stop-venue-0-1", "VenueBreidablik");
	redraw();
	for (const char *pButton :
	     {"stop-more-0-0", "stop-dearer-0-0", "stop-cheaper-0-1", "scouting-turn-0"})
		REQUIRE(game.Press(pButton));
	redraw();
	CHECK(ui.ElementText(game.Document(ClientGame::kAutopilot), "stop-totes-0-0") == "up to 21 totes");

	// A good it may sell for less than it cost is named, before the route is set and after.
	game.Model()->AdjustStop(game.Model()->View().ships.at(0).shipId, 1, "price", -90);
	redraw();
	const auto warned = [&]
	{
		return ui.ElementText(game.Document(ClientGame::kAutopilot), "under-cost-0-0") ==
		       "Furs may be sold for less than you paid.";
	};
	CHECK(warned());
	REQUIRE(game.Press("apply-0"));
	session->World().Step();
	redraw();
	CHECK(warned());
	const Manifest::Query::ShipView &routed = game.Model()->Snapshot().companies.at(0).ships.at(0);
	REQUIRE(routed.route);
	REQUIRE(routed.route->stops.size() == 2);
	CHECK(routed.route->stops[0].venueId == "VenueKaupangr");
	CHECK(routed.route->stops[0].itemId == "ItemFurs");
	CHECK(routed.route->stops[0].totes == 21);
	CHECK(routed.route->stops[1].venueId == "VenueBreidablik");
	CHECK(routed.route->stops[1].side == Manifest::World::Side::Sell);
	CHECK(routed.policy->scouting);
	CHECK_FALSE(game.Model()->View().ships.at(0).edited);
	REQUIRE(game.Press("stop-drop-0-1"));
	redraw();
	REQUIRE(game.Press("stop-drop-0-0"));
	redraw();
	REQUIRE(game.Press("apply-0"));
	session->World().Step();
	redraw();
	CHECK_FALSE(game.Model()->Snapshot().companies.at(0).ships.at(0).route);
}


TEST_CASE("A form shows what it sends after the language changes, and each venue keeps its own denial")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "governance"});
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(session->World());
	const auto redraw = [&]
	{
		session->World().Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	redraw();
	CHECK(Shown(ui, "ship") == "Kestrel");
	Type(ui, "ship", "Wren");
	ui.SetLanguage("fr");
	ui.Update(0.0);
	CHECK(Shown(ui, "ship") == "Wren");
	CHECK(Shown(ui, "company") == "Ada Co");
	REQUIRE(game.Press("provision"));
	redraw();
	REQUIRE(game.Model()->View().provisioned);
	CHECK(game.Model()->View().ships.front().displayName == "Wren");

	// Two other companies to deny.
	for (const char *pName : {"Bea", "Cai"})
	{
		Manifest::Client::ClientModel other{session->World(), Manifest::Host::HostedServices(*session)};
		REQUIRE(
		    other.Provision(pName, std::string{pName} + " Co", "Lark").status ==
		    Manifest::Command::Receipt::Status::Queued);
		redraw();
	}

	// Two private ports run by a government of the player's (fixture bootstrap), a company chosen at
	// each before either is denied.
	const Manifest::Host::Services services = Manifest::Host::HostedServices(*session);
	entt::registry &registry = session->World().Registry();
	const std::string governorId = registry
	                                   .get<Manifest::World::Region>(services.identities.Require(
	                                       Manifest::World::Kind::Region, "RegionGlaukosWest"))
	                                   .governorId;
	registry
	    .get<Manifest::World::Organisation>(
	        services.identities.Require(Manifest::World::Kind::Organisation, governorId))
	    .principalId = game.Model()->View().principal;
	for (const char *pVenue : {"VenueGlaukosNorthPort", "VenueGlaukosSouthPort"})
		registry.emplace_or_replace<Manifest::World::Broker>(
		    services.identities.Require(Manifest::World::Kind::Market, pVenue), governorId);
	game.Model()->Refresh();
	game.Present();
	game.Show(ClientGame::kStations);
	ui.Update(0.0);
	const auto &venues = game.Model()->View().venues;
	REQUIRE(venues.size() == 2);
	const std::vector<std::string> companies = game.Model()->View().companies;
	REQUIRE(companies.size() == 2);
	Choose(ui, "deny-id-0", companies.at(0));
	Choose(ui, "deny-id-1", companies.at(1));
	ui.SetLanguage("en");
	game.Present();
	ui.Update(0.0);
	CHECK(Shown(ui, "deny-id-0") == companies.at(0));
	CHECK(Shown(ui, "deny-id-1") == companies.at(1));
	REQUIRE(game.Press("deny-0"));
	REQUIRE(game.Press("deny-1"));
	game.Model()->Refresh();
	CHECK(venues.at(0).denied == std::vector<std::string>{companies.at(0)});
	CHECK(venues.at(1).denied == std::vector<std::string>{companies.at(1)});
	CHECK(ui.Problems() == 0);
}


TEST_CASE(
    "The docks taking the ship put the held throttle back, by the key or the button, and a refusal not")
{
	using Jettison::Input::Keys::Character;
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	Jettison::Input::InputSystem input;
	Jettison::Input::DefineShellActions(input);
	ClientGame game{session->GetGame()};
	game.UseInput(input);
	game.OpenScreens(ui);
	game.Attach(world);
	Manifest::Test::TestShell shell{world};
	const auto frame = [&]
	{
		input.Poll();
		game.PollInput(input, shell);
		world.Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	frame();
	REQUIRE(game.Press("provision"));
	frame();
	game.Show(ClientGame::kTravel);
	ui.Update(0.0);
	REQUIRE(game.Press("take-helm"));
	frame();
	input.PushContext(Manifest::Client::PilotInput::kContext);
	REQUIRE(game.Press("undock"));
	entt::registry &registry = world.Registry();
	const entt::entity ship = game.Model()->ShipEntity();
	for (int step = 0; step < 60 * 10 && registry.all_of<Jettison::Dock::Docking>(ship); ++step)
		frame();
	REQUIRE_FALSE(registry.all_of<Jettison::Dock::Docking>(ship));

	const auto throttle = [&]
	{ return ui.ElementText(game.Document(ClientGame::kHelm), "helm-throttle"); };
	const auto ramp = [&]
	{
		input.SetButton(Character('w'), true);
		frame();
		std::this_thread::sleep_for(std::chrono::milliseconds{50});
		frame();
		input.SetButton(Character('w'), false);
		frame();
		REQUIRE(throttle() != "0");
	};
	const auto tap = [&]
	{
		input.SetButton(Character('g'), true);
		frame();
		input.SetButton(Character('g'), false);
		frame();
	};
	std::int64_t &balance =
	    registry
	        .get<Manifest::World::Account>(Manifest::Host::HostedServices(*session).identities.Require(
	            Manifest::World::Kind::CompanyAccount, game.Model()->View().companyId))
	        .balance;

	// Refused, the pilot keeps the throttle set; handed over, it is back at 0 when the helm is again
	// the pilot's.
	ramp();
	const std::string held = throttle();
	const std::int64_t credits = std::exchange(balance, 0);
	REQUIRE(game.Press("auto-dock"));
	frame();
	frame();
	CHECK_FALSE(game.Model()->AutoDocking());
	CHECK(throttle() == held);
	balance = credits;
	REQUIRE(game.Press("auto-dock"));
	frame();
	frame();
	REQUIRE(game.Model()->AutoDocking());
	REQUIRE(game.Press("take-back"));
	frame();
	REQUIRE_FALSE(game.Model()->AutoDocking());
	CHECK(throttle() == "0");
	ramp();
	tap();
	REQUIRE(game.Model()->AutoDocking());
	tap();
	REQUIRE_FALSE(game.Model()->AutoDocking());
	CHECK(throttle() == "0");
}


TEST_CASE("A world loaded carries no edit made before the load")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	ClientGame game{session->GetGame()};
	Manifest::Test::TestShell shell{world};
	game.Attach(world);
	game.Model()->Provision("Ada", "Ada Co", "Kestrel");
	world.Step();
	game.Model()->Refresh();
	game.Model()->SetThrust(40);
	Jettison::Sim::SaveGame save;
	game.WriteSave(save, shell);
	game.Model()->AdjustAutopilot(game.Model()->View().ships.front().shipId, "margin", 1);
	game.Model()->Refresh();
	REQUIRE(game.Model()->View().ships.front().edited);

	game.ReadSave(save, shell);
	game.Loaded(shell);
	REQUIRE(game.Model()->View().provisioned);
	CHECK(game.Model()->View().thrustPercent == 40);
	CHECK_FALSE(game.Model()->View().ships.front().edited);
}


// The galaxy panel: M opens it over the screen shown and closes it, a system and then a station chosen
// on it, and the ship sent there.
TEST_CASE("The galaxy panel opens and closes by its key, and sends the ship where its map is pressed")
{
	using Jettison::Input::Keys::Character;
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "stargates"});
	Jettison::Sim::SimWorld &world = session->World();
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	Jettison::Input::InputSystem input;
	Jettison::Input::DefineShellActions(input);
	input.PushContext("shell");
	ClientGame game{session->GetGame()};
	game.UseInput(input);
	ui.SetInput(input);
	game.OpenScreens(ui);
	game.Attach(world);
	Manifest::Test::TestShell shell{world};
	const auto frame = [&]
	{
		input.Poll();
		game.PollInput(input, shell);
		world.Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	const auto tap = [&](Jettison::Input::InputCode code)
	{
		input.SetButton(code, true);
		frame();
		input.SetButton(code, false);
		frame();
	};
	const auto shown = [&](std::string_view screen) { return ui.IsShown(game.Document(screen)); };
	const auto text = [&](std::string_view element)
	{ return ui.ElementText(game.Document(ClientGame::kGalaxy), element); };
	frame();
	tap(Character('m'));
	CHECK(shown(ClientGame::kStart));
	REQUIRE(game.Press("provision"));
	frame();

	game.Show(ClientGame::kMarket);
	tap(Character('m'));
	CHECK(shown(ClientGame::kGalaxy));
	CHECK_FALSE(shown(ClientGame::kMarket));
	tap(Character('m'));
	CHECK(shown(ClientGame::kMarket));
	REQUIRE(game.Press("nav-galaxy"));
	frame();
	CHECK(game.Back(shell));
	CHECK(shown(ClientGame::kMarket));
	tap(Character('k'));
	tap(Character('m'));
	CHECK(shown(ClientGame::kGalaxy));
	CHECK_FALSE(shown(ClientGame::kTrees));
	frame();

	// Dragged, the map goes with the pointer, and the press's release on a mark chooses nothing; the
	// wheel turned over a mark, that mark stays where it is as the others part from it.
	const auto middle = [&ui](const std::string &element)
	{
		Rml::Element *pElement = ui.Context().GetRootElement()->GetElementById(element);
		REQUIRE(pElement != nullptr);
		return pElement->GetAbsoluteOffset(Rml::BoxArea::Border) +
		       (pElement->GetBox().GetSize(Rml::BoxArea::Border) / 2.0f);
	};
	const auto point = [&ui](const Rml::Vector2f &at)
	{ ui.Context().ProcessMouseMove(static_cast<int>(at.x), static_cast<int>(at.y), 0); };
	constexpr float kNear = 2.0f;
	const Rml::Vector2f dragged{-120.0f, -90.0f};
	const Rml::Vector2f from = middle("place-SystemTiryns");
	point(from);
	ui.Context().ProcessMouseButtonDown(0, 0);
	point(from + (dragged / 2.0f));
	point(from + dragged);
	frame();
	ui.Context().ProcessMouseButtonUp(0, 0);
	frame();
	CHECK((middle("place-SystemTiryns") - (from + dragged)).Magnitude() < kNear);
	CHECK(text("galaxy-system").empty());
	const Rml::Vector2f held = middle("place-SystemTiryns");
	const float apart = (middle("place-SystemUndina") - held).Magnitude();
	point(held);
	ui.Context().ProcessMouseWheel(-1.0f, 0);
	for (int settling = 0; settling < 20; ++settling)
	{
		std::this_thread::sleep_for(std::chrono::milliseconds{50});
		frame();
	}
	CHECK((middle("place-SystemTiryns") - held).Magnitude() < kNear);
	CHECK((middle("place-SystemUndina") - middle("place-SystemTiryns")).Magnitude() > 1.2f * apart);
	const auto settle = [&frame]
	{
		for (int settling = 0; settling < 20; ++settling)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds{50});
			frame();
		}
	};
	const auto apartNow = [&middle]
	{ return (middle("place-SystemUndina") - middle("place-SystemTiryns")).Magnitude(); };
	REQUIRE(game.Press("galaxy-whole"));
	settle();
	const float whole = apartNow();

	// By the keyboard: the arrows go from mark to mark from the ship's system, Enter chooses, and Tab
	// goes on to the side and back to the same mark.
	const auto focus = [&ui]() -> std::string
	{
		const Rml::Element *pFocus = ui.Context().GetFocusElement();
		return pFocus != nullptr ? pFocus->GetId() : std::string{};
	};
	const auto key = [&](Rml::Input::KeyIdentifier code, int modifiers = 0)
	{
		ui.Context().ProcessKeyDown(code, modifiers);
		ui.Context().ProcessKeyUp(code, modifiers);
		frame();
		frame();
	};
	CHECK(focus() == "place-SystemTiryns"); // The mark last pressed.
	key(Rml::Input::KI_DOWN);
	CHECK(focus() != "place-SystemTiryns");
	for (int step = 0; step < 10 && focus() != "place-SystemAlba"; ++step)
		key(step % 2 == 0 ? Rml::Input::KI_DOWN : Rml::Input::KI_LEFT);
	REQUIRE(focus() == "place-SystemAlba");
	key(Rml::Input::KI_RIGHT);
	CHECK(focus() == "place-PlanetPhestos");
	key(Rml::Input::KI_LEFT);
	CHECK(focus() == "place-SystemAlba");
	key(Rml::Input::KI_RETURN);
	CHECK(text("galaxy-system") == "Alba");
	key(Rml::Input::KI_TAB);
	CHECK(focus().starts_with("station-"));
	key(Rml::Input::KI_TAB, Rml::Input::KM_SHIFT);
	CHECK(focus() == "place-SystemAlba");
	key(Rml::Input::KI_TAB);
	key(Rml::Input::KI_HOME); // From the side too.
	CHECK(text("galaxy-system").empty());
	settle();
	CHECK(apartNow() == doctest::Approx(whole).epsilon(0.02));
	key(Rml::Input::KI_PRIOR);
	settle();
	CHECK(apartNow() > 1.2f * whole);

	// By a gamepad, in the panel's own context, which the shell has while it is shown.
	namespace Pad = Jettison::Input::Gamepad;
	input.PushContext(Manifest::Client::GalaxyPanel::kContext);
	tap(Pad::Y);
	settle();
	tap(Pad::DpadRight);
	frame();
	CHECK(focus() == "place-PlanetPhestos");
	tap(Pad::A);
	frame();
	CHECK(text("galaxy-system") == "Alba");
	tap(Pad::RightBumper);
	frame();
	CHECK(focus().starts_with("station-"));
	tap(Pad::LeftBumper);
	frame();
	CHECK(focus() == "place-PlanetPhestos");
	tap(Pad::Y);
	settle();
	const float still = apartNow();
	input.SetAxis(Pad::RightTrigger, 1.0f);
	settle();
	input.SetAxis(Pad::RightTrigger, 0.0f);
	CHECK(apartNow() > 1.2f * still);
	const Rml::Vector2f panned = middle("place-SystemTiryns");
	input.SetAxis(Pad::RightX, 1.0f);
	frame();
	std::this_thread::sleep_for(std::chrono::milliseconds{50});
	frame();
	input.SetAxis(Pad::RightX, 0.0f);
	frame();
	CHECK(middle("place-SystemTiryns").x < panned.x);
	tap(Pad::B);
	CHECK_FALSE(shown(ClientGame::kGalaxy));
	input.PopContext();
	frame();
	tap(Pad::LeftThumb);
	CHECK(shown(ClientGame::kGalaxy));
	REQUIRE(game.Press("galaxy-whole"));
	frame();
	frame();

	// Every system is named, and one no gate leads to says so.
	for (const char *pSystem : {"SystemAlba", "SystemTiryns", "SystemUndina", "SystemPylos"})
		CHECK_FALSE(text(std::string{"place-"} + pSystem).empty());
	REQUIRE(game.Press("place-SystemPylos"));
	frame();
	CHECK(text("galaxy-gateless") == "No gate leads here.");

	REQUIRE(game.Press("place-SystemAlba"));
	frame();
	frame();
	CHECK(text("galaxy-system") == "Alba");
	REQUIRE(game.Press("station-VenueBreidablik"));
	frame();
	frame();
	CHECK_FALSE(text("galaxy-time").empty());
	CHECK_FALSE(text("galaxy-air").empty());
	const auto warned = [&ui]
	{ return ui.Context().GetRootElement()->GetElementById("galaxy-short")->IsVisible(true); };
	CHECK_FALSE(warned());

	// Fixture state: air for minutes, which the journey outlasts. It is warned of, and not refused.
	auto &life = world.Registry().get<Manifest::World::LifeSupport>(
	    Manifest::Host::HostedServices(*session).identities.Require(
	        Manifest::World::Kind::Ship, game.Model()->View().ships.front().shipId));
	const Manifest::World::LifeSupport full = life;
	std::ranges::fill(life.tanks, 0.001);
	frame();
	frame();
	CHECK(warned());
	CHECK(text("galaxy-reason").empty());
	life = full;

	// Set out, the side says where to and how far it has got; another station's journey is refused.
	REQUIRE(game.Press("galaxy-set-out"));
	frame();
	frame();
	CHECK(game.Model()->View().ships.front().destination == "VenueBreidablik");
	CHECK(text("galaxy-bound") == "Kestrel: to Breidablik");
	CHECK_FALSE(text("galaxy-leg").empty());
	CHECK(text("galaxy-reason").empty());
	REQUIRE(game.Press("station-VenueGimle"));
	frame();
	frame();
	CHECK(text("galaxy-reason") == "The ship is under way.");
	CHECK_FALSE(shown(ClientGame::kFlight));
	CHECK(ui.Problems() == 0);
}


// The fleet screen: O opens it over the screen shown and closes it, a ship pressed on it, by the mouse,
// the keys or a gamepad, is the one every other screen is of, and each of those has the choice too.
TEST_CASE("The fleet screen opens by its key, and the ship chosen on it is every other screen's")
{
	using Jettison::Input::Keys::Character;
	namespace World = Manifest::World;
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	entt::registry &registry = world.Registry();
	const World::Identities &identities = Manifest::Host::HostedServices(*session).identities;
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	Jettison::Input::InputSystem input;
	Jettison::Input::DefineShellActions(input);
	input.PushContext("shell");
	ClientGame game{session->GetGame()};
	game.UseInput(input);
	ui.SetInput(input);
	game.OpenScreens(ui);
	game.Attach(world);
	Manifest::Test::TestShell shell{world};
	const auto frame = [&]
	{
		input.Poll();
		game.PollInput(input, shell);
		world.Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	const auto tap = [&](Jettison::Input::InputCode code)
	{
		input.SetButton(code, true);
		frame();
		input.SetButton(code, false);
		frame();
	};
	const auto shown = [&](std::string_view screen) { return ui.IsShown(game.Document(screen)); };
	const auto text = [&](std::string_view screen, std::string_view element)
	{ return ui.ElementText(game.Document(screen), element); };
	const auto chosen = [&game] { return Manifest::Client::ChosenShip(game.Model()->View())->shipId; };
	const auto has = [&ui](const std::string &element, const char *pClass)
	{
		const Rml::Element *pElement = ui.Context().GetRootElement()->GetElementById(element);
		REQUIRE(pElement != nullptr);
		return pElement->IsClassSet(pClass);
	};
	frame();
	tap(Character('o'));
	CHECK(shown(ClientGame::kStart));
	REQUIRE(game.Press("provision"));
	frame();

	// With one ship there is none to choose between.
	game.Show(ClientGame::kMarket);
	frame();
	const std::string first = chosen();
	CHECK_FALSE(game.Press("with-" + first));

	// Fixture state: a dry dock here, and credits for two more ships.
	registry.get<World::Systems>(identities.Require(World::Kind::Market, "VenueKaupangr")).fitted = {
	    {"SkillYardDrydock", 1}, {"SkillYardOutfitting", 1}};
	registry
	    .get<World::Account>(
	        identities.Require(World::Kind::CompanyAccount, game.Model()->View().companyId))
	    .balance = 1'000'000;
	game.Model()->ShowTreesOf(std::string{Manifest::Client::kStationTrees});
	for (int bought = 0; bought < 2; ++bought)
	{
		(void)game.Model()->BuyShip("HullLoneTraderStarter");
		frame();
	}
	const std::vector<Manifest::Client::ShipRow> ships = game.Model()->View().ships;
	REQUIRE(ships.size() == 3);

	// Opened and closed as the galaxy panel is, and from one to the other over the same screen.
	tap(Character('o'));
	CHECK(shown(ClientGame::kFleet));
	CHECK_FALSE(shown(ClientGame::kMarket));
	tap(Character('m'));
	CHECK(shown(ClientGame::kGalaxy));
	tap(Character('o'));
	CHECK(shown(ClientGame::kFleet));
	CHECK(game.Back(shell));
	CHECK(shown(ClientGame::kMarket));
	REQUIRE(game.Press("nav-fleet"));
	frame();
	CHECK(shown(ClientGame::kFleet));
	REQUIRE(game.Press("fleet-close"));
	CHECK(shown(ClientGame::kMarket));
	tap(Jettison::Input::Gamepad::RightThumb);
	CHECK(shown(ClientGame::kFleet));
	frame();

	// A press on a ship is a choice of it; the side is then its.
	CHECK(text(ClientGame::kFleet, "fleet-chosen") == ships[0].displayName);
	CHECK(has("fleet-" + first, "chosen"));
	REQUIRE(game.Press("fleet-" + ships[1].shipId));
	frame();
	CHECK(chosen() == ships[1].shipId);
	CHECK(text(ClientGame::kFleet, "fleet-chosen") == ships[1].displayName);
	CHECK_FALSE(has("fleet-" + first, "chosen"));

	// Named anew from the side as on the company's screen (L117), and not once another is chosen.
	CHECK_FALSE(game.Press("fleet-name-set"));
	REQUIRE(game.Press("fleet-rename"));
	frame();
	CHECK(Shown(ui, "fleet-ship-name") == ships[1].displayName);
	Type(ui, "fleet-ship-name", "Teal");
	REQUIRE(game.Press("fleet-name-set"));
	frame();
	frame();
	CHECK(text(ClientGame::kFleet, "fleet-chosen") == "Teal");
	CHECK_FALSE(game.Press("fleet-name-set"));
	REQUIRE(game.Press("fleet-rename"));
	frame();
	REQUIRE(game.Press("fleet-" + first));
	frame();
	CHECK_FALSE(game.Press("fleet-name-set"));
	REQUIRE(game.Press("fleet-" + ships[1].shipId));
	frame();

	// By the keyboard, from the ship chosen to the one beside it, on a frame with room for two in a
	// row.
	ui.SetSize(1920, 1080);
	frame();
	const auto focus = [&ui]() -> std::string
	{
		const Rml::Element *pFocus = ui.Context().GetFocusElement();
		return pFocus != nullptr ? pFocus->GetId() : std::string{};
	};
	const auto key = [&](Rml::Input::KeyIdentifier code)
	{
		ui.Context().ProcessKeyDown(code, 0);
		ui.Context().ProcessKeyUp(code, 0);
		frame();
		frame();
	};
	tap(Character('o'));
	tap(Character('o'));
	frame();
	CHECK(focus() == "fleet-" + ships[1].shipId);
	key(Rml::Input::KI_LEFT);
	CHECK(focus() == "fleet-" + first);
	CHECK(chosen() == ships[1].shipId);
	key(Rml::Input::KI_RETURN);
	CHECK(chosen() == first);

	// By a gamepad, in the screen's own context, which the shell has while it is shown.
	namespace Pad = Jettison::Input::Gamepad;
	input.PushContext(Manifest::Client::FleetPanel::kContext);
	frame();
	tap(Pad::DpadRight);
	CHECK(focus() == "fleet-" + ships[1].shipId);
	tap(Pad::A);
	CHECK(chosen() == ships[1].shipId);
	tap(Pad::RightBumper);
	CHECK(focus() == "fleet-" + ships[2].shipId);
	tap(Pad::B);
	CHECK_FALSE(shown(ClientGame::kFleet));
	input.PopContext();

	// Every screen of one ship has the choice, and shows the one chosen alone.
	for (const std::string_view screen :
	     {ClientGame::kMarket, ClientGame::kTravel, ClientGame::kService, ClientGame::kAutopilot,
	      ClientGame::kFreight, ClientGame::kPorts, ClientGame::kFrontier, ClientGame::kExpeditions,
	      ClientGame::kGalaxy})
	{
		CAPTURE(screen);
		game.Show(screen);
		frame();
		REQUIRE(game.Press("with-" + ships[2].shipId));
		frame();
		CHECK(chosen() == ships[2].shipId);
		CHECK(has("with-" + ships[2].shipId, "selected"));
		REQUIRE(game.Press("with-" + first));
		frame();
		CHECK(chosen() == first);
	}
	game.Show(ClientGame::kAutopilot);
	frame();
	CHECK(game.Press("enabled-turn-0"));
	CHECK_FALSE(game.Press("enabled-turn-1"));

	// A ship's own insurance and booking are pressed on the chosen one's alone.
	registry.emplace<World::Booking>(
	    identities.Require(World::Kind::Ship, ships[2].shipId),
	    World::Booking{
	        .venueId = "VenueVingolf",
	        .companyId = game.Model()->View().companyId,
	        .arriveBy = world.Clock().Step() + 100'000,
	        .hours = 1});
	game.Show(ClientGame::kTravel);
	frame();
	CHECK_FALSE(game.Press("cancel-booking"));
	REQUIRE(game.Press("with-" + ships[2].shipId));
	frame();
	frame();
	CHECK(game.Press("cancel-booking"));
	frame();

	// The skill trees, from the ship's side, are its own; and a ship picked there is chosen.
	game.Show(ClientGame::kFleet);
	frame();
	REQUIRE(game.Press("fleet-" + ships[2].shipId));
	frame();
	REQUIRE(game.Press("fleet-trees"));
	frame();
	CHECK(shown(ClientGame::kTrees));
	CHECK(game.Model()->Trees().kind == Manifest::Client::kShipTrees);
	CHECK(game.Model()->Trees().subjectId == ships[2].shipId);
	tap(Character('k'));
	CHECK(shown(ClientGame::kFleet));

	// The chosen ship's helm taken from the screen, which gives way to the view; another chosen there
	// lets go of it, and the screen stays.
	REQUIRE(game.Press("fleet-helm"));
	frame();
	REQUIRE(game.Model()->AtHelm());
	CHECK_FALSE(shown(ClientGame::kFleet));
	tap(Character('o'));
	CHECK(shown(ClientGame::kFleet));
	CHECK_FALSE(text(ClientGame::kFleet, "fleet-lets-go").empty());
	CHECK_FALSE(shown(ClientGame::kHelm));
	REQUIRE(game.Press("fleet-" + ships[1].shipId));
	frame();
	frame();
	CHECK_FALSE(game.Model()->AtHelm());
	CHECK(shown(ClientGame::kFleet));
	CHECK_FALSE(
	    registry.all_of<Jettison::Sim::Helm>(identities.Require(World::Kind::Ship, ships[2].shipId)));

	// Fixture state: a ship on its way, one short of everything, and one bound by a booking, in every
	// language. The flight panel is of the ship chosen alone.
	(void)game.Model()->Travel("VenueBreidablik");
	frame();
	const entt::entity needy = identities.Require(World::Kind::Ship, ships[2].shipId);
	registry.get<World::Cargo>(needy).lots = {{"ItemCopper", ships[2].hold}};
	registry.get<World::Fuel>(needy).pellets = 0.0;
	std::ranges::fill(registry.get<World::LifeSupport>(needy).tanks, 0.001);
	registry.emplace<World::Arrears>(
	    needy, World::Arrears{.owed = 1'234, .since = world.Clock().Step()});
	registry.emplace<World::Booking>(
	    identities.Require(World::Kind::Ship, first), World::Booking{
	                                                      .venueId = "VenueVingolf",
	                                                      .companyId = game.Model()->View().companyId,
	                                                      .arriveBy = world.Clock().Step() + 100'000,
	                                                      .hours = 1});
	for (int step = 0; step < 60 * 600 && !game.Model()->Ships().ships[1].timed; ++step)
	{
		world.Step();
		game.Model()->Refresh();
	}
	frame();
	CHECK(has("fleet-" + ships[2].shipId, "needing"));
	CHECK_FALSE(has("fleet-" + first, "needing"));
	for (const std::string_view language : {"fr", "de", "ja", "en"})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		frame();
		frame();
		CheckNamed(ui);

		// No card is too full for its place.
		for (const Manifest::Client::ShipRow &ship : ships)
		{
			Rml::Element *pCard = ui.Context().GetRootElement()->GetElementById("fleet-" + ship.shipId);
			REQUIRE(pCard != nullptr);
			CHECK(pCard->GetScrollHeight() <= pCard->GetClientHeight() + 1.0f);
		}
		CHECK(ui.Problems() == 0);
	}
	game.Show(ClientGame::kCompany);
	frame();
	CHECK(shown(ClientGame::kFlight));
	game.Model()->ChooseShip(first);
	frame();
	CHECK_FALSE(shown(ClientGame::kFlight));
	CHECK(ui.Problems() == 0);
}


// The skill trees' window: K opens it over the screen shown and closes it, a system bought from it, in
// every language, with a picture where the package has one and initials where it has not.
TEST_CASE("The skill trees open and close by their key over the screens, and fit a ship")
{
	using Jettison::Input::Keys::Character;
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();

	// The client is told of the holds' start picture alone, so every other item shows its initials.
	const Jettison::Test::Scratch pictures{"manifest-trees"};
	(void)pictures.Put("ui/manifest/icons/SkillShipCargoHolds-start.png", "");
	Jettison::Vfs::FileSystem icons;
	icons.AddMount({"icons", pictures.Directory()});

	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	Jettison::Input::InputSystem input;
	Jettison::Input::DefineShellActions(input);
	input.PushContext("shell");
	ClientGame game{session->GetGame()};
	game.UseInput(input);
	ui.SetInput(input);
	game.OpenScreens(ui, &icons);
	game.Attach(world);
	Manifest::Test::TestShell shell{world};
	const auto frame = [&]
	{
		input.Poll();
		game.PollInput(input, shell);
		world.Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	const auto tap = [&](Jettison::Input::InputCode code)
	{
		input.SetButton(code, true);
		frame();
		input.SetButton(code, false);
		frame();
	};
	const auto shown = [&](std::string_view screen) { return ui.IsShown(game.Document(screen)); };
	const auto text = [&](std::string_view element)
	{ return ui.ElementText(game.Document(ClientGame::kTrees), element); };

	// Nothing to show a tree of before a company.
	frame();
	tap(Character('k'));
	CHECK_FALSE(shown(ClientGame::kTrees));
	CHECK(shown(ClientGame::kStart));
	REQUIRE(game.Press("provision"));
	frame();

	// Over the market, which comes back with its tab as it was.
	game.Show(ClientGame::kMarket);
	REQUIRE(game.Press("tab-tenders"));
	tap(Character('k'));
	CHECK(shown(ClientGame::kTrees));
	CHECK_FALSE(shown(ClientGame::kMarket));
	CHECK(game.Shown() == ClientGame::kMarket);
	tap(Character('k'));
	CHECK_FALSE(shown(ClientGame::kTrees));
	CHECK(shown(ClientGame::kMarket));
	const auto has = [&ui](const std::string &element, const char *pClass)
	{
		const Rml::Element *pElement = ui.Context().GetRootElement()->GetElementById(element);
		REQUIRE(pElement != nullptr);
		return pElement->IsClassSet(pClass);
	};
	CHECK(has("tab-tenders", "selected"));
	tap(Jettison::Input::Gamepad::Start);
	CHECK(shown(ClientGame::kTrees));
	CHECK(game.Back(shell));
	CHECK_FALSE(shown(ClientGame::kTrees));
	CHECK(shown(ClientGame::kMarket));

	// Every screen's navigation has a button to it, named with its key as Close is.
	for (const std::string_view screen :
	     {ClientGame::kCompany, ClientGame::kMarket, ClientGame::kTravel, ClientGame::kService,
	      ClientGame::kAutopilot, ClientGame::kRegions, ClientGame::kStations, ClientGame::kPorts,
	      ClientGame::kFrontier, ClientGame::kExpeditions, ClientGame::kFreight, ClientGame::kControls})
	{
		CAPTURE(screen);
		game.Show(screen);
		ui.Update(0.0);
		CHECK(ui.ElementText(game.Document(screen), "nav-trees").starts_with("Skill trees"));
		REQUIRE(game.Press("nav-trees"));
		frame();
		CHECK(shown(ClientGame::kTrees));
		CHECK_FALSE(shown(screen));
		REQUIRE(game.Press("trees-close"));
		frame();
		CHECK(shown(screen));
	}
	game.Show(ClientGame::kMarket);

	// Another screen asked for closes it, and its own button does.
	tap(Character('k'));
	game.Show(ClientGame::kCompany);
	frame();
	CHECK_FALSE(shown(ClientGame::kTrees));
	CHECK(shown(ClientGame::kCompany));
	game.Show(ClientGame::kTrees);
	frame();
	CHECK(shown(ClientGame::kTrees));
	REQUIRE(game.Press("trees-close"));
	frame();
	CHECK(shown(ClientGame::kCompany));

	// The player's own key.
	input.Rebind("shell", input.Action(Manifest::Client::kSkillTreesAction), {{Character('t')}});
	tap(Character('k'));
	CHECK_FALSE(shown(ClientGame::kTrees));
	tap(Character('t'));
	CHECK(shown(ClientGame::kTrees));

	// Bought from the window: refused for its price, in words, then paid for.
	Manifest::World::Account &account = world.Registry().get<Manifest::World::Account>(
	    Manifest::Host::HostedServices(*session).identities.Require(
	        Manifest::World::Kind::CompanyAccount, game.Model()->View().companyId));
	account.balance = 0;
	REQUIRE(game.Press("node-SkillShipCargoHolds"));
	frame();
	CHECK(text("tree-name") == "Cargo Holds");
	CHECK(text("tree-short") == "Your company is 27,000 credits short.");
	CHECK_FALSE(game.Press("tree-buy"));
	CHECK(has("node-SkillShipCargoHolds", "wanting"));
	CHECK(text("node-SkillShipCargoHolds").find("27,000 credits") != std::string::npos);
	CHECK(has("node-SkillShipAlgaeRecycler", "locked"));

	// The one with a picture shows it, and another its initials.
	const auto pictured = [&ui](const std::string &element)
	{
		Rml::Element *pPicture =
		    ui.Context().GetRootElement()->GetElementById(element)->QuerySelector("img");
		return pPicture != nullptr && pPicture->IsVisible();
	};
	CHECK(pictured("node-SkillShipCargoHolds"));
	CHECK_FALSE(pictured("node-SkillShipFuelBunkers"));
	CHECK(text("node-SkillShipFuelBunkers").find("FB") != std::string::npos);
	account.balance = 1'000'000;
	frame();
	REQUIRE(game.Press("tree-buy"));
	frame();
	CHECK(game.Model()->LastResult() == Manifest::Command::Result::Succeeded);
	CHECK(text("status") == "Done.");
	CHECK(has("node-SkillShipCargoHolds", "complete"));
	CHECK(text("node-SkillShipCargoHolds").find("Cargo Holds") != std::string::npos);
	CHECK(ui.Problems() == 0);

	// Every item's words in every language.
	for (const std::string_view language : {"en", "fr", "de", "ja"})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		for (const Manifest::Client::TreeNode &node : std::vector{game.Model()->Trees().nodes})
		{
			CAPTURE(node.id);
			CHECK(ui.Strings().Find("manifest.trees.name." + node.id));
			CHECK(ui.Strings().Find("manifest.trees.about." + node.id));
			REQUIRE(game.Press("node-" + node.id));
			game.Model()->Refresh();
			game.Present();
			ui.Update(0.0);
			CheckNamed(ui);
		}
		CHECK(ui.Problems() == 0);
	}
}


// At the helm the window takes the place of the view's panels, and gives them back with the screen
// hidden as it was.
TEST_CASE("The skill trees opened at the helm leave the view as it was")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui);
	game.Attach(world);
	const auto frame = [&]
	{
		world.Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	REQUIRE(game.Press("provision"));
	frame();
	game.Show(ClientGame::kTravel);
	ui.Update(0.0);
	REQUIRE(game.Press("take-helm"));
	frame();
	const auto shown = [&](std::string_view screen) { return ui.IsShown(game.Document(screen)); };
	REQUIRE(shown(ClientGame::kHelm));
	REQUIRE(shown(ClientGame::kHud));
	game.TurnTrees();
	frame();
	CHECK(shown(ClientGame::kTrees));
	for (const std::string_view panel : {ClientGame::kHelm, ClientGame::kHud, ClientGame::kTravel})
		CHECK_FALSE(shown(panel));
	game.TurnTrees();
	frame();
	CHECK(shown(ClientGame::kHelm));
	CHECK(shown(ClientGame::kHud));
	CHECK_FALSE(shown(ClientGame::kTravel));

	// The helm left meanwhile, the screen is there again under it.
	game.TurnTrees();
	game.Model()->Helm(false);
	frame();
	CHECK_FALSE(shown(ClientGame::kTravel));
	game.TurnTrees();
	frame();
	CHECK(shown(ClientGame::kTravel));
	CHECK_FALSE(shown(ClientGame::kHelm));
	CHECK(ui.Problems() == 0);
}


TEST_CASE("The regions' trees queue and cancel for a governor, and keep another's to itself")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "governance"});
	Jettison::Sim::SimWorld &world = session->World();
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui, &files);
	game.Attach(world);
	const auto frame = [&]
	{
		world.Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	const auto text = [&](std::string_view element)
	{ return ui.ElementText(game.Document(ClientGame::kTrees), element); };
	REQUIRE(game.Press("provision"));
	frame();
	game.Show(ClientGame::kTrees);
	frame();
	REQUIRE(game.Press("trees-regions"));
	frame();
	CHECK(text("tree-private") == "Only its governor sees what a region knows and builds.");
	CHECK(game.Model()->Trees().nodes.empty());

	world.Registry()
	    .get<Manifest::World::Account>(Manifest::Host::HostedServices(*session).identities.Require(
	        Manifest::World::Kind::CompanyAccount, game.Model()->View().companyId))
	    .balance = 100'000'000;
	frame();
	(void)game.Model()->BuyRegion("RegionGlaukosEast");
	frame();
	game.Model()->ChooseTree("RegionGlaukosEast");
	frame();
	REQUIRE(game.Press("node-SkillSmelting"));
	frame();
	CHECK(text("tree-name") == "Smelting");
	REQUIRE(game.Press("tree-queue"));
	frame();
	CHECK(text("queued-1").find("Smelting, rank 2") != std::string::npos);
	REQUIRE(game.Press("cancel-1"));
	frame();
	CHECK(game.Model()->Trees().queue.size() == 1);

	// Its development policy, turned on and off and its limit changed where the window warns of it.
	const auto press = [&](const char *pButton)
	{
		REQUIRE(game.Press(pButton));
		frame();
		return text("status");
	};
	const auto warned = [&ui]
	{ return ui.Context().GetRootElement()->GetElementById("tree-tendering")->IsClassSet("warning"); };
	CHECK(text("tree-tendering").find("policy is off") != std::string::npos);
	CHECK(warned());
	CHECK_FALSE(game.Press("tendering-off"));
	CHECK(press("tendering-on") == "Done.");
	CHECK(text("tree-tendering").find("policy is on") != std::string::npos);
	CHECK_FALSE(warned());
	CHECK_FALSE(game.Press("limit-apply"));
	press("limit-more");
	CHECK(text("tree-limit").find("550,000 credits") != std::string::npos);
	CHECK(press("limit-apply") == "Done.");
	CHECK_FALSE(game.Press("limit-apply"));
	press("limit-less");

	// Fixture state: the region's government another's, as the player presses, so the command refuses.
	entt::registry &registry = world.Registry();
	std::string &director =
	    registry
	        .get<Manifest::World::Organisation>(
	            Manifest::Host::HostedServices(*session).identities.Require(
	                Manifest::World::Kind::Organisation,
	                registry
	                    .get<Manifest::World::Region>(
	                        Manifest::Host::HostedServices(*session).identities.Require(
	                            Manifest::World::Kind::Region, "RegionGlaukosEast"))
	                    .governorId))
	        .principalId;
	const std::string player = std::exchange(director, "Another");
	CHECK(press("limit-apply") == "Not allowed.");
	director = player;
	frame();
	CHECK(press("tendering-off") == "Done.");
	CHECK(ui.Problems() == 0);
	for (const std::string_view language : {"en", "fr", "de", "ja"})
	{
		CAPTURE(language);
		ui.SetLanguage(language);

		// A ruined world's alone, and none here is.
		CHECK(ui.Strings().Find("manifest.trees.name.FacilityRemediation"));
		CHECK(ui.Strings().Find("manifest.trees.about.FacilityRemediation"));
		for (const Manifest::Client::TreeNode &node : std::vector{game.Model()->Trees().nodes})
		{
			CAPTURE(node.id);
			CHECK(ui.Strings().Find("manifest.trees.name." + node.id));
			CHECK(ui.Strings().Find("manifest.trees.about." + node.id));
			REQUIRE(game.Press("node-" + node.id));
			game.Model()->Refresh();
			game.Present();
			ui.Update(0.0);
			CheckNamed(ui);
		}
		CHECK(ui.Problems() == 0);
	}
	ui.SetLanguage("en");
	REQUIRE(game.Press("trees-ships"));
	frame();
	CHECK(text("trees-credits").find("Credits") != std::string::npos);
	CHECK(ui.Problems() == 0);
}


TEST_CASE("The stations' window says what a station has, and its operator sets their share there")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	ClientGame game{session->GetGame()};
	game.OpenScreens(ui, &files);
	game.Attach(world);
	const auto frame = [&]
	{
		world.Step();
		game.Model()->Refresh();
		game.Present();
		ui.Update(0.0);
	};
	const auto text = [&](std::string_view element)
	{ return ui.ElementText(game.Document(ClientGame::kTrees), element); };
	const auto press = [&](const char *pButton)
	{
		REQUIRE(game.Press(pButton));
		frame();
		return text("status");
	};
	press("provision");
	game.Show(ClientGame::kTrees);
	frame();
	press("trees-stations");
	press("node-SkillYardRefitDocks");
	CHECK(text("tree-name") == "Refit Docks");
	CHECK(text("tree-of-0").find("(docked here)") != std::string::npos);
	CHECK(text("tree-share-here").find("20.0%") != std::string::npos);
	CHECK_FALSE(game.Press("tree-fit"));
	CHECK_FALSE(game.Press("share-less"));

	// Fixture state: the player directs the venue's operator.
	world.Registry()
	    .get<Manifest::World::Organisation>(Manifest::Host::HostedServices(*session).identities.Require(
	        Manifest::World::Kind::Organisation, "OrganisationAlbaPortAuthority"))
	    .principalId = game.Model()->Principal();
	game.Model()->ChooseTree("VenueKaupangr");
	frame();
	CHECK(text("share-now") == "20.0");
	CHECK(text("share-example").find("5,400") != std::string::npos);
	CHECK_FALSE(game.Press("share-apply"));
	press("share-less");
	CHECK(text("share-now") == "19.9");
	press("share-more");
	CHECK(text("share-now") == "20.0");

	// Slid to its least, on either screen, and applied.
	const auto slide = [&](const char *pSlider, const char *pStep)
	{
		Rml::Element *pElement = ui.Context().GetRootElement()->GetElementById(pSlider);
		REQUIRE(pElement != nullptr);
		pElement->SetAttribute("value", pStep);
		frame();
		frame();
	};
	slide("share-slider", "0");
	CHECK(text("share-now") == "5.0");
	CHECK(text("share-example").find("22,950") != std::string::npos);
	CHECK(press("share-apply") == "Done.");
	CHECK_FALSE(game.Press("share-apply"));
	CHECK(text("share-now") == "5.0");
	std::size_t row = 0;
	while (game.Model()->View().venues[row].venueId != "VenueKaupangr")
		++row;
	slide(("share-slider-" + std::to_string(row)).c_str(), "300");
	CHECK(text("share-now") == "35.0");

	// Fixture state: a dry dock, and credits for one ship. One is bought at it, and one sold back once
	// the player has said so twice.
	entt::registry &registry = world.Registry();
	const auto entity = [&](Manifest::World::Kind kind, const std::string &id)
	{ return Manifest::Host::HostedServices(*session).identities.Require(kind, id); };
	CHECK_FALSE(game.Press("buy-ship-0"));
	registry.get<Manifest::World::Systems>(entity(Manifest::World::Kind::Market, "VenueKaupangr"))
	    .fitted = {{"SkillYardDrydock", 1}, {"SkillYardOutfitting", 1}};
	const auto direct = [&](std::string principalId)
	{
		registry
		    .get<Manifest::World::Organisation>(
		        entity(Manifest::World::Kind::Organisation, "OrganisationAlbaPortAuthority"))
		    .principalId = std::move(principalId);
		frame();
	};
	std::int64_t &credits =
	    registry
	        .get<Manifest::World::Account>(
	            entity(Manifest::World::Kind::CompanyAccount, game.Model()->View().companyId))
	        .balance;
	credits = 100'000;
	press("node-SkillYardDrydock");

	// Ships' share has a control of its own there, on either screen, and moves no upgrade's price.
	CHECK(text("ship-share-now") == "20.0");
	CHECK(text("ship-share-example").find("35,000") != std::string::npos);
	press("ship-share-more");
	CHECK(text("ship-share-now") == "20.1");
	slide(("ship-share-slider-" + std::to_string(row)).c_str(), "300");
	CHECK(text("ship-share-now") == "35.0");
	slide("ship-share-slider", "0");
	CHECK(text("ship-share-example").find("29,750") != std::string::npos);
	CHECK(text("share-now") == "35.0");
	CHECK(press("share-apply") == "Done.");

	// Anyone else is told each.
	direct("");
	CHECK_FALSE(game.Press("ship-share-less"));
	CHECK(text("tree-share-here").find("35.0%") != std::string::npos);
	CHECK(text("tree-ship-share-here").find("5.0%") != std::string::npos);
	direct(game.Model()->Principal());
	CHECK(text("hull-0").find("Compact single-seat") != std::string::npos);
	CHECK(text("hull-0").find("29,750 credits") != std::string::npos);
	CHECK(text("hull-1").find("Lone-trader starter") != std::string::npos);
	CHECK(text("hull-1").find("51,000 credits") != std::string::npos);
	CHECK(text("hull-2").find("credits short") != std::string::npos);
	CHECK_FALSE(game.Press("buy-ship-2"));
	CHECK(text("own-ship-0").find("last ship") != std::string::npos);
	CHECK_FALSE(game.Press("sell-ship-0"));

	// Named as the field has it, the company's next name until the player types another; and the one
	// they had is named anew on the company's screen, until an administrator names it.
	CHECK(Shown(ui, "new-ship-name") == game.Model()->View().companyName + " 2");
	Type(ui, "new-ship-name", "Sh1t");
	CHECK(press("buy-ship-1").find("not allowed") != std::string::npos);
	CHECK(credits == 100'000);
	CHECK(Shown(ui, "new-ship-name") == "Sh1t");
	Type(ui, "new-ship-name", "Skylark");
	CHECK(press("buy-ship-1") == "Done.");
	CHECK(credits == 49'000);
	game.Show("company");
	frame();
	const auto company = [&](std::string_view element)
	{ return ui.ElementText(game.Document("company"), element); };
	const auto pressed = [&](const char *pButton)
	{
		press(pButton);
		return company("status");
	};
	CHECK(company("ship-1") == "Skylark");
	CHECK_FALSE(game.Press("ship-name-set"));
	press("rename-1");
	CHECK(Shown(ui, "ship-name") == "Skylark");
	press("ship-name-keep");
	CHECK_FALSE(game.Press("ship-name-set"));
	press("rename-1");
	Type(ui, "ship-name", "D1ck");
	CHECK(pressed("ship-name-set").find("not allowed") != std::string::npos);
	Type(ui, "ship-name", "Teal");
	CHECK(pressed("ship-name-set") == "Done.");
	CHECK(company("ship-1") == "Teal");
	CHECK_FALSE(game.Press("ship-name-set"));

	// Fixture state: an administrator's name given as the player types theirs.
	press("rename-1");
	auto &ship = registry.get<Manifest::World::Ship>(
	    entity(Manifest::World::Kind::Ship, game.Model()->View().ships.back().shipId));
	ship.displayName = "Swan";
	ship.nameLocked = true;
	CHECK(pressed("ship-name-set").find("only an administrator can rename it") != std::string::npos);
	CHECK_FALSE(game.Press("rename-1"));
	CHECK_FALSE(game.Press("ship-name-set"));
	CHECK(company("name-locked-1").find("Swan") != std::string::npos);
	game.Show(ClientGame::kTrees);
	frame();
	CHECK_FALSE(game.Press("sell-now-1"));
	press("sell-ship-1");
	press("keep-ship-1");
	CHECK_FALSE(game.Press("sell-now-1"));
	press("sell-ship-1");
	CHECK(credits == 49'000);
	CHECK(press("sell-now-1") == "Done.");
	CHECK(credits == 79'000);
	for (const std::string_view language : {"en", "fr", "de", "ja"})
	{
		CAPTURE(language);
		ui.SetLanguage(language);
		for (const Manifest::Client::TreeNode &node : std::vector{game.Model()->Trees().nodes})
		{
			CAPTURE(node.id);
			CHECK(ui.Strings().Find("manifest.trees.name." + node.id));
			CHECK(ui.Strings().Find("manifest.trees.about." + node.id));
			press(("node-" + node.id).c_str());
		}
		const bool comma = language == "fr" || language == "de";
		CHECK(text("share-now") == (comma ? "35,0" : "35.0"));

		// Every reason a dry dock gives (ShowYard).
		for (const char *pReason :
		     {"denied", "fleet", "pads", "settingOut", "serviced", "hull", "last", "cargo", "debt",
		      "booked", "freight", "claim"})
		{
			CAPTURE(pReason);
			CHECK(ui.Strings().Find(std::string{"manifest.trees.yard.refused."} + pReason));
		}
		press("node-SkillYardDrydock");
		CheckNamed(ui);
		CHECK(ui.Problems() == 0);
	}
}
