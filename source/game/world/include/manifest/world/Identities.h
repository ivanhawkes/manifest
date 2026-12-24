#pragma once

#include <entt/entity/registry.hpp>

#include <algorithm>
#include <any>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <jettison/sim/SimWorld.h>

#include <manifest/content/Content.h>
#include <manifest/content/Growth.h>
#include <manifest/world/Social.h>
#include <manifest/world/State.h>

namespace Manifest::World
{
// A hash of text that takes any view of it, so an unordered container keyed by std::string, with
// std::equal_to<>, is looked up by a view and copies nothing. Not noexcept, on purpose: libstdc++ then
// keeps each node's hash, so a lookup compares hashes before text and does not hash its bucket's other
// keys again to find the bucket's end (a company expedition case 29.3 s to 28.1 s in Release).
struct TextHash
{
	using is_transparent = void;
	std::size_t operator()(std::string_view text) const
	{
		return std::hash<std::string_view>{}(text);
	}
};

// The saved part of Identities: how many IDs each issued kind has handed out.
struct IdentityCounters
{
	std::map<Kind, std::uint64_t> issued;
};

// The n of an ID Issue gives the kind, "<Kind>n"; none for any other ID.
std::optional<std::uint64_t> IssuedNumber(Kind kind, std::string_view id);

// The entities with the component, in the order of their issued IDs' numbers.
template <typename T>
std::vector<entt::entity> InIssuedOrder(const entt::registry &registry, Kind kind, auto idOf)
{
	std::vector<std::pair<std::uint64_t, entt::entity>> ordered;
	for (const auto [entity, each] : registry.view<const T>().each())
		ordered.emplace_back(IssuedNumber(kind, idOf(entity, each)).value_or(0), entity);
	std::ranges::sort(ordered);
	std::vector<entt::entity> entities;
	entities.reserve(ordered.size());
	for (const auto &[number, entity] : ordered)
		entities.push_back(entity);
	return entities;
}

// The hosted world's names: the lookup from a kind and ID to its entity, and the counters new IDs
// come from. The counters are saved; the lookup is derived from the entities' Identity components
// and rebuilt on every load. An entity with an Identity is created through Create and no other way,
// or the lookup misses it.
class Identities final : public Jettison::Sim::WorldService
{
  public:
	// A new entity in the registry with its Identity. Null, creating nothing, for an empty ID or one
	// the kind already has.
	entt::entity Create(entt::registry &registry, Kind kind, std::string id);

	// Destroys an entity Create made, and its name with it.
	void Destroy(entt::registry &registry, entt::entity entity);

	// Null when the world has no such entity.
	entt::entity Find(Kind kind, std::string_view id) const;

	// An ID for a new Principal, Company, Organisation, Ship, Order, Tender, Concession, Extraction,
	// Colony, Expedition, Freight, Warrant, Forward, Auction, Loan or Party, "<Kind>n" with n counting
	// from 1, skipping any the kind already has, and never handed out twice, across saves. The number
	// is spent here, so a caller checks everything that could reject the action first. None once the
	// kind's counter is exhausted. A kind that is not issued (a region, an account) is a programming
	// error.
	std::optional<std::string> Issue(Kind kind);

	// Find, for an entity the world must hold: a miss is a programming error.
	entt::entity Require(Kind kind, std::string_view id) const;

	// Create, for an ID the caller has checked is new: a refusal is a programming error.
	entt::entity MustCreate(entt::registry &registry, Kind kind, std::string id);

	// Issue, where no refusal could give back what the step has written already: an exhausted counter
	// throws std::overflow_error, which stops the step.
	std::string MustIssue(Kind kind);

	// The n of the kind's last ID Issue gave, 0 before the first.
	std::uint64_t LastIssued(Kind kind) const
	{
		const auto issued = m_counters.issued.find(kind);
		return issued == m_counters.issued.end() ? 0 : issued->second;
	}

	// Copies the content set for the world to grow its own of, as the systems generated in it add to
	// its lists (Content::Growth, L12), and gives that one: what the world's modules are registered
	// with. Its address and all but those lists stay as they are. The base outlives this; a world whose
	// content is never set does not grow.
	const Content::ContentSet &SetContent(const Content::ContentSet &base);

	// The world's content set grown by the systems the registry holds and the colonies' ports built on
	// them (L90), for the one that adds a system or builds such a port to call as it does. Every
	// pointer, reference and view into the lists is then dangling, so only on the stepping thread,
	// between the passes a system shares over threads, where no caller keeps one; what is worked out
	// from them is made again (FromContent). A load grows it so too.
	void Grow(const entt::registry &registry);

