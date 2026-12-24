#pragma once

#include <jettison/sim/SimWorld.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include <manifest/content/Content.h>
#include <manifest/world/Identities.h>

namespace Manifest::World
{
// Registers the hosted components, in the order that is the save's, and adds the Identities
// service, which the world owns and the returned reference reaches for the world's lifetime.
// RegisterTypes must have run.
Identities &RegisterWorld(Jettison::Sim::SimWorld &world);

// The selected scenario's organisations, then its regions, each with its Knowledge and Facilities and
// followed by its public and household accounts, its households' goods, its employer with its account
// and its projects, each Tendering with no stock, then its venues, each a
// broker holding the venue's stock, the broker's account with the authored treasury and the venue's
// empty account, in the scenario's order, so the same content creates the same entities. Throws
// std::invalid_argument for a content set with no scenario selected, or a world that already holds any
// of them.
void CreateInitialState(
    Jettison::Sim::SimWorld &world, Identities &identities, const Content::ContentSet &content);

// One region as CreateInitialState creates each of the scenario's, with its Knowledge, Facilities,
// Deposits where it has any, accounts, households, employer and projects: what a frontier generated
// while the world runs creates too (L12). Returns it. Throws std::invalid_argument for a world that
// already holds any of them.
entt::entity CreateRegion(
    Jettison::Sim::SimWorld &world, Identities &identities, const Content::ContentSet &content,
    const Content::RegionDefinition &region);

// One venue as CreateInitialState creates each of the scenario's: what a port site of a generated
// system is created as too (L90). Throws std::invalid_argument for a world that already holds it.
void CreateVenue(
    Jettison::Sim::SimWorld &world, Identities &identities, const Content::ContentSet &content,
    const Content::VenueDefinition &venue);

// The ID of the principal who directs the region's governor: empty for a governor no player directs,
// an AI's; none for a region no one governs, or governed by an organisation the world does not hold.
std::optional<std::string_view> DirectorOf(
    const entt::registry &registry, const Identities &identities, const Region &region);

// Whether the principal directs the company that owns the ship, which the world must hold, as the
// company must.
bool Owns(
    const entt::registry &registry, const Identities &identities, std::string_view principalId,
    entt::entity ship);

// Whether a docked ship is setting out: its journey accepted this step, weighed and paid for as the
// ship stood then, and its berth not yet released. Its hold and fittings are closed until it is.
bool SettingOut(const entt::registry &registry, entt::entity ship);

// The regions whose governor the principal directs, its colonies' puppet governments aside (L87).
std::size_t GovernedBy(
    const entt::registry &registry, const Identities &identities, std::string_view principalId);

// What the region's decision rights cost the principal (D-147), by the identities' RegionPrice tuning:
// creditsPerPersonRank for each of its people for each rank of the mean of its skills' ranks, 1 where
// it knows none, less mostUnhappyDiscount of it at no happiness and nothing at 100, times
// portfolioGrowth for each of the regions the principal governs already (GovernedBy, which a caller
// quoting many regions counts once), rounded to the nearest credit and held within half the ledger's
// int64. None for a region no one governs, a player governs or a colony's puppet government does, which
// are not for sale, and none at all while the tuning is unset.
std::optional<std::int64_t> RegionPrice(
    const entt::registry &registry, const Identities &identities, entt::entity region,
    std::size_t governed);

// What a company's debt takes off the region's price to it (L30, D-204): what the region owes it, once
// in default, as far as the price goes.
std::int64_t DebtCounted(
    const entt::registry &registry, entt::entity region, std::string_view companyId,
    std::int64_t price);

// The region's creditor with first claim on its concession (L30, D-204), once it owes perPerson credits
// for each of its people in all: the one it owes the most, of equals the longest owed, then by company
// ID. Null for none, or for one whose own player directs the region's governor.
const CreditLine *Claimant(
    const entt::registry &registry, const Identities &identities, entt::entity region,
    double perPerson);

// The band of a region's corruption trait, 0 to 1, by the identities' corruption bands: Clean below
// the first threshold, and each next band below the next, Rampant from the last; a value on a
// threshold is in the band above it. Clean while the tuning is unset.
CorruptionBand CorruptionBandOf(const Identities &identities, double corruption);

// The venue's booking terms (L04): its Market's, or for a venue whose owner has set none, revision 0,
// the tuning's premium and no one denied.
Terms TermsOf(
    const entt::registry &registry, const Identities &identities, std::string_view venueId,
    int defaultPriorityBps);

// Whether the venue admits the ship's company now (L04, D-048): a public venue everyone; a private one
// all but the companies its terms deny, and those too for a ship that holds an open booking there,
// accepted before the denial (D-041). False for a venue the content does not have, and for a port site
// no company has built (L05).
bool Admits(
    const entt::registry &registry, const Identities &identities, const Content::ContentSet &content,
    std::string_view venueId, entt::entity ship);

// Whether the venue admits the company's ships now, bookings aside.
bool AdmitsCompany(
    const entt::registry &registry, const Identities &identities, const Content::ContentSet &content,
    std::string_view venueId, std::string_view companyId);

// Closes the ship's open booking with the outcome, which is not None: what it holds of its cap goes
// back to its company's account, and for a breach what it took too, as far as the venue's account
// holds it; raised as an Activity, "booking-" and the outcome in kebab case, the credits returned.
void Close(
    Jettison::Sim::SimWorld &world, const Identities &identities, entt::entity ship,
    BookingOutcome outcome);

// Starts a preparing expedition's origin gate once its Stock at its venue holds all of the inputs, its
// equipment (L09), whoever delivered them, its company's ships or a government's tenders (L88): the
// Stock consumed and the work begun in this step, Building, raised as "expedition-building". Whether
// it started.
bool Equip(
    Jettison::Sim::SimWorld &world, entt::entity expedition,
    const std::vector<Content::ItemTotes> &inputs);
} // namespace Manifest::World
