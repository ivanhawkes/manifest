#include "FleetPanel.h"

#include <algorithm>
#include <string>
#include <utility>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>

namespace Manifest::Client
{
void FleetPanel::Bind(Jettison::Ui::DataModel &data)
{
	m_pData = &data;
	data.Bind("fleet", &m_screen);
}


void FleetPanel::DefineInput(Jettison::Input::InputSystem &input)
{
	const std::string context{kContext};
	input.DefineContext(context);
	m_padKeys.Define(input, context);
}


void FleetPanel::Present(FleetScreen screen)
{
	if (screen == m_screen)
		return;
	m_screen = std::move(screen);
	m_pData->Changed("fleet");
}


void FleetPanel::KeepFocus(Rml::ElementDocument &document) const
{
	Rml::Element *pFocus = document.GetContext()->GetFocusElement();
	if (pFocus != nullptr && pFocus != &document && pFocus != document.GetContext()->GetRootElement())
		return;
	const auto chosen = std::ranges::find(m_screen.ships, true, &FleetRow::chosen);
	if (chosen == m_screen.ships.end())
		return;
	if (Rml::Element *pShip = document.GetElementById("fleet-" + chosen->shipId))
		pShip->Focus();
}


bool FleetPanel::Poll(const Jettison::Input::InputSystem &input, Rml::Context &context) const
{
	return m_padKeys.Press(input, context);
}
} // namespace Manifest::Client
