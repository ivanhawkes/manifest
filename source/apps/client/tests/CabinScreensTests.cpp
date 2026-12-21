#include "CabinScreens.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string_view>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <doctest/doctest.h>
#include <entt/entt.hpp>

#include <jettison/app/Fonts.h>
#include <jettison/render/Overlay.h>
#include <jettison/render/Screen.h>
#include <jettison/scene/Components.h>
#include <jettison/ui/DataModel.h>
#include <jettison/ui/UiSystem.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/client/ClientModel.h>
#include <manifest/client/HelmReadout.h>

namespace Scene = Jettison::Scene;
using Manifest::Client::CabinScreens;
using Manifest::Client::HelmReadout;
using Manifest::Client::LeftReadings;

namespace
{
// The left screen's document's size, which its UI's frame has here too.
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
	return pUi;
}
} // namespace


TEST_CASE("The cabin's left screen is there while a ship that has it is flown, and drawn as it changes")
{
	Jettison::Vfs::FileSystem files;
	const std::unique_ptr<Jettison::Ui::UiSystem> pUi = MakeUi(files);
	Jettison::Ui::UiSystem &ui = *pUi;
	entt::registry scene;
	CabinScreens screens;
	HelmReadout helm;
	helm.speed = 92.0;
	const auto frame = [&](entt::entity model)
	{
		screens.Update(ui, scene, model, helm);
		ui.Update(0.0);
	};
	const auto shows = [&](entt::entity model)
	{
		const auto &places = scene.get<Scene::ScreensComponent>(model).places;
		return places.size() == 1 && places.front().place == "left" &&
		       places.front().screen == screens.Left() && places.front().brightness > 0.0f;
	};

	// None before a seat is taken, nor in a ship without one.
	frame(entt::null);
	CHECK(ui.Screens().empty());

	const entt::entity one = scene.create();
	frame(one);
	REQUIRE(ui.Screens().size() == 1);
	CHECK(ui.Screens().front().width == kWidth);
	CHECK(ui.Screens().front().height == kHeight);
	CHECK_FALSE(ui.Screens().front().overlay->Draws().empty());
	CHECK(shows(one));

	// Drawn again as a figure shown changes, and not for what cannot be read of it.
	const std::uint64_t drawn = ui.Screens().front().revision;
	helm.speed = 92.2;
	frame(one);
	CHECK(ui.Screens().front().revision == drawn);
	helm.speed = 95.0;
	frame(one);
	CHECK(ui.Screens().front().revision == drawn + 1);

	// The scene made again with the model the same entity: lit again.
	scene.remove<Scene::ScreensComponent>(one);
	frame(one);
	CHECK(shows(one));

	// Another ship's is another, and with the ship left, or one that has none, it is gone.
	const Scene::ScreenHandle first = screens.Left();
	const entt::entity two = scene.create();
	frame(two);
	REQUIRE(ui.Screens().size() == 1);
	CHECK(screens.Left() != first);
	CHECK(ui.Screens().front().screen == screens.Left());
	CHECK(shows(two));
	frame(entt::null);
	CHECK(ui.Screens().empty());
	CHECK(screens.Left().IsNull());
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
