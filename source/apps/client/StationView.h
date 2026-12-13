#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include <entt/entt.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <jettison/dock/Definitions.h>
#include <jettison/dock/Docks.h>
#include <jettison/scene/Components.h>
#include <jettison/scene/Scene.h>

namespace Manifest::Client
{
// What a landing pad's lamps and the marks at its corners say, each told by its mark's shape as well as
// its colour: nothing, where its state is not known; free, a green ring; held for another ship, an
// amber bar; taken, a red cross; or the player's own, a blue ring, blinking.
enum class PadSign : std::uint8_t
{
	Unknown,
	Free,
	Held,
	Taken,
	Own
};

// Each of a station's pads' signs for the ship flown, by its number less one. A world the server
// streams to holds the ship's own pad alone, so the others' states are what the server sent: none
// where the world's own are to be read, and a pad past their end is unknown.
std::vector<PadSign> PadSigns(
    const entt::registry &world, entt::entity station, entt::entity ship,
    const std::vector<Jettison::Dock::BerthState> *pStreamed);

// A pad as the scene shows it: its place on the deck, its way up and its size, in the station's axes;
// the node its parts stand on, in its own axes, +Y up and its nose's way -Z; the marks at its corners;
// the lamps and the floodlights on its poles; and what they show.
struct ShownPad
{
	glm::dvec3 at{0.0};
	glm::dvec3 up{0.0, 1.0, 0.0};
	glm::vec2 size{0.0f};
	entt::entity node{entt::null};
	PadSign sign{PadSign::Unknown};
	std::vector<entt::entity> marks;
	std::vector<entt::entity> lamps;
	std::vector<entt::entity> floodlights;

	// A lamp's radius beside it.
	float lampRadius{0.0f};
};

// A station as the scene shows it: the entities made for it, its proxy first, all but its pads' marks,
// and its pads by their numbers less one.
struct ShownStation
{
	std::vector<entt::entity> parts;
	std::vector<ShownPad> pads;
};

// The station built to the layout, on the proxy given (docs/client.md, "The helm"): its decks and piers
// plated, with windows in their walls and a lit line along each drop; and each pad a plate with its
// outline, its number, a line to the arrow its ship's nose goes by, and the poles that light it
// (Content::PadPoles), its floodlights off and its sign unknown. Built entities, which the caller takes
// away.
ShownStation MakeStation(
    entt::registry &scene, entt::entity proxy, const Jettison::Dock::PlatformLayout &layout,
    const Jettison::Dock::BerthClasses &classes);

// The pads brought to their signs, for a ship at the place in the station's axes: the pads near it
// floodlit, with its own from farther off, and its own pad's lamps grown with the distance, so they are
// as plain at 2 km as beside it.
void ShowPads(
    Jettison::Scene::Scene &shown, ShownStation &station, std::span<const PadSign> signs,
    const glm::dvec3 &ship);

// The flown ship's landing light, a spot straight down from its underside, for the ship at the place in
// the station's axes, its middle resting that far over a deck: lit over its own pad, a circle on it as
// bright at any height and as wide as the ship is high, so it closes to nothing at touchdown.
void ShowLandingLight(
    Jettison::Scene::LightComponent &light, const ShownStation &station, const glm::dvec3 &ship,
    double rest);
} // namespace Manifest::Client
