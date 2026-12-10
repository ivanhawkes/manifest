#pragma once

#include <doctest/doctest.h>

#include <atomic>
#include <cmath>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>

#include <jettison/test/Checks.h>
#include <jettison/test/Scratch.h>

namespace Manifest::Test
{
template <typename T> double Number(const T &value)
{
	if constexpr (requires { value.ToDouble(); })
	{
		return value.ToDouble();
	}
	else
	{
		return static_cast<double>(value);
	}
}


// A name for a scratch directory of the kind's that no other in the run has, for the cases that hold
// several at once (Jettison::Test::Scratch's names must differ).
inline std::string ScratchName(std::string_view kind)
{
	static std::atomic<unsigned> count{0};
	return std::format("manifest-{}-{}", kind, count++);
}


// A file of the contents given, in a scratch directory of its own.
class TempFile
{
  public:
	explicit TempFile(std::string_view contents, std::string_view suffix = ".yaml")
	    : m_scratch{ScratchName("file")}, m_path{m_scratch.Put(std::format("file{}", suffix), contents)}
	{
	}

	std::string Path() const
	{
		return m_path.string();
	}

  private:
	Jettison::Test::Scratch m_scratch;
	std::filesystem::path m_path;
};
} // namespace Manifest::Test

// Keep the existing suites' absolute tolerances and substring diagnostics.
#define MANIFEST_CHECK_NEAR(actual, expected, tolerance)                                               \
	CHECK(                                                                                             \
	    std::abs(Manifest::Test::Number(actual) - Manifest::Test::Number(expected)) <=                 \
	    Manifest::Test::Number(tolerance))
#define MANIFEST_CHECK_CONTAINS(haystack, needle) CHECK(Jettison::Test::Contains(haystack, needle))
