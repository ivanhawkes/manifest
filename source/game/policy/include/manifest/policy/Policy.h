#pragma once

#include <entt/entity/registry.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/sim/SimWorld.h>

#include <manifest/command/Requests.h>
#include <manifest/content/Content.h>
#include <manifest/policy/TradeScripts.h>
#include <manifest/world/Identities.h>
#include <manifest/world/State.h>

namespace Manifest::Policy
{
// The players' command that sets their company's ship's standing trade policy (D-097), which its job
// reads at its next decision, a lot aboard included; allowance the lot has spent stays spent. A ship
// with no job is given one, choosing. Its thrust, in basis points, is every leg's (D-107), or 0 for
// the job to choose one with each trade; and whether the job bids on tenders and works the contracts it
// wins (D-101); the least a trade must be estimated to make of what its lot costs, in basis points,
// whatever the owner likes (D-135); and the influence it may pay on each bid, whole credits, 0, the
// default, for none (L02); and, from whether its owner is the world's own (World::Principal's npc),
// whether it is one of the world's own traders (World::Policy's worldTrader, L76). Refused, writing
// nothing, for a ship the world does not have (UnknownTarget), one of another company (NotAuthorised),
// one enabled with passengers aboard, whom a job would never bring anywhere (OnPolicy, L121), and a
// target, an allowance or an influence below 0 or a thrust past World::kFullThrustBps
// (InvalidQuantity). Whether the job may scout a market when it has long found no trade (L46), false by
// default. And the content's script that ranks its trades (Content::PolicyScripts, L39), by its name,
// empty, the default, for none; UnknownTarget for one the content does not have.
struct Set
{
	std::string shipId;
	bool enabled{false};
	std::int64_t targetProfit{0};
	std::int64_t lossAllowance{0};
	std::uint32_t thrustBps{0};
	bool contracts{false};
	std::uint32_t leastMarginBps{0};
	std::int64_t influence{0};
	bool scouting{false};
	std::string script{};
};

// The players' command that fixes their company's ship's standing route (World::StandingRoute, L46),
// which its job flies while its policy is enabled in place of trades of its own, or with no stops takes
// it away. A trade under way is dropped, its lot left aboard as any cargo and its contract the
// company's. A route set again at the same stations goes on where it was; any other starts at its
// first stop. Refused, writing nothing, for a ship the world does not have, or a stop at a station it
// does not have or of a good policies do not trade, licensed or not the scenario's (UnknownTarget); a
// ship of another company (NotAuthorised); a price not above 0 (InvalidPrice); and stops that are one,
// more than World::kMostRouteStops or all at one station, or a purchase of no totes or more than a
// warehouse's, or a sale of a number of them (InvalidQuantity).
struct SetRoute
{
	std::string shipId;
	std::vector<World::RouteStop> stops;
};

inline constexpr std::string_view kSetRoute = "Manifest.Policy.SetRoute";
inline constexpr std::uint32_t kRouteVersion = 1;

// The least margin of a bot's ship or an NPC's, by its number, spread evenly from 2% to 12% (D-135): as
// a market's prices close up, its haulers leave it a few at a time.
inline constexpr std::uint32_t kBotLeastMarginBps = 200;
inline constexpr std::uint32_t kBotMostMarginBps = 1'200;
std::uint32_t BotMarginBps(std::uint64_t number);

inline constexpr std::string_view kSet = "Manifest.Policy.Set";

// The host's command by which a deleted player's company passes to the AI (L01, D-148): their
// principal becomes the world's own (World::Principal's npc), so no client connects as them again;
// each of their company's ships, in entity order, has its policy enabled as an NPC trader's is, its
// target and allowance 0, its contracts on and its least margin BotMarginBps's by the NPCs counted,
// and any standing route taken away;
// and each polity they direct is the AI's, its regions AI-run and for sale. Sent by an administrator;
// refused for no such principal (UnknownTarget). Retiring one retired already changes nothing.
struct Retire
{
	std::string principalId;
};

inline constexpr std::string_view kRetire = "Manifest.Policy.Retire";

// Version 2 added the thrust; a version-1 command is refused as one of no registered version is.
inline constexpr std::uint32_t kVersion = 2;

// The system, by the name the step's table gives it (docs/policies.md, "Where it runs in the step"):
// after manifest.brokers and before the movement, each ship whose policy is enabled, in entity order,
// takes its job's next decisions from its owner's reports, through the players' own commands sent as
// its owner (Command::Requests::Act), weighing only venues with a pad its hull fits (Content::PadFits)
// and never a licensed item (Trade::Licensed):
// choosing a trade, or a destination for the lot aboard; flying to
// the source; buying there at the live ask, the rest cancelled, and loading what it bought; flying to
// the destination; and selling there at no less than the lot's floor, the rest cancelled and loaded
// back. A policy with no thrust of its own chooses the trade and thrust that make the most an hour, its
// estimate over its route's seconds (EstimateRoute), of each of fuel.thrustSharesBps the tanks can fly
// and, below one they cannot, the most they can; its legs then fly that thrust (W21). With the policy's
// contracts on, a job choosing a trade also bids on an open tender it can estimate from its owner's
// reports to make the target or a credit more than its best trade, whichever is more, within the
// budget, with its policy's influence where the tender's region the AI runs has a corruption above 0
// and the account holds it too (L02), through Procurement::Bid, and trades on (W12, D-101), its
// company's bids and contracts no
// more than its ships; a contract won, a ship free of a lot buys what the tender still owes, walking
// the live asks, carries it to the tender's venue and delivers it there (Procurement::Deliver), again
// while the delivery close allows, a ship one contract at a time. A job with nothing it can do blocks,
// keeping its cargo, until the next economic turn's last step. Where a player would stop to think it
// waits (L76, D-129), by its handicap, autopilot.world's for the world's own traders and
// autopilot.players' for the rest: dockedHours after its ship docks and choosingHours after it sells
// or delivers, counting the first in its routes' seconds, and it bids on a tender only biddingHours
// after its publication; and it buys lotShare of the totes that would make the most. A ship on a
// standing route flies that instead of all this, with the same pauses, and one whose policy scouts may
// fly to a market it knows little of once it has long found no trade (L46, docs/policies.md).
inline constexpr std::string_view kSystem = "manifest.policy";

// The system after manifest.berths that seizes cargo for arrears (D-100): as each simulation day's
// last step ends, each ship whose World::Arrears began charges.seizureGraceDays or more before, in
// entity order, has its cargo sold through its owner's commands (Company::Unload, Trade::Place): lot
// by lot in hold order, its opened life-support totes kept, a tote at a time at the venue's live bids,
// until the proceeds cover what is owed or the bids run out, the rest cancelled and loaded back. Its
// company's account then pays the arrears as far as it holds and the venue's has room. Seized totes
// of the job's lot leave it with their shares of its cost and charges, as a sale's do, and a job left
// with no lot chooses again.
inline constexpr std::string_view kSeizureSystem = "manifest.seizure";

// The system after it by which NPC companies buy regions (L03, D-147): as each simulation day's last
// step ends, each company whose principal is the world's own (World::Principal's npc) and governs no
// region, in entity order, buys the region the AI runs that costs it least (World::RegionPrice), by
// region ID of equals, through Company::Buy sent as its principal, while its account holds
// company.npcReserveTimes the price. A region a player governs is never for sale, so a player away
// loses nothing. In a scenario with lending each then keeps credit on offer to one region through
// Trade::OfferCredit (L30, D-204), at charges.arrearsRateBps, up to credit.npcShareBps of what its
// account holds past what it is owed: the region it lends already, or else the one of those with people
// and no NPC's credit whose households hold the least a head, by region ID of equals.
inline constexpr std::string_view kPurchaseSystem = "manifest.purchases";

// What a route is estimated at, at a thrust (D-097, D-100, D-107). Its charges, in whole credits:
// each venue's World::Fees as posted now for the ship's fee class (Content::FeeClass), the
// destination's docking fee unless the ship is docked there, and the source's too when there is one
// and the ship must fly there first; the life support of each leg flown, its hull's occupants for the
// leg's seconds at the thrust from where the ship is, or the source, to each station, were it to set
// out now (Travel::Estimated; Space::CruiseSeconds for a drive with no profile), at the company's last
// prices (World::Paid); and the fuel a drive with a profile burns on each leg so at the thrust and 1 g
// (Travel::Burned), for everything aboard and, on the leg into the
// destination, the lot's tonnes too, at the reported ask of the venue the leg leaves where the ship
// refuels there, the venue sells it and the company may buy it there (Trade::MayBuy), its last price
// where not; each leg's life support and fuel
// rounded up. Its seconds are each leg's cruise and fuel.legAllowanceSeconds. It is fuelled while the
// tanks can fly every leg with a hundredth and a gram to spare, filled at each venue the ship refuels
// at that sells the fuel. Its air lasts while the ship's own (World::AirOf) would for its seconds, with
// kAirMarginDays to spare where both of its goods are on sale at the destination, by its owner's
// reports, and kAirReserveDays where not, to go on to a venue that sells them; a ship in space, with
// nowhere to wait, needs no more than the way there. The ship is a World::Ship with a Sim::Transform,
// the thrust above 0 and at most full, and now the world's time (Jettison::Time::SimClock::Now).
struct Route
{
	std::int64_t charges{0};
	double seconds{0.0};
	bool fuelled{true};
	bool airLasts{true};
};

// The days of air a job keeps past a route's: for a queue at its end, and for the trip on to another
// planet at full thrust, some five days, from a station that sells none (D-209).
inline constexpr double kAirMarginDays = 1.0;
inline constexpr double kAirReserveDays = 6.0;

// The share left of its tanks, or of a cartridge, under which a job fills or replaces it where it is
// docked: a cartridge thrown away half used costs some 400 credits, and a starter so leaves with at
// least fifteen days of air.
inline constexpr double kRestockShare = 0.5;

Route EstimateRoute(
    const entt::registry &registry, const World::Identities &identities,
    const Content::ContentSet &content, entt::entity ship, double now, std::string_view sourceId,
    std::string_view destinationId, std::uint32_t thrustBps, double lotTonnes);

// The lowest sell limit, raw microcredits per the item's unit, at which every sale of n of the lot's
// totes nets at least ceil(n * floor / totes), the whole floor for all of them, however the book
// splits it into up to Trade::kMaxFills fills at or above the limit: each fill's gross is rounded to
// the nearest credit and its fee up, so a fill nets at most 1.5 credits less than its price times its
// units, less the fee's rate. At least 1; none for no totes, a fee that takes the whole gross, or a
// limit the ledger cannot hold.
std::optional<std::int64_t> SellLimit(
    std::int64_t floor, std::uint64_t totes, double unitsPerTote, int feeBps);

// Provisions the scenario's NPC traders (Content::TraderDefinition), in its order, as the initial
// state's last part, after the brokers' first quotes, as a player is provisioned: through
// Company::Provision sent by the host, its ship named Company::DefaultShipName's for its company's
// name and 1, each principal then marked the world's own (World::Principal's npc), and its ship's
// policy enabled through Set sent as it, its target and allowance 0, its contracts on, its least margin
// BotMarginBps's. Throws
// std::runtime_error for a trader the starter venue cannot take or whose company's name will not do,
// and std::invalid_argument for a content set with no scenario selected.
void ProvisionTraders(
    Jettison::Sim::SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Content::ContentSet &content);

// The payload, with Reflect. Safe to call again.
void RegisterTypes();

// Registers the command with the requests, the system with the world, after manifest.brokers and
// before the movement Travel::Register attaches, and the seizure after manifest.berths and before
// manifest.observe, all of which must be registered, as must the trade, company and procurement
// commands they send. The world, the requests, the identities and the content must outlive the world's
// last step. The scripts are the content's, loaded; without them a policy that names one has it fail.
void Register(
    Jettison::Sim::SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Content::ContentSet &content, std::shared_ptr<TradeScripts> pScripts = nullptr);
} // namespace Manifest::Policy
