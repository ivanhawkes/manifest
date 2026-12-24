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
using Manifest::Client::CabinScreens;
using Manifest::Client::CentreReadings;
using Manifest::Client::ClientModel;
using Manifest::Client::HelmReadout;
using Manifest::Client::HelmView;
using Manifest::Client::LeftReadings;
using Manifest::Client::RightReadings;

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


// The element of the cabin's document of that name, "left", "centre" or "right", if it is seen.
Rml::Element *Seen(std::string_view screen, const std::string &id)
{
	const std::string source = std::format("ui/manifest/cabin-{}.rml", screen);
	for (int each = 0; each < Rml::GetNumContexts(); ++each)
	{
		Rml::Context *pContext = Rml::GetContext(each);
		for (int at = 0; at < pContext->GetNumDocuments(); ++at)
			if (Rml::ElementDocument *pDocument = pContext->GetDocument(at);
			    pDocument->GetSourceURL() == source)
			{
				Rml::Element *pElement = pDocument->GetElementById(id);
				return pElement != nullptr && pElement->IsVisible(true) ? pElement : nullptr;
			}
	}
	return nullptr;
}


// What a pilot reads there, empty for what is not seen: its text, the parts not shown left out.
std::string Read(std::string_view screen, const std::string &id)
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
	Rml::Element *pElement = Seen(screen, id);
	return pElement != nullptr ? read(read, *pElement) : std::string{};
}


