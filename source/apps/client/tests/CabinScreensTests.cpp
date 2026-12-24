#include "CabinScreens.h"
#include "HelmView.h"
#include "StarLines.h"
#include "TestShell.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <memory>
#include <string>
#include <string_view>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementText.h>
#include <doctest/doctest.h>
#include <entt/entt.hpp>
#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <jettison/app/Fonts.h>
#include <jettison/host/Session.h>
#include <jettison/physics/Components.h>
#include <jettison/physics/Flight.h>
#include <jettison/render/Overlay.h>
#include <jettison/render/Screen.h>
#include <jettison/scene/Components.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/ui/DataModel.h>
#include <jettison/ui/UiSystem.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/client/ClientModel.h>
#include <manifest/client/HelmReadout.h>
#include <manifest/host/Start.h>
#include <manifest/world/State.h>

namespace Scene = Jettison::Scene;
using Manifest::Client::CabinPage;
using Manifest::Client::CabinPlace;
using Manifest::Client::CabinScreens;
using Manifest::Client::CabinSources;
using Manifest::Client::ClientModel;
using Manifest::Client::HelmReadout;
using Manifest::Client::HelmView;
using Manifest::Client::MapReadings;
using Manifest::Client::Scope;

namespace
{
// The screens' documents' size, which their UI's frame has here too.
constexpr int kWidth = 640;
constexpr int kHeight = 480;

std::unique_ptr<Jettison::Ui::UiSystem> MakeUi(Jettison::Vfs::FileSystem &files)
{
	Manifest::Client::RegisterTypes();
	files.AddMount({"engine", MANIFEST_ENGINE_ASSETS});
	files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
	auto pUi = std::make_unique<Jettison::Ui::UiSystem>(files, kWidth, kHeight);
	(void)Jettison::App::LoadShellFonts(*pUi);
	pUi->SetLanguage("en");
	Manifest::Client::StarLines::Register();
	return pUi;
}


// The element of the cabin's page of that name, or of what is about them all, "edge", if it is seen: on
// the screen of that number, from the left, or by default on whichever has it.
Rml::Element *Seen(std::string_view page, const std::string &id, int screen = -1)
{
	const std::string source = std::format("ui/manifest/cabin-{}.rml", page);
	for (int each = 0; each < Rml::GetNumContexts(); ++each)
	{
		Rml::Context *pContext = Rml::GetContext(each);
		if (screen >= 0 && pContext->GetName() != std::format("screen {}", screen))
			continue;
		for (int at = 0; at < pContext->GetNumDocuments(); ++at)
			if (Rml::ElementDocument *pDocument = pContext->GetDocument(at);
			    pDocument->GetSourceURL() == source)
				if (Rml::Element *pElement = pDocument->GetElementById(id);
				    pElement != nullptr && pElement->IsVisible(true))
					return pElement;
	}
	return nullptr;
}


// What a pilot reads there, empty for what is not seen: its text, the parts not shown left out.
std::string Read(std::string_view page, const std::string &id, int screen = -1)
{
	const auto read = [](auto &self, Rml::Element &element) -> std::string
	{
		if (!element.IsVisible())
			return {};
		if (const auto *pText = rmlui_dynamic_cast<const Rml::ElementText *>(&element))
			return pText->GetText();
		std::string text;
		for (int at = 0; at < element.GetNumChildren(); ++at)
			text += self(self, *element.GetChild(at));
		return text;
	};
	Rml::Element *pElement = Seen(page, id, screen);
	return pElement != nullptr ? read(read, *pElement) : std::string{};
}


// A figure a pilot reads there; -1 for none, which no screen shows.
double Figure(std::string_view page, const std::string &id)
{
	std::string text = Read(page, id);
	std::erase(text, ',');
	return text.empty() ? -1.0 : std::strtod(text.c_str(), nullptr);
}
} // namespace


