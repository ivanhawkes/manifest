#include <manifest/discord/Http.h>

#include <algorithm>
#include <cerrno>
#include <format>
#include <regex>
#include <utility>

#include <sys/socket.h>

#include <jettison/core/Descriptor.h>
#include <jettison/core/Text.h>

namespace Manifest::Discord
{
namespace
{
using Match = std::match_results<std::string_view::const_iterator>;

// A method, a target and the version: within this, so that the pattern never runs on more.
constexpr std::size_t kMaxRequestLineBytes = 300;


bool Matches(std::string_view text, const std::regex &pattern)
{
	return std::regex_match(text.begin(), text.end(), pattern);
}


std::string_view Reason(int status)
{
	switch (status)
	{
		case kOk: return "OK";
		case kBadRequest: return "Bad Request";
		case kUnauthorized: return "Unauthorized";
		case kNotFound: return "Not Found";
		case kMethodNotAllowed: return "Method Not Allowed";
		case kRequestTimeout: return "Request Timeout";
		case kLengthRequired: return "Length Required";
		case kContentTooLarge: return "Content Too Large";
		case kTooManyRequests: return "Too Many Requests";
		case kHeadersTooLarge: return "Request Header Fields Too Large";
		case kServiceUnavailable: return "Service Unavailable";
		default: return "Internal Server Error";
	}
}
} // namespace


bool IsPrintableAscii(std::string_view text)
{
	return std::ranges::all_of(text, [](char c) { return c >= ' ' && c <= '~'; });
}


std::variant<RequestHead, Refusal> ParseHead(std::string_view head)
{
	static const std::regex requestLine{R"(([A-Z]{1,16}) (/[!-~]{0,255}) HTTP/1\.[01])"};
	static const std::regex headerName{R"([A-Za-z0-9-]{1,64})"};
	static const std::regex digits{R"([0-9]{1,6})"};
	if (head.size() > kMaxHeadBytes)
		return Refusal{kHeadersTooLarge};

	std::size_t end = head.find("\r\n");
	const std::string_view first = head.substr(0, end);
	Match match;
	if (first.size() > kMaxRequestLineBytes ||
	    !std::regex_match(first.begin(), first.end(), match, requestLine))
		return Refusal{kBadRequest};
	RequestHead request{.method = match[1].str(), .target = match[2].str()};
	if (request.method != "POST")
		return Refusal{kMethodNotAllowed};

	bool length = false;
	bool signature = false;
	bool timestamp = false;
	bool forwarded = false;
	std::size_t headers = 0;
	std::string_view rest = end == std::string_view::npos ? std::string_view{} : head.substr(end + 2);
	while (!rest.empty())
	{
		end = rest.find("\r\n");
		const std::string_view line = rest.substr(0, end);
		rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 2);
		if (++headers > kMaxHeaders || line.size() > kMaxHeaderLineBytes)
			return Refusal{kHeadersTooLarge};
		const std::size_t colon = line.find(':');
		if (colon == std::string_view::npos)
			return Refusal{kBadRequest};
		const std::string_view name = line.substr(0, colon);
		const std::string_view value = Jettison::Core::Trim(line.substr(colon + 1));
		if (!Matches(name, headerName) || !IsPrintableAscii(value))
			return Refusal{kBadRequest};

		const std::string lowered = Jettison::Core::ToLowerAscii(name);
		if (lowered == "content-length")
		{
			if (std::exchange(length, true) || !Matches(value, digits))
				return Refusal{kBadRequest};
			request.contentLength =
			    Jettison::Core::ParseNumber<decltype(request.contentLength)>(value).value_or(0);
			if (request.contentLength > kMaxBodyBytes)
				return Refusal{kContentTooLarge};
		}
		// A body is taken only of a stated length.
		else if (lowered == "transfer-encoding")
			return Refusal{kBadRequest};
		else if (lowered == "x-signature-ed25519")
		{
			if (std::exchange(signature, true))
				return Refusal{kBadRequest};
			request.signature = value;
		}
		else if (lowered == "x-signature-timestamp")
		{
			if (std::exchange(timestamp, true))
				return Refusal{kBadRequest};
			request.timestamp = value;
		}
		else if (lowered == "x-forwarded-for")
		{
			if (std::exchange(forwarded, true))
				return Refusal{kBadRequest};
			request.forwardedFor = value;
		}
	}
	if (!length)
		return Refusal{kLengthRequired};
	return request;
}


std::string FormatResponse(const Response &response)
{
	return std::format(
	    "HTTP/1.1 {} {}\r\nContent-Type: application/json\r\nContent-Length: {}\r\n"
	    "Connection: close\r\n\r\n{}",
	    response.status, Reason(response.status), response.body.size(), response.body);
}


void SendResponse(
    int descriptor, const Response &response, const std::function<void(std::string_view)> &log)
{
	const std::string bytes = FormatResponse(response);
	std::string_view left{bytes};
	while (!left.empty())
	{
		const ssize_t sent = ::send(descriptor, left.data(), left.size(), MSG_NOSIGNAL);
		if (sent < 0 && errno == EINTR)
			continue;
		if (sent < 0)
			return log(
			    std::format(
			        "a reply of status {} was not sent: {}", response.status,
			        Jettison::Core::ErrnoText()));
		left.remove_prefix(static_cast<std::size_t>(sent));
	}
}
} // namespace Manifest::Discord