// A figure a pilot reads there; -1 for none, which no screen shows.
double Figure(std::string_view screen, const std::string &id)
{
	std::string text = Read(screen, id);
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
	CentreReadings centre;
	centre.scoped = true;
	centre.scope.metres = 1000.0;
	centre.scope.ships = {{40, 60}};
	const auto frame = [&](entt::entity model)
	{
		screens.Update(ui, scene, model, helm, centre, [](const std::string &id) { return id; });
		ui.Update(0.0);
	};
	const auto shows = [&](entt::entity model)
	{
		const auto &places = scene.get<Scene::ScreensComponent>(model).places;
		return places.size() == 3 && places[0].place == "left" && places[0].screen == screens.Left() &&
		       places[1].place == "centre" && places[1].screen == screens.Centre() &&
		       places[2].place == "right" && places[2].screen == screens.Right() &&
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
	frame(one);
	CHECK(revisions() == drawn);
	helm.speed = 95.0;
	frame(one);
	CHECK(revisions() == std::array{drawn[0] + 1, drawn[1], drawn[2]});
	helm.stationDistance = 402.0;
	frame(one);
	CHECK(revisions() == std::array{drawn[0] + 1, drawn[1], drawn[2] + 1});
	centre.scope.ships = {{42, 60}};
	frame(one);
	CHECK(revisions() == std::array{drawn[0] + 1, drawn[1] + 1, drawn[2] + 1});

	// Read again in another language, the centre's lines are there again.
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

	// Another ship's are others, and with the ship left, or one that has none, they are gone.
	const Scene::ScreenHandle first = screens.Left();
	const entt::entity two = scene.create();
	frame(two);
	REQUIRE(ui.Screens().size() == 3);
	CHECK(screens.Left() != first);
	CHECK(shows(two));
	frame(entt::null);
	CHECK(ui.Screens().empty());
	CHECK(screens.Left().IsNull());
	CHECK(screens.Centre().IsNull());
	CHECK(screens.Right().IsNull());
	CHECK(ui.Problems() == 0);
}


TEST_CASE("The left screen's document reads its figures, and fits in every language")
{
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	LeftReadings left;
	Jettison::Ui::DataModel &data = ui.CreateDataModel("cabin");
	data.Bind("left", &left);
	const Jettison::Ui::DocumentHandle document = ui.LoadDocument("ui/manifest/cabin-left.rml");
	ui.Show(document);
	const auto show = [&]
	{
		data.Changed("left");
		ui.Update(0.0);
	};
	left.speed = {92.0, 0};
	left.closing = {5.6, 1};
	show();
	CHECK(ui.ElementText(document, "speed-figure") == "92");
	CHECK(ui.ElementText(document, "closing-figure") == "5.6");
	Rml::ElementDocument *pDocument = ui.Context().GetDocument(0);
	REQUIRE(pDocument != nullptr);
	const auto seen = [&](const char *pId)
	{
		const Rml::Element *pElement = pDocument->GetElementById(pId);
		return pElement != nullptr && pElement->IsVisible(true);
	};
	CHECK(seen("speed"));
	CHECK_FALSE(seen("height"));
	CHECK_FALSE(seen("warning"));
	CHECK_FALSE(seen("edge"));

	// The widest a flight shows, and each label and warning: each label above its reading, both within
	// their row, the rows clear of the warning, and the warning within its band.
	left.speed = left.closing = {99'999.0, 0};
	left.height = {9.9, 1};
	left.sinking = {888.0, 0};
	for (const std::string_view language : {"en", "fr", "de", "ja"})
	{
		ui.SetLanguage(language);
		pDocument = ui.Context().GetDocument(0);
		for (const bool low : {false, true})
			for (const bool away : {false, true})
				for (const char *pWarning : {"hard", "oxygen", "mass", "pellets"})
				{
					CAPTURE(language);
					CAPTURE(low);
					CAPTURE(away);
					CAPTURE(pWarning);
					left.low = low;
					left.opening = left.rising = away;
					left.warning = pWarning;
					show();
					CHECK(seen("speed") == !low);
					CHECK(seen("height") == low);
					CHECK(seen("edge") == (left.warning == "hard"));
					Rml::Element *pBand = pDocument->GetElementById("warning");
					CHECK(seen("warning"));
					CHECK(pBand->IsClassSet("hard") == (left.warning == "hard"));
					CHECK_FALSE(ui.ElementText(document, "warning").empty());
					CHECK(pBand->GetScrollWidth() <= pBand->GetClientWidth());
					for (const char *pRow :
					     low ? std::array{"height", "sinking"} : std::array{"speed", "closing"})
					{
						CAPTURE(pRow);
						Rml::Element *pRowElement = pDocument->GetElementById(pRow);
						Rml::Element *pLabel = pRowElement->GetChild(0);
						Rml::Element *pReading = pRowElement->GetChild(1);
						CHECK(pLabel->GetClientWidth() > 0.0f);
						CHECK(
						    pLabel->GetAbsoluteTop() + pLabel->GetOffsetHeight() <=
						    pReading->GetAbsoluteTop());
						CHECK(pLabel->GetOffsetHeight() < pReading->GetOffsetHeight());
						CHECK(pLabel->GetAbsoluteLeft() >= pRowElement->GetAbsoluteLeft());
						CHECK(
						    pLabel->GetAbsoluteLeft() + pLabel->GetOffsetWidth() <=
						    pRowElement->GetAbsoluteLeft() + pRowElement->GetOffsetWidth());
						CHECK(pReading->GetAbsoluteLeft() >= pRowElement->GetAbsoluteLeft());
						CHECK(
						    pRowElement->GetAbsoluteTop() + pRowElement->GetOffsetHeight() <=
						    pBand->GetAbsoluteTop());
					}
				}
	}
	CHECK(ui.Problems() == 0);
}


TEST_CASE("The right and the centre screens' words and figures fit in every language")
{
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;

	// The widest a flight shows.
	RightReadings right;
	right.distance = {888.0, 0};
	right.aside = 180;
	right.rise = 88;
	right.throttle = -100;
	right.across = right.height = right.closing = {{888.0, 0}, 2.0, false};
	right.top = right.nose = {{180.0, 0}, 15.0, false};
	right.reactionMass = 88'880;
	right.pellets = 8'888;
	right.airDays = {888.0, 0};
	right.descent = {88.0, 0};
	right.credits = 88'888;
	CentreReadings centre;
	std::string station = "Frontier 88 Port";
	Jettison::Ui::DataModel &data = ui.CreateDataModel("cabin");
	data.Bind("right", &right);
	data.Bind("station", &station);
	data.Bind("centre", &centre);
	data.Bind("place", &station);
	data.Bind("system", &station);
	ui.Show(ui.LoadDocument("ui/manifest/cabin-right.rml"));
	ui.Show(ui.LoadDocument("ui/manifest/cabin-centre.rml"));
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
	for (const std::string_view language : {"en", "fr", "de", "ja"})
	{
		ui.SetLanguage(language);
		CAPTURE(language);
		for (const std::string_view stage : {"docked", "flight", "landing"})
			for (const bool berth : {false, true})
				for (const std::string_view warning : {"hard", "damage", "owed", "docks", "assist"})
				{
					CAPTURE(stage);
					CAPTURE(warning);
					right.stage = stage;
					right.berth = berth;
					right.warning = warning;
					data.Changed("right");
					ui.Update(0.0);
					Rml::Element *pBand = Seen("right", "warning");
					REQUIRE(pBand != nullptr);
					CHECK_FALSE(Read("right", "warning").empty());
					CHECK(pBand->GetScrollWidth() <= pBand->GetClientWidth());

					// Each row's label clear of its reading, or over it, and each row clear of the
					// next.
					float foot = 0.0f;
					for (const std::string name :
					     {"target", "way", "mass", "pellets", "air", "across", "height", "top", "nose",
					      "match"})
					{
						Rml::Element *pElement = Seen("right", name);
						if (pElement == nullptr)
							continue;
						CAPTURE(name);
						Rml::ElementList labels;
						Rml::ElementList readings;
						pElement->GetElementsByClassName(labels, "label");
						pElement->GetElementsByClassName(readings, "reading");
						REQUIRE(labels.size() == 1);
						REQUIRE(readings.size() == 1);
						const Edges row = edges(*pElement);
						const Edges label = edges(*labels.front());
						const Edges reading = edges(*readings.front());
						CHECK(row.top >= foot);
						foot = row.bottom;
						CHECK(label.left >= row.left);
						CHECK(reading.right <= row.right);
						CHECK(reading.right > reading.left);
						CAPTURE(label.right - reading.left);
						CAPTURE(label.bottom - reading.top);
						const bool clear =
						    label.right + 8.0f <= reading.left || label.bottom <= reading.top;
						CHECK(clear);
					}
					CHECK(foot <= edges(*pBand).top);
				}
		for (const std::string_view leg :
		     {"", "Departing", "Clearing", "Cruising", "Transiting", "Arriving"})
		{
			CAPTURE(leg);
			centre.leg = leg;
			data.Changed("centre");
			ui.Update(0.0);
			for (const char *pLine : {"place", "under"})
			{
				Rml::Element *pElement = Seen("centre", pLine);
				REQUIRE(pElement != nullptr);
				CHECK_FALSE(Read("centre", pLine).empty());
				CHECK(pElement->GetScrollWidth() <= pElement->GetClientWidth());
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
	const auto frame = [&]
	{
		world.Step();
		model.Refresh();
		view.Update(shell, model);
		screens.Update(
		    *pUi, shell.scene.Registry(), view.CabinModel(), model.Readout(),
		    ReadCentreScreen(
		        model, world.Registry(), model.Readout(), view.NearbyAt(world.Registry()),
		        screens.CentreShown()),
		    [](const std::string &id) { return "the " + id; });
		pUi->Update(0.0);
	};
	model.Provision("Ada", "Ada Co", "Kestrel");
	frame();
	const std::string home = model.View().ships.front().dockedAt;
	model.Helm(true);
	frame();
	REQUIRE(view.CabinModel() != entt::null);

	// Docked: where it is, on the map, and what it has aboard.
	CHECK(Read("left", "speed-figure") == "0.0");
	CHECK(Read("right", "docked") == "Docked");
	CHECK(Read("right", "target-name") == "the " + home);
	CHECK(Read("right", "mass-figure") == "4,000");
	CHECK(Figure("right", "air-figure") > 5.0);
	CHECK(Read("centre", "place") == "the " + home);
	CHECK(Read("centre", "under").starts_with("the System"));
	CHECK(Read("centre", "reach").empty());
	CHECK(Read("right", "warning").empty());

	// The speeds asked, in metres a second to the ship's right, up and ahead, held by its assist.
	const double most =
	    double{world.Registry().get<Jettison::Physics::Handling>(model.ShipEntity()).maxSpeed};
	const auto fly = [&](double right, double up, double ahead)
	{
		Jettison::Physics::FlightControls controls;
		controls.linear = glm::vec3{glm::dvec3{right, up, -ahead} / most};
		(void)model.Pilot(controls);
		frame();
	};
	constexpr int kSecond = 60;

	// Let go of its pad, the scope takes the map's place, its pad under it, and the left screen has the
	// height, till the docks have lifted it clear and the station is what it flies by.
	model.Undock();
	const auto free = [&]
	{ return !Read("right", "distance").empty() && Read("right", "target-name") == "the " + home; };
	bool rose = false;
	for (int step = 0; step < 20 * kSecond && !free(); ++step)
	{
		fly(0.0, 0.0, 0.0);
		rose =
		    rose || (Figure("left", "height-figure") > 1.0 && Read("right", "target-name") == "Berth" &&
		             screens.CentreShown().scope.pad.size() == 6);
	}
	REQUIRE(free());
	CHECK(rose);
	CHECK(Read("centre", "place").empty());
	CHECK(Figure("centre", "reach-figure") > 0.0);

	// Up out of the last metres, and off to a side and ahead: the station's distance and the way to it
	// go by.
	for (int step = 0; step < 6 * kSecond; ++step)
		fly(12.0, 3.0, 25.0);
	const HelmReadout &helm = model.Readout();
	CHECK(Figure("right", "distance") == doctest::Approx(helm.stationDistance).epsilon(0.01));
	CHECK(Figure("right", "aside") == std::abs(static_cast<double>(helm.stationBearing)));
	CHECK((Seen("right", "way") != nullptr));
	CHECK(Figure("left", "speed-figure") == doctest::Approx(helm.speed).epsilon(0.05));
	CHECK(screens.CentreShown().scope.drift);
	CHECK(screens.CentreShown().scope.decks.size() > 4);

	// Its berth asked for, the right screen has the berth and the way to it, and the scope its mark.
	model.Travel(home);
	for (int step = 0; step < 10 * kSecond && Read("right", "target-name") != "Berth"; ++step)
		fly(0.0, 0.0, 0.0);
	REQUIRE(Read("right", "target-name") == "Berth");
	CHECK(Figure("right", "distance") == doctest::Approx(helm.distance).epsilon(0.01));
	CHECK(Figure("right", "rise") == std::abs(static_cast<double>(helm.elevation)));

	// Where the berth is on the scope, in metres to the right and behind, by the reach the screen
	// gives.
	const auto berth = [&]
	{
		const Manifest::Client::Scope &scope = screens.CentreShown().scope;
		glm::dvec2 at{0.0};
		if (scope.berth)
			at = *scope.berth;
		else
			for (std::size_t side = 0; side < std::min<std::size_t>(scope.pad.size(), 4); ++side)
				at += glm::dvec2{scope.pad[side].from + scope.pad[side].to} / 8.0;
		const double reach =
		    Figure("centre", "reach-figure") * (Read("centre", "reach").ends_with("km") ? 1000.0 : 1.0);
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
	for (int step = 0; step < 60 * kSecond && Read("left", "warning").empty(); ++step)
		(void)over(6.0);
	CHECK(Read("left", "warning") == "Too fast to land");
	CHECK(Seen("left", "edge") != nullptr);
	CHECK(Read("right", "warning").starts_with("Too fast: "));
	REQUIRE(Figure("right", "distance") > 5.0);

	// Slowed, the warning goes, and the last metres go by the height and the clamp's limits, their
	// lamps lit but for the speed's, till the ship stops within them all and is docked.
	bool cleared = false;
	bool limits = false;
	for (int step = 0; step < 180 * kSecond && Read("right", "docked").empty(); ++step)
	{
		const double height = Figure("left", "height-figure");
		(void)over(height < 0.0 ? 2.0 : height > 0.8 ? std::clamp(height * 0.5, 1.0, 2.0) : 0.0);
		cleared = cleared || Read("left", "warning").empty();
		limits =
		    limits ||
		    (Seen("right", "nose") != nullptr && Seen("right", "nose")->IsClassSet("met") &&
		     Seen("right", "across")->IsClassSet("met") && Seen("right", "match")->IsClassSet("unmet"));
	}
	CHECK(cleared);
	CHECK(limits);
	CHECK(Read("right", "docked") == "Docked");
	CHECK(Read("right", "warning").empty());
	frame();
	CHECK(model.View().ships.front().dockedAt == home);
	CHECK(Read("centre", "place") == "the " + home);

	// Read by a pilot, the warning cost the ship nothing.
	CHECK_FALSE(world.Registry().all_of<Manifest::World::Arrears>(model.ShipEntity()));
	CHECK(pUi->Problems() == 0);
}
