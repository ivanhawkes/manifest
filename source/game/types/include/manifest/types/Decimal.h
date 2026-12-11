#pragma once

#include <compare>
#include <concepts>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace Manifest::Core
{
// A price in millionths of a credit per authored item unit. Quantities, physics and effect
// stats retain floating-point representations; conversions at that boundary are explicit.
class Decimal
{
  public:
	static constexpr std::int64_t kScale = 1'000'000;

	constexpr Decimal() = default;

	template <std::integral T> constexpr Decimal(T whole)
	{
		const __int128_t raw = static_cast<__int128_t>(whole) * kScale;
		Require(Fits(raw));
		m_raw = static_cast<std::int64_t>(raw);
	}

	static constexpr Decimal FromRaw(std::int64_t raw)
	{
		Decimal result;
		result.m_raw = raw;
		return result;
	}

	static constexpr Decimal Max()
	{
		return FromRaw(std::numeric_limits<std::int64_t>::max());
	}

	static constexpr Decimal Min()
	{
		return FromRaw(std::numeric_limits<std::int64_t>::min());
	}

	constexpr std::int64_t Raw() const
	{
		return m_raw;
	}

	double ToDouble() const
	{
		return static_cast<double>(m_raw) / static_cast<double>(kScale);
	}

	std::string ToString() const;

	// Computed prices cross from the model's double coefficients exactly once. Rejects
	// nonfinite/out-of-range values and rounds to the nearest microcredit, ties away from zero.
	static std::optional<Decimal> TryFromDouble(double value);

	// Exact decimal text only. Excess trailing zeros are harmless; excess nonzero precision
	// and exponents are refused rather than silently changing authored balance.
	static constexpr std::optional<Decimal> TryParse(std::string_view text)
	{
		if (text.empty())
			return std::nullopt;
		bool negative = false;
		std::size_t index = 0;
		if (text[index] == '-' || text[index] == '+')
		{
			negative = text[index] == '-';
			++index;
		}
		__int128_t raw = 0;
		std::int64_t place = kScale;
		bool fraction = false;
		bool digits = false;
		for (; index < text.size(); ++index)
		{
			const char character = text[index];
			if (character == '.' && !fraction)
			{
				fraction = true;
				continue;
			}
			if (character < '0' || character > '9')
				return std::nullopt;
			digits = true;
			const int digit = character - '0';
			if (!fraction)
			{
				raw = raw * 10 + static_cast<__int128_t>(digit) * kScale;
			}
			else
			{
				place /= 10;
				if (place == 0 && digit != 0)
					return std::nullopt;
				raw += static_cast<__int128_t>(digit) * place;
			}
			if (raw >
			    static_cast<__int128_t>(std::numeric_limits<std::int64_t>::max()) + (negative ? 1 : 0))
				return std::nullopt;
		}
		if (!digits)
			return std::nullopt;
		return FromRaw(static_cast<std::int64_t>(negative ? -raw : raw));
	}

	constexpr auto operator<=>(const Decimal &) const = default;

  private:
	static constexpr bool Fits(__int128_t raw)
	{
		return raw >= std::numeric_limits<std::int64_t>::min() &&
		       raw <= std::numeric_limits<std::int64_t>::max();
	}

	static constexpr void Require(bool condition)
	{
		if (!condition)
			InvalidArithmetic();
	}

	[[noreturn]] static void InvalidArithmetic();
	std::int64_t m_raw{0};
};
} // namespace Manifest::Core
