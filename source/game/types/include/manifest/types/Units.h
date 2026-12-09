#pragma once

#include <cstdint>
#include <limits>

namespace Manifest::Core
{
// The basis points of a whole: a rate, a share or a scale in basis points is a fraction of this.
inline constexpr std::int64_t kWholeBps = 10'000;

// The most a whole-credit balance or bill holds: a sum past it is refused, or held at it.
inline constexpr std::int64_t kMaxCredits = std::numeric_limits<std::int64_t>::max();

inline constexpr double kKilogramsPerTonne = 1000.0;
inline constexpr double kGramsPerKilogram = 1000.0;
inline constexpr double kMetresPerKilometre = 1000.0;
} // namespace Manifest::Core
