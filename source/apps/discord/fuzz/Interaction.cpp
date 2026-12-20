#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "Fuzz.h"

using namespace Manifest::Discord;

// An interaction's body, signed as Discord signs one: what the endpoint parses once the signature is
// the application's.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *pData, std::size_t size)
{
	static Fuzz::Harness harness;
	if (size > kMaxBodyBytes)
		return 0;
	const std::string_view body{reinterpret_cast<const char *>(pData), size};
	const std::int64_t now = harness.Next();
	const RequestHead head{.method = "POST", .target = "/interactions"};
	harness.Check(harness.Get().Handle(
	    harness.Signed(head, body, now), body, now, std::chrono::steady_clock::now() + kIssueWithin));
	return 0;
}