TEST_CASE("The cabin's screens are there while a ship that has them is flown, each drawn as it changes")
{
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	entt::registry scene;
	CabinScreens screens;
	HelmReadout helm;
	helm.flown = true;
	helm.speed = 92.0;
	helm.stationDistance = 400.0;
	Scope scope;
	scope.metres = 1000.0;
	scope.ships = {{40, 60}};
	const auto frame = [&](entt::entity model)
	{
		screens.Update(
		    ui, scene, model,
		    {.helm = helm,
		     .nearStation = [](bool) { return true; },
		     .scope = [&scope](const Scope &) { return scope; },
		     .map = [](const MapReadings &) { return MapReadings{}; },
		     .named = [](const std::string &id) { return id; }});
		ui.Update(0.0);
	};
	const auto shows = [&](entt::entity model)
	{
		const auto &places = scene.get<Scene::ScreensComponent>(model).places;
		return places.size() == 3 && places[0].place == "left" &&
		       places[0].screen == screens.Screen(CabinPlace::Left) && places[1].place == "centre" &&
		       places[1].screen == screens.Screen(CabinPlace::Centre) && places[2].place == "right" &&
		       places[2].screen == screens.Screen(CabinPlace::Right) &&
		       std::ranges::all_of(places, [](const auto &place) { return place.brightness > 0.0f; });
	};
	const auto revisions = [&]
	{
		std::array<std::uint64_t, 3> drawn{};
		std::ranges::transform(
		    ui.Screens(), drawn.begin(), [](const auto &screen) { return screen.revision; });
		return drawn;
	};

	// None before a seat is taken, nor in a ship without them.
	frame(entt::null);
	CHECK(ui.Screens().empty());

	const entt::entity one = scene.create();
	frame(one);
	REQUIRE(ui.Screens().size() == 3);
	for (const auto &screen : ui.Screens())
	{
		CHECK(screen.width == kWidth);
		CHECK(screen.height == kHeight);
		CHECK_FALSE(screen.overlay->Draws().empty());
	}
	CHECK(shows(one));

	// Each drawn again as what it shows changes, and not for what cannot be read of it.
	frame(one);
	const auto drawn = revisions();
	helm.speed = 92.2;
	helm.stationDistance = 400.3;
	helm.thrustUp = 50;
	frame(one);
	CHECK(revisions() == drawn);
	helm.speed = 95.0;
	frame(one);
	CHECK(revisions() == std::array{drawn[0] + 1, drawn[1], drawn[2]});
	helm.stationDistance = 402.0;
	frame(one);
	CHECK(revisions() == std::array{drawn[0] + 1, drawn[1], drawn[2] + 1});
	scope.ships = {{42, 60}};
	frame(one);
	CHECK(revisions() == std::array{drawn[0] + 1, drawn[1] + 1, drawn[2] + 1});

	// Read again in another language, the scope's lines are there again.
	ui.SetLanguage("de");
	const auto lines = [&] { return ui.Screens()[1].overlay->Draws().size(); };
	const std::size_t before = lines();
	frame(one);
	frame(one);
	CHECK(lines() == before);

	// The scene made again with the model the same entity: lit again.
	scene.remove<Scene::ScreensComponent>(one);
	frame(one);
	CHECK(shows(one));

	// Another ship's are others, on the pages the player has them on, and with the ship left, or one
	// that has none, they are gone.
	screens.Press(CabinPlace::Left, screens.Next(CabinPlace::Left));
	frame(one);
	CHECK(screens.Page(CabinPlace::Left) == CabinPage::Docking);
	const Scene::ScreenHandle first = screens.Screen(CabinPlace::Left);
	const entt::entity two = scene.create();
	frame(two);
	REQUIRE(ui.Screens().size() == 3);
	CHECK(screens.Screen(CabinPlace::Left) != first);
	CHECK(screens.Page(CabinPlace::Left) == CabinPage::Docking);
	CHECK(shows(two));
	frame(entt::null);
	CHECK(ui.Screens().empty());
	for (const CabinPlace place : {CabinPlace::Left, CabinPlace::Centre, CabinPlace::Right})
		CHECK(screens.Screen(place).IsNull());
	CHECK(ui.Problems() == 0);
}


