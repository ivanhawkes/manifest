#pragma once

#include <cstdint>
#include <string_view>

#include <manifest/types/Decimal.h>


namespace Manifest::Core
{
// The price rules the hosted market and the sandbox share, and the multiples the hosted market puts
// on a base price, which bound it (docs/pricing.md, "Base prices").

// How far a venue's own making and needing move its price from the market's, either way, in basis
// points (W19's balance, 2026-11-21): a venue that only makes a good prices it at 0.7 of the market,
// one that only wants it at 1.3.
inline constexpr std::int64_t kVenueBiasBps = 3'000;

// The broker's curve's price empty, as a multiple of the native price: r C T / (T + (C - 1) h), r at
// the target and r / C from (C + 1) T up (D-102).
inline constexpr std::int64_t kCurveCeiling = 4;

// Basis points of a price, doubled, over which half the spread is the spread's basis points. A spread
// is below it, so a bid stays above 0 and an ask under twice the curve's price.
inline constexpr std::int64_t kHalfSpreadScale = 20'000;

// The exact price an item's basePrice text holds; zero when the text is invalid or negative.
Decimal BasePrice(std::string_view text);

// Whether the text is a base price content accepts: exact nonnegative microcredits, at most the
// largest price over the most the hosted multiples reach together, so no price made from it is capped.
bool IsValidBasePrice(std::string_view text);

// The market price: the base price scaled by the scarcity of the whole market, demand over supply,
// clamped. A base price IsValidBasePrice accepts always gives a representable price.
Decimal MarketPrice(Decimal basePrice, double supply, double demand);
} // namespace Manifest::Core
