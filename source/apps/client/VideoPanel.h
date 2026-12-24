#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include <RmlUi/Core/ElementDocument.h>

#include <jettison/app/Game.h>
#include <jettison/input/Actions.h>
#include <jettison/ui/DataModel.h>
#include <jettison/ui/StringTable.h>

#include <manifest/client/VideoScreen.h>

#include "PadKeys.h"

namespace Manifest::Client
{
// How long a change that could leave no picture waits to be kept before it is put back.
inline constexpr std::chrono::seconds kTrialTime{15};

// The video screen (docs/client.md, "The video screen"), ui/manifest/video.rml: the display settings
// the shell lists, each set through it, with presets over them. A change to how frames reach the
// monitor is on trial: put back unless the player keeps it in time, and until then not in their
// settings, so that a start after a run ended blind has the picture from before.
class VideoPanel
{
  public:
	using Clock = std::chrono::steady_clock;

	// Its own input context, as the fleet screen's.
	static constexpr std::string_view kContext = "video";

	// The data model's "video"; save writes the player's settings.
	void Bind(Jettison::Ui::DataModel &data, std::function<void()> save);

	void DefineInput(Jettison::Input::InputSystem &input);

	// Each frame, with the document while the screen is shown and null while it is not, which puts a
	// change on trial back, as its time running out does.
	void Present(
	    Jettison::App::Shell &shell, const Jettison::Ui::StringTable &strings,
	    Rml::ElementDocument *pDocument, bool large, Clock::time_point now);

	void Set(
	    Jettison::App::Shell &shell, std::string_view key, std::string_view value,
	    Clock::time_point now);

	void SetPreset(Jettison::App::Shell &shell, std::string_view preset);

	// The change on trial kept, or put back.
	void Keep(Jettison::App::Shell &shell);

	void PutBack(Jettison::App::Shell &shell);

	// What the gamepad did this frame. True to close the screen.
	bool Poll(const Jettison::Input::InputSystem &input, Rml::Context &context) const;

  private:
	// The setting changed, what the run had, what the player's file has, and when it is put back.
	struct Trial
	{
		std::string key;
		std::string value;
		std::string before;
		std::optional<std::string> kept;
		Clock::time_point until;
	};

	void Focus(Rml::ElementDocument &document);

	Jettison::Ui::DataModel *m_pData{nullptr};
	std::function<void()> m_save;
	VideoScreen m_screen;
	std::optional<Trial> m_trial;

	// The element the keys go to once it is seen, empty for where they are.
	std::string m_focus;
	PadKeys m_padKeys;
};
} // namespace Manifest::Client