TEST_CASE("Each screen flips through every page, and one left on automatic turns to docking by itself")
{
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	entt::registry scene;
	const entt::entity model = scene.create();
	CabinScreens screens;
	HelmReadout helm;
	helm.flown = helm.berth = true;
	helm.distance = 400.0;
	Scope scope;
	scope.metres = 1000.0;
	const auto frame = [&]
	{
		screens.Update(
		    *pUi, scene, model,
		    {.helm = helm,
		     .nearStation = [](bool) { return true; },
		     .scope = [&scope](const Scope &) { return scope; },
		     .map = [](const MapReadings &) { return MapReadings{}; },
		     .named = [](const std::string &id) { return id; }});
		pUi->Update(0.0);
	};

	// The page a screen has up: the one name lit on its edge, whose document it shows.
	const auto up = [](int screen)
	{
		std::string shown;
		for (const std::string_view page : Manifest::Client::kCabinPages)
			if (Seen("edge", std::format("name-{}", page), screen)->IsClassSet("up"))
				shown += page;
		return shown;
	};
	frame();
	CHECK(up(0) == "flight");
	CHECK(up(1) == "scope");
	CHECK(up(2) == "stores");
	CHECK(Seen("edge", "names", 0)->IsClassSet("automatic"));

	constexpr std::array kPlaces{CabinPlace::Left, CabinPlace::Centre, CabinPlace::Right};
	const std::array<std::string, 6> ids{"speed", "distance", "ahead", "mass", "reach", "place"};
	helm.pelletsLow = true;
	for (int screen = 0; screen < 3; ++screen)
	{
		CAPTURE(screen);
		const CabinPlace place = kPlaces[static_cast<std::size_t>(screen)];
		std::string seen;
		for (int press = 0; press < (screen == 0 ? 5 : 6); ++press)
		{
			screens.Press(place, screens.Next(place));
			frame();
			const CabinPage page = screens.Page(place);
			CHECK(up(screen) == NameOf(page));
			CHECK_FALSE(Seen("edge", "names", screen)->IsClassSet("automatic"));
			seen += std::format("{} ", NameOf(page));

			// The page's own document is up, whatever the others show, and the warning is on it.
			CHECK(Seen(NameOf(page), ids.at(static_cast<std::size_t>(page))) != nullptr);
			CHECK(Read("edge", "warning", screen) == "Pellets low");
		}
		CHECK(
		    seen == (screen == 0 ? "docking thrust stores scope map "
		                         : "flight docking thrust stores scope map "));
		screens.Press(place, screens.Next(place));
		frame();
		CHECK(Seen("edge", "names", screen)->IsClassSet("automatic"));
	}

	// Near the berth the right screen turns to the docking page and, further off, back; turned by the
	// player it stays.
	helm.distance = 40.0;
	frame();
	CHECK(up(2) == "docking");
	helm.distance = 400.0;
	frame();
	CHECK(up(2) == "stores");
	screens.Choose({std::nullopt, std::nullopt, CabinPage::Thrust});
	helm.distance = 40.0;
	frame();
	CHECK(up(2) == "thrust");
	CHECK(up(0) == "flight");
	CHECK(pUi->Problems() == 0);
}


