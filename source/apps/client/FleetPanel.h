#pragma once

#include <string_view>

#include <RmlUi/Core/ElementDocument.h>

#include <jettison/input/Actions.h>
#include <jettison/ui/DataModel.h>

#include <manifest/client/Fleet.h>

#include "PadKeys.h"

namespace Manifest::Client
{
// The fleet screen (docs/client.md, "The fleet screen"), ui/manifest/fleet.rml: every ship of the
// company, one pressed being the one the player is then with. Its rows are the ship-bound screens' too,
// for the choice each of them has.
class FleetPanel
{
  public:
	// Its own input context, over the shell's while it is shown and in the helm's place: a gamepad's
	// way about it. The keyboard's is the document's own.
	static constexpr std::string_view kContext = "fleet";

	// The data model's "fleet".
	void Bind(Jettison::Ui::DataModel &data);

	void DefineInput(Jettison::Input::InputSystem &input);

	// The rows as they now are, whatever screen is shown.
	void Present(FleetScreen screen);

	// The keys put on the ship chosen, in the document shown, where they are on nothing of it.
	void KeepFocus(Rml::ElementDocument &document) const;

	// What the gamepad did this frame. True to close the screen.
	bool Poll(const Jettison::Input::InputSystem &input, Rml::Context &context) const;

  private:
	Jettison::Ui::DataModel *m_pData{nullptr};
	FleetScreen m_screen;
	PadKeys m_padKeys;
};
} // namespace Manifest::Client
