#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <variant>

#include "Fuzz.h"

using namespace Manifest::Discord;

// A request's bytes as the endpoint's connection reads them: the head to its blank line parsed and
// screened, from the proxy, then the rest as the body, under the head's own signature and under the
// application's.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *pData, std::size_t size)
{
	static Fuzz::Harness harness;
	const std::string_view request{reinterpret_cast<const char *>(pData), size};
	const std::size_t end = request.find("\r\n\r\n");
	const std::variant<RequestHead, Refusal> parsed = ParseHead(request.substr(0, end));
	const RequestHead *pHead = std::get_if<RequestHead>(&parsed);
	if (pHead == nullptr)
		return 0;
	const std::int64_t now = harness.Next();
	if (const std::optional<Response> refused = harness.Get().Screen(*pHead, Fuzz::kProxy, now))
	{
		harness.Check(*refused);
		return 0;
	}
	const std::string_view body =
	    end == std::string_view::npos ? std::string_view{} : request.substr(end + 4, kMaxBodyBytes);
	harness.Check(
	    harness.Get().Handle(*pHead, body, now, std::chrono::steady_clock::now() + kIssueWithin));
	harness.Check(harness.Get().Handle(
	    harness.Signed(*pHead, body, now), body, now, std::chrono::steady_clock::now() + kIssueWithin));
	return 0;
}
