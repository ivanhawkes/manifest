#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/sim/SimWorld.h>

#include <manifest/command/Requests.h>
#include <manifest/content/Content.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Identities.h>

namespace Manifest::Company
{
// Registers StartPort, DeliverPort, AbandonPort and BidOperation and the ports' system (kPortSystem,
// L05, L85) between pricing and the berths. The requests, the identities, the fleet and the content
// must outlive the world.
void RegisterPorts(
    Jettison::Sim::SimWorld &world, Command::Requests &requests, World::Identities &identities,
    Travel::Fleet &fleet, const Content::ContentSet &content);

// What a running observation advances besides the concessions: the expeditions (L09).
using Observed = std::function<void(Jettison::Sim::SimWorld &)>;

// Registers ObserveRunning, StartExtraction, DeliverExtraction, StartColony, DeliverColony and
// AbandonColony, and the
// extraction and colonies' systems (kExtractionSystem, L06; kColonySystem, L87) between the ports and
// the berths; each observation accepted then advances what is observed. The identities and the content
// must outlive the world.
void RegisterConcessions(
    Jettison::Sim::SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Content::ContentSet &content, Observed observed);

// Registers FundExpedition, DeliverExpedition and LaunchExpedition (L09), SetPairBans and
// SetPairOutage (L10), CancelExpedition, ExtendExpedition and RaiseExpeditionCap (L88) and HaulMoongate
// (L35, a gate site and a link added to a running world, as an opened pair's are), and returns
// what advances the expeditions as the running clock is observed. The identities, the fleet and the
// content must outlive the world.
Observed RegisterExpeditions(
    Jettison::Sim::SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Travel::Fleet &fleet, const Content::ContentSet &content);

// Registers Lobby and the lobbies' system (kLobbySystem, L14) after the colonies' and before the
// berths. The identities and the content must outlive the world.
void RegisterLobbies(
    Jettison::Sim::SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Content::ContentSet &content);

// Registers LaunchRegions (L42) and the frontier's system (kFrontierSystem, L12) after the berths and
// the observation, the step's last, as it creates what they read. The identities, the fleet and the
// content must outlive the world.
void RegisterFrontier(
    Jettison::Sim::SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Travel::Fleet &fleet, const Content::ContentSet &content);

// The running clock's count: none before its first observation.
std::uint64_t RunningOf(const entt::registry &registry, const World::Identities &identities);

// Moves from the ship's cargo into the stock, at the venue it is docked at, as many totes of each of
// the goods as the stock still needs, each an activity of the kind named and its handling charged the
// ship's company (World::PayHandling); whether any moved.
bool Unload(
    Jettison::Sim::SimWorld &world, const World::Identities &identities,
    const Content::ContentSet &content, const std::vector<Content::ItemTotes> &goods,
    World::Cargo &cargo, World::Stock &stock, const World::Ship &ship, const std::string &shipId,
    std::string_view what);

// Whether the stock holds all of the goods.
bool AllIn(const World::Stock &stock, const std::vector<Content::ItemTotes> &goods);

// Whether the region is on a planet of a system the world generated (L12) that an open stargate pair
// from the venue reaches: its far end has no station till a port is built there, so the pair's origin
// serves it, as it holds the pair's store (D-165).
bool PairServes(
    const entt::registry &registry, const World::Identities &identities, std::string_view venueId,
    std::string_view regionId);

// Grants the frontier region's concession to the company given, whose port there is built (L06, D-160)
// or whose debt claims it (L30): for the term its Deposits publish, of running time from the running
// clock's present count, over the region's reserves. Nothing for a region not on the frontier, or one
// granted already: a grant is never renewed.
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
