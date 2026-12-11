#include <manifest/types/Pricing.h>

#include <algorithm>
#include <cmath>
#include <optional>

#include <jettison/core/Assert.h>

#include <manifest/types/Units.h>


namespace Manifest::Core
{
namespace
{
// A scarce good costs more, capped so one shortage cannot make a price explode.
constexpr double kPriceElasticity = 0.5;
constexpr double kMinPriceFactor = 0.2;
constexpr std::int64_t kMaxPriceFactor = 5;

// The most an ask's half spread multiplies the curve's price by, for a spread below kHalfSpreadScale.
constexpr std::int64_t kMaxHalfSpreadFactor = 2;

// The dearest base price, raw: the largest price over the multiples together, the whole market's
// scarcity, a venue that only wants the good, the curve with the broker's stock near 0 and an ask's
// half spread, 5 x 1.3 x 4 x 2 = 52 (L51). The venue's is in basis points, so the ratio is exact. The
// shipped spread of 1,000 basis points reaches 27.3, and the sandbox's local prices 5 x 1.9.
constexpr std::int64_t kMaxBasePrice = static_cast<std::int64_t>(
    static_cast<__int128>(Decimal::Max().Raw()) * kWholeBps /
    (static_cast<__int128>(kMaxPriceFactor) * (kWholeBps + kVenueBiasBps) * kCurveCeiling *
     kMaxHalfSpreadFactor));
} // namespace


Decimal BasePrice(std::string_view text)
{
	const std::optional<Decimal> price = Decimal::TryParse(text);
	return price && *price >= 0 ? *price : Decimal{0};
}


bool IsValidBasePrice(std::string_view text)
{
	const std::optional<Decimal> price = Decimal::TryParse(text);
	return price && *price >= 0 && price->Raw() <= kMaxBasePrice;
}


Decimal MarketPrice(Decimal basePrice, double supply, double demand)
{
	const double factor = std::max(
	    kMinPriceFactor, std::min(
	                         static_cast<double>(kMaxPriceFactor),
	                         std::pow(demand / std::max(supply, 0.001), kPriceElasticity)));

	// Quantity ratios retain the harness's double model. Only the resulting price
	// is quantized to microcredits, nearest with halfway values away from zero.
	const std::optional<Decimal> price = Decimal::TryFromDouble(basePrice.ToDouble() * factor);
	JETTISON_VERIFY(price.has_value());
	return *price;
}
} // namespace Manifest::Core
