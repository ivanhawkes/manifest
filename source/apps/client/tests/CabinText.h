#pragma once

#include <cstdlib>
#include <format>
#include <string>
#include <string_view>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementText.h>

// What a pilot sees on the screens of a cabin, whose documents are each in an RmlUi context of their
// own.
namespace Manifest::Test
{
// The element of the cabin's page of that name, or of what is about them all, "edge", if it is seen: on
// the screen of that number, from the left, or by default on whichever has it.
inline Rml::Element *Seen(std::string_view page, const std::string &id, int screen = -1)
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
inline std::string Read(std::string_view page, const std::string &id, int screen = -1)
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
inline double Figure(std::string_view page, const std::string &id)
{
	std::string text = Read(page, id);
	std::erase(text, ',');
	return text.empty() ? -1.0 : std::strtod(text.c_str(), nullptr);
}
} // namespace Manifest::Test