	// Whether the region is a ruined world's with its market open, so its remediation can be built
	// (L33), as Procurement::Queue has it: one in the grown content's scenario. None is with no content
	// set.
	bool Restorable(std::string_view regionId) const;

	// Moves as the content set grows and as a save is loaded.
	std::uint64_t ContentVersion() const
	{
		return m_contentVersion;
	}

	// The totes a ship's hold carries, by its hull and the systems fitted to it, none for a ship with
	// none; none at all for systems that give it no whole number of totes up to kMaxHoldTotes.
	using HoldOf = std::function<std::optional<std::uint64_t>(const Ship &, const Systems *)>;

	// The litres each count of an item fills (Content::LitresPerTote).
	using LitresOf = std::function<std::uint64_t(std::string_view)>;

	// The rules Hold and Room answer by and Prepare holds each ship's cargo to. Unset, as in a world
	// with no company commands, a load checks each hold against kMaxHoldTotes alone.
	void SetHolds(HoldOf holds, LitresOf litres)
	{
		m_holds = std::move(holds);
		m_litres = std::move(litres);
	}

	// The litres each count of the item fills by that rule, a tote's before it has run.
	std::uint64_t LitresPerTote(std::string_view itemId) const
	{
		return m_litres ? m_litres(itemId) : Core::kLitresPerTote;
	}

	// The litres the cargo fills, each opened tote a whole one; all a ship carries, its company's
	// cargo, the freight it is chartered for and its passengers; and what is left of its hold.
	std::uint64_t Filled(const Cargo &cargo) const;
	std::uint64_t Laden(const entt::registry &registry, entt::entity ship) const;
	std::uint64_t FreeLitres(const entt::registry &registry, entt::entity ship) const;

	// The totes of the item, or its cases, the ship's hold has room for now.
	std::uint64_t Room(
	    const entt::registry &registry, entt::entity ship, std::string_view itemId) const;

	// The ship's hold by the rule SetHolds gave; none before it has run.
	std::optional<std::uint64_t> Hold(const Ship &ship, const Systems *pSystems) const
	{
		return m_holds ? m_holds(ship, pSystems) : std::nullopt;
	}

	// The most of each fuel a ship holds, its tanks' reaction mass and its magazine's pellets, by its
	// hull and the systems fitted to it; none for systems it cannot carry.
	using FuelTanksOf = std::function<std::optional<Fuel>(const Ship &, const Systems *)>;

	// The rule FuelTanks answers by and Prepare holds each ship's Fuel to. Unset, a load checks only
	// that each ship's fuel is a number of at least 0.
	void SetFuelTanks(FuelTanksOf tanks)
	{
		m_fuelTanks = std::move(tanks);
	}

	// The ship's tanks by the rule SetFuelTanks gave; none before it has run.
	std::optional<Fuel> FuelTanks(const Ship &ship, const Systems *pSystems) const
	{
		return m_fuelTanks ? m_fuelTanks(ship, pSystems) : std::nullopt;
	}

	// What AI-run regions' rights cost (World::RegionPrice); unset, none is for sale.
	void SetRegionPrice(const Content::RegionPriceTuning &tuning)
	{
		m_regionPrice = tuning;
	}

	const std::optional<Content::RegionPriceTuning> &RegionPrice() const
	{
		return m_regionPrice;
	}

	// Where a region's corruption trait passes into the next band players see (CorruptionBandOf);
	// unset, every region reads Clean.
	void SetCorruptionBands(const Content::CorruptionBandTuning &tuning)
	{
		m_corruptionBands = tuning;
	}

	const std::optional<Content::CorruptionBandTuning> &CorruptionBands() const
	{
		return m_corruptionBands;
	}

	// What the companies' social scores run on (L122); unset, the world keeps none.
	void SetSocial(SocialRules rules)
	{
		m_social = std::move(rules);
	}

	const std::optional<SocialRules> &Social() const
	{
		return m_social;
	}

	void Save(Jettison::Serialise::BinaryWriter &writer) const override;