TEST_CASE("Every page's words and figures fit in every language, clear of the warning")
{
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;

	// The widest a flight shows.
	Manifest::Client::FlightReadings flight;
	flight.speed = flight.closing = {99'999.0, 0};
	flight.height = {9.9, 1};
	flight.sinking = {888.0, 0};
	Manifest::Client::TargetReadings target;
	target.distance = {888.0, 0};
	target.aside = 180;
	target.rise = 88;
	target.throttle = -100;
	Manifest::Client::DockingReadings docking;
	docking.speed = docking.closing = {99'999.0, 0};
	docking.across = docking.height = docking.match = {{888.0, 0}, 2.0, false};
	docking.top = docking.nose = {{180.0, 0}, 15.0, false};
	Manifest::Client::StoresReadings stores;
	stores.reactionMass = 88'880;
	stores.pellets = 8'888;
	stores.airDays = {888.0, 0};
	Manifest::Client::ThrustReadings thrust;
	thrust.ahead = thrust.right = thrust.up = thrust.throttle = -100;
	thrust.heat = 100;
	thrust.gravity = {8.8, 1};
	Scope scope;
	MapReadings map;
	Manifest::Client::EdgeReadings edge;
	edge.warning.descent = {88.0, 0};
	edge.warning.credits = 88'888;
	std::string station = "Frontier 88 Port";
	Jettison::Ui::DataModel &data = ui.CreateDataModel("cabin");
	data.Bind("flight", &flight);
	data.Bind("docking", &docking);
	data.Bind("stores", &stores);
	data.Bind("thrust", &thrust);
	data.Bind("scope", &scope);
	data.Bind("map", &map);
	data.Bind("edge", &edge);
	data.Bind("station", &station);
	data.Bind("place", &station);
	data.Bind("system", &station);
	for (const std::string_view page : Manifest::Client::kCabinPages)
		ui.Show(ui.LoadDocument(std::format("ui/manifest/cabin-{}.rml", page)));
	ui.Show(ui.LoadDocument("ui/manifest/cabin-edge.rml"));
	struct Edges
	{
		float left, top, right, bottom;
	};
	const auto edges = [](Rml::Element &element) -> Edges
	{
		const Rml::Vector2f at = element.GetAbsoluteOffset(Rml::BoxArea::Border);
		const Rml::Vector2f size = element.GetBox().GetSize(Rml::BoxArea::Border);
		return {at.x, at.y, at.x + size.x, at.y + size.y};
	};
	const auto fits = [](Rml::Element *pElement)
	{ return pElement != nullptr && pElement->GetScrollWidth() <= pElement->GetClientWidth(); };

	// Each row's label clear of its reading, or over it, each row clear of the next, and all of them of
	// the warning's band; with how many rows are seen.
	const auto rows = [&](const std::string &page, std::initializer_list<const char *> names)
	{
		CAPTURE(page);
		const float band = edges(*Seen("edge", "under")).top;
		float foot = 0.0f;
		int seen = 0;
		for (const char *pName : names)
		{
			Rml::Element *pElement = Seen(page, pName);
			if (pElement == nullptr)
				continue;
			++seen;
			CAPTURE(pName);
			Rml::ElementList labels;
			Rml::ElementList readings;
			Rml::ElementList bars;
			pElement->GetElementsByClassName(labels, "label");
			pElement->GetElementsByClassName(readings, "reading");
			pElement->GetElementsByClassName(bars, "bar");
			REQUIRE(labels.size() == 1);
			REQUIRE(readings.size() == 1);
			const Edges row = edges(*pElement);
			const Edges label = edges(*labels.front());
			const Edges reading = edges(*readings.front());
			CHECK(row.top >= foot);
			foot = row.bottom;
			CHECK(label.left >= row.left);
			CHECK(label.right <= row.right);
			CHECK(reading.right <= row.right);
			CHECK(reading.left >= row.left);
			CHECK(reading.right > reading.left);
			CAPTURE(label.right - reading.left);
			CAPTURE(label.bottom - reading.top);
			const bool clear = label.right + 8.0f <= reading.left || label.bottom <= reading.top;
			CHECK(clear);
			if (!bars.empty())
			{
				const Edges bar = edges(*bars.front());
				CAPTURE(label.right - bar.left);
				CAPTURE(bar.right - reading.left);
				CHECK(label.right + 4.0f <= bar.left);
				CHECK(bar.right + 4.0f <= reading.left);
			}
		}
		CHECK(foot <= band);
		return seen;
	};
	for (const std::string_view language : {"en", "fr", "de", "ja"})
	{
		ui.SetLanguage(language);
		CAPTURE(language);
		for (const std::string_view stage : {"docked", "flight", "landing"})
			for (const bool other : {false, true})
			{
				CAPTURE(stage);
				CAPTURE(other);
				target.stage = stage;
				target.berth = other;
				docking.target = stores.target = target;
				docking.opening = flight.opening = flight.rising = other;
				flight.low = stage == "landing";
				thrust.assist = other;
				thrust.pressed = stage == "docked" ? "" : other ? "back" : "right";
				for (const char *pName : {"flight", "docking", "stores", "thrust"})
					data.Changed(pName);
				ui.Update(0.0);
				CHECK(rows("flight", {"speed", "closing", "height", "sinking"}) == 2);
				CHECK(
				    rows(
				        "docking", {"target", "way", "speed", "closing", "across", "height", "top",
				                    "nose", "match"}) == (stage == "docked"   ? 1
				                                          : stage == "flight" ? 4
				                                                              : 6));
				if (stage != "landing")
					CHECK(
					    rows("stores", {"target", "way", "mass", "pellets", "air"}) ==
					    (stage == "flight" ? 5 : 4));
				CHECK(
				    rows("thrust", {"ahead", "right", "up", "throttle", "heat", "felt", "assist"}) ==
				    7);
			}
		for (const std::string_view warning :
		     {"hard", "damage", "oxygen", "mass", "pellets", "owed", "docks", "assist"})
		{
			CAPTURE(warning);
			edge.warning.name = warning;
			data.Changed("edge");
			ui.Update(0.0);
			CHECK_FALSE(Read("edge", "warning").empty());
			CHECK(fits(Seen("edge", "warning")));
			CHECK((Seen("edge", "edge") != nullptr) == (warning == "hard"));
		}
		for (const std::string_view page : Manifest::Client::kCabinPages)
		{
			CAPTURE(page);
			CHECK_FALSE(Read("edge", std::format("name-{}", page)).empty());
			CHECK(fits(Seen("edge", std::format("name-{}", page))));
		}
		CHECK(fits(Seen("scope", "none")));
		for (const std::string_view leg :
		     {"", "Departing", "Clearing", "Cruising", "Transiting", "Arriving"})
		{
			CAPTURE(leg);
			map.leg = leg;
			data.Changed("map");
			ui.Update(0.0);
			for (const char *pLine : {"place", "under"})
			{
				CHECK_FALSE(Read("map", pLine).empty());
				CHECK(fits(Seen("map", pLine)));
			}
		}
	}
	CHECK(ui.Problems() == 0);
}


// L106's exit criterion. The pilot here sees the three screens alone: what each document shows and, for
// the centre one's picture, the pad's outline on the scope. There is no HUD and no panel.
TEST_CASE("A pilot in the starter's cabin undocks, flies, is warned and docks by its screens alone")
{
	const std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Jettison::Sim::SimWorld &world = session->World();
	ClientModel model{world, Manifest::Host::HostedServices(*session)};
	Manifest::Test::TestShell shell{world};
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	HelmView view;
	CabinScreens screens;

	// The page the right screen turned to.
	std::string_view right;
	const auto frame = [&]
	{
		world.Step();
		model.Refresh();
		view.Update(shell, model);
		const HelmReadout &helm = model.Readout();
		screens.Update(
		    *pUi, shell.scene.Registry(), view.CabinModel(),
		    {.helm = helm,
		     .nearStation = [&](bool last) { return NearStation(model.View(), helm, last); },
		     .scope =
		         [&](const Scope &last)
		     {
			     const entt::registry &registry = world.Registry();
			     return ReadScope(
			         registry, *model.Fleet(), model.ShipEntity(), model.StationEntity(), helm,
			         view.NearbyAt(registry), last);
		     },
		     .map = [&](const MapReadings &last) { return ReadMap(model, helm, last); },
		     .named = [](const std::string &id) { return "the " + id; }});
		right = NameOf(screens.Page(CabinPlace::Right));
		pUi->Update(0.0);
	};
	model.Provision("Ada", "Ada Co", "Kestrel");
	frame();
	const std::string home = model.View().ships.front().dockedAt;
	model.Helm(true);
	frame();
	REQUIRE(view.CabinModel() != entt::null);

	// Docked: where it is, on the map, and what it has aboard.
	CHECK(Read("flight", "speed-figure") == "0.0");
	CHECK(Read(right, "docked") == "Docked");
	CHECK(Read(right, "target-name") == "the " + home);
	CHECK(Read(right, "mass-figure") == "4,000");
	CHECK(Figure(right, "air-figure") > 5.0);
	CHECK(Read("map", "place") == "the " + home);
	CHECK(Read("map", "under").starts_with("the System"));
	CHECK(Read("scope", "reach").empty());
	CHECK(Read("edge", "warning", 2).empty());

	// The speeds asked, in metres a second to the ship's right, up and ahead, held by its assist.
	const double most =
	    double{world.Registry().get<Jettison::Physics::Handling>(model.ShipEntity()).maxSpeed};
	const auto fly = [&](double aside, double up, double ahead)
	{
		Jettison::Physics::FlightControls controls;
		controls.linear = glm::vec3{glm::dvec3{aside, up, -ahead} / most};
		(void)model.Pilot(controls);
		frame();
	};
	constexpr int kSecond = 60;

	// Let go of its pad, the scope takes the map's place, its pad under it, and the left screen has the
	// height, till the docks have lifted it clear and the station is what it flies by.
	model.Undock();
	const auto free = [&]
	{ return !Read(right, "distance").empty() && Read(right, "target-name") == "the " + home; };
	bool rose = false;
	for (int step = 0; step < 20 * kSecond && !free(); ++step)
	{
		fly(0.0, 0.0, 0.0);
		rose = rose || (Figure("flight", "height-figure") > 1.0 &&
		                Read(right, "target-name") == "Berth" && screens.ScopeShown().pad.size() == 6);
	}
	REQUIRE(free());
	CHECK(rose);
	CHECK(Read("map", "place").empty());
	CHECK(Figure("scope", "reach-figure") > 0.0);

	// Up out of the last metres, and off to a side and ahead: the station's distance and the way to it
	// go by.
	for (int step = 0; step < 6 * kSecond; ++step)
		fly(12.0, 3.0, 25.0);
	const HelmReadout &helm = model.Readout();
	CHECK(Figure(right, "distance") == doctest::Approx(helm.stationDistance).epsilon(0.01));
	CHECK(Figure(right, "aside") == std::abs(static_cast<double>(helm.stationBearing)));
	CHECK((Seen(right, "way") != nullptr));
	CHECK(Figure("flight", "speed-figure") == doctest::Approx(helm.speed).epsilon(0.05));
	CHECK(screens.ScopeShown().drift);
	CHECK(screens.ScopeShown().decks.size() > 4);

	// Its berth asked for, the right screen has the berth and the way to it, and the scope its mark.
	model.Travel(home);
	for (int step = 0; step < 10 * kSecond && Read(right, "target-name") != "Berth"; ++step)
		fly(0.0, 0.0, 0.0);
	REQUIRE(Read(right, "target-name") == "Berth");
	CHECK(Figure(right, "distance") == doctest::Approx(helm.distance).epsilon(0.01));
	CHECK(Figure(right, "rise") == std::abs(static_cast<double>(helm.elevation)));

	// Where the berth is on the scope, in metres to the right and behind, by the reach the screen
	// gives.
	const auto berth = [&]
	{
		const Manifest::Client::Scope &scope = screens.ScopeShown();
		glm::dvec2 at{0.0};
		if (scope.berth)
			at = *scope.berth;
		else
			for (std::size_t side = 0; side < std::min<std::size_t>(scope.pad.size(), 4); ++side)
				at += glm::dvec2{scope.pad[side].from + scope.pad[side].to} / 8.0;
		const double reach =
		    Figure("scope", "reach-figure") * (Read("scope", "reach").ends_with("km") ? 1000.0 : 1.0);
		return at * (reach / Manifest::Client::kScopeRadius);
	};

	// Back over it, then down, too fast at first, till both screens warn of it.
	const auto over = [&](double sinking)
	{
		constexpr double kGain = 1.0;
		constexpr double kFastest = 15.0;
		const glm::dvec2 off = berth();
		const glm::dvec2 speed = glm::clamp(off * kGain, -kFastest, kFastest);
		fly(speed.x, -sinking, -speed.y);
		return glm::length(off);
	};
	double off = over(0.0);
	for (int step = 0; step < 120 * kSecond && off > 1.0; ++step)
		off = over(0.0);
	CHECK(off <= 1.0);
	for (int step = 0; step < 60 * kSecond && Read("edge", "warning", 0).empty(); ++step)
		(void)over(6.0);
	CHECK(Read("edge", "warning", 0).starts_with("Too fast: "));
	CHECK(Seen("edge", "edge") != nullptr);
	CHECK(Read("edge", "warning", 2).starts_with("Too fast: "));
	REQUIRE(Figure(right, "distance") > 5.0);

	// Slowed, the warning goes, and the last metres go by the height and the clamp's limits, their
	// lamps lit but for the speed's, till the ship stops within them all and is docked.
	bool cleared = false;
	bool limits = false;
	for (int step = 0; step < 180 * kSecond && Read(right, "docked").empty(); ++step)
	{
		const double height = Figure("flight", "height-figure");
		(void)over(height < 0.0 ? 2.0 : height > 0.8 ? std::clamp(height * 0.5, 1.0, 2.0) : 0.0);
		cleared = cleared || Read("edge", "warning", 0).empty();
		limits = limits ||
		         (Seen("docking", "nose") != nullptr && Seen("docking", "nose")->IsClassSet("met") &&
		          Seen("docking", "across")->IsClassSet("met") &&
		          Seen("docking", "match")->IsClassSet("unmet"));
	}
	CHECK(cleared);
	CHECK(limits);
	CHECK(Read(right, "docked") == "Docked");
	CHECK(Read("edge", "warning", 2).empty());
	frame();
	CHECK(model.View().ships.front().dockedAt == home);
	CHECK(Read("map", "place") == "the " + home);

	// Read by a pilot, the warning cost the ship nothing.
	CHECK_FALSE(world.Registry().all_of<Manifest::World::Arrears>(model.ShipEntity()));
	CHECK(pUi->Problems() == 0);
}
