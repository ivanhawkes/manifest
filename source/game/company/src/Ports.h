#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include <jettison/sim/SimWorld.h>

#include <manifest/command/Requests.h>
#include <manifest/content/Content.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Identities.h>

namespace Manifest::Company
{
// Registers StartPort, DeliverPort and AbandonPort and the ports' system (kPortSystem, L05) between
// pricing and the berths. The identities, the fleet and the content must outlive the world.
void RegisterPorts(
    Jettison::Sim::SimWorld &world, Command::Requests &requests, World::Identities &identities,
    Travel::Fleet &fleet, const Content::ContentSet &content);

// Registers ObserveRunning, StartExtraction, DeliverExtraction, StartColony and DeliverColony, and the
// extraction and colonies' systems (kExtractionSystem, L06; kColonySystem, L87) between the ports and
// the berths. The identities and the content must
// outlive the world.
void RegisterConcessions(
    Jettison::Sim::SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Content::ContentSet &content);

// Grants the frontier region's concession to the company whose port there is built (L06, D-160): for
// the term its Deposits publish, of running time from the running clock's present count, over the
// region's reserves. Nothing for a region not on the frontier, or one granted already: a grant is never
// renewed.
void GrantConcession(
    Jettison::Sim::SimWorld &world, World::Identities &identities, const std::string &regionId,
    const std::string &companyId);

// Adds the totes to the stock's holding of the item at the venue, at most what its warehouse there has
// room for, and gives what it added.
std::uint64_t AddTotes(
    World::Stock &stock, const std::string &venueId, const std::string &itemId, std::uint64_t totes);

// The totes of the item the stock holds, at every venue.
std::uint64_t HeldTotes(const World::Stock &stock, std::string_view itemId);
} // namespace Manifest::Company