	// Fails the save for two entities of one kind and ID, an empty ID, a Stock, Cargo, Order, Region,
	// Production, Pantry, Sales, Reports, Fees, Arrears, Policy or Job that breaks its rules (Broken),
	// arrears on anything but a docked ship, a Booking or Terms that break their rules (L04), a booking
	// on no ship of its company or at a venue the world does not hold, terms on no market or denying a
	// company the world does not hold, Debts that break their rules, on no company or to an
	// account or an organisation the world does not hold, Fines that break their rules, on no region or
	// forgiving a company the world does not hold, a Borrowing that breaks its rules, on no region or
	// from a company the world does not hold (L30), a market report, or a bought one, of a venue the
	// world does not hold or a bought one held by no company, a holding's reserved totes that are not
	// its owner's sell orders' there, a LifeSupport of no number or less than nothing, or connected to
	// no venue, Systems that break their rules, or, once SetHolds has run, a ship with no hold or
	// carrying more than it holds, lots and opened totes together; a Fuel of no number or less than
	// nothing, or once SetFuelTanks has run, more of either than its ship holds; Knowledge, Facilities
	// or a Project that break their rules, a Project with no Stock or of no region with its Knowledge
	// and Facilities; a Tender that breaks its rules, of a region or project the world does not hold,
	// or open without its budget in its account, awarded without its total less what it paid (Owed)
	// there or its bond in its BondAccount or to no company, or closed with either; a TenderAccount or
	// BondAccount of no tender; and a Bid that breaks its rules, of no company, or on no open tender or
	// past its budget, or not by its ID; a running clock but the world's one; Deposits that break their
	// rules or in no region; a Concession that breaks its rules, on other than its own frontier region,
	// of a company the world does not hold, its ID given twice, or run longer than the running clock;
	// and an Extraction that breaks its rules, in a region with no deposits, of no company the world
	// holds, or with a Stock other than while Gathering (L06); a Colony that breaks its rules, on no
	// frontier region, of no company the world holds, or with a Stock other than while Gathering; a
	// Puppet on no polity or of no company the world holds; an Acquired on no region or of no company
	// the world holds (L87); a Lobbied on no region, of no company the world holds or for no quota
	// above the normal rate (L14); an Expedition that breaks its rules, of no company the world holds,
	// or with a Stock other than while Preparing (L09); and a Freight that breaks its rules, of a
	// company, venue or carrier the world does not hold, or a ship while it is awarded, since a closed
	// one keeps the ID of a ship sold since, or open without its fee in its account,
	// awarded without its price less what it paid there or its bond in its BondAccount, or closed with
	// either (L18); and a Warrant that breaks its rules, or held by a company or at a venue the world
	// does not hold (L19); and a Forward that breaks its rules, between companies or at a venue the
	// world does not hold, or with other than its margins in its BondAccount (L21); and an Auction that
	// breaks its rules, naming a company or at a venue the world does not hold, or with other than its
	// leading bid in its BondAccount (L24); and a Loan that breaks its rules, between companies the
	// world does not hold, or without the Warrant its borrower pledged (L22); and Parties that break
	// their rules, on no market or ship, waiting elsewhere than their origin, of a region or for a
	// venue the world does not hold, or of an ID never issued or in two places (L121). What depends on
	// a feature's own content, a project's needs, a tote's size and what a company may hold and charge,
	// is that feature's load check (Jettison::Sim::SimWorld::AddLoadCheck), run after this.
	std::any Prepare(
	    Jettison::Serialise::BinaryReader &reader, const entt::registry &loaded,
	    std::span<const entt::meta_any> queued, double simSeconds) const override;

	void Commit(std::any &prepared) noexcept override;

  private:
	// A kind and an ID, viewed: the index hashes and compares one, so a lookup copies no ID.
	using Name = std::pair<Kind, std::string_view>;

	struct NameHash
	{
		using is_transparent = void;
		// Not noexcept, as TextHash is not.
		std::size_t operator()(Name name) const;
	};

	struct NameEqual
	{
		using is_transparent = void;
		bool operator()(Name left, Name right) const noexcept
		{
			return left == right;
		}
	};

	// Hashed, not ordered: every step looks entities up by name, and nothing walks the index, so its
	// order decides nothing.
	using Index = std::unordered_map<std::pair<Kind, std::string>, entt::entity, NameHash, NameEqual>;

	// What Prepare reads from a save, for Commit to move into place.
	struct Loaded
	{
		IdentityCounters counters;
		Index index;
		Content::Growth growth;
	};

	Index m_index;
	IdentityCounters m_counters;
	const Content::ContentSet *m_pBase{nullptr};
	Content::ContentSet m_content;
	std::uint64_t m_contentVersion{0};
	HoldOf m_holds;
	LitresOf m_litres;
	FuelTanksOf m_fuelTanks;
	std::optional<Content::RegionPriceTuning> m_regionPrice;
	std::optional<Content::CorruptionBandTuning> m_corruptionBands;
	std::optional<SocialRules> m_social;
};
} // namespace Manifest::World
