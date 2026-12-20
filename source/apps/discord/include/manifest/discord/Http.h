#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <variant>

#include <jettison/core/Bytes.h>

namespace Manifest::Discord
{
// What is read of a request before its signature is checked (L01, D-151), each bound refusing it: the
// head whole, each of its lines, their number and the body. A slash command's interaction is a few
// kilobytes.
inline constexpr std::size_t kMaxHeadBytes = 8'192;
inline constexpr std::size_t kMaxHeaderLineBytes = Jettison::Core::kKibibyte;
inline constexpr std::size_t kMaxHeaders = 64;
inline constexpr std::size_t kMaxBodyBytes = 32'768;

// The HTTP statuses the endpoint answers with.
inline constexpr int kOk = 200;
inline constexpr int kBadRequest = 400;
inline constexpr int kUnauthorized = 401;
inline constexpr int kNotFound = 404;
inline constexpr int kMethodNotAllowed = 405;
inline constexpr int kRequestTimeout = 408;
inline constexpr int kLengthRequired = 411;
inline constexpr int kContentTooLarge = 413;
inline constexpr int kTooManyRequests = 429;
inline constexpr int kHeadersTooLarge = 431;
inline constexpr int kServiceUnavailable = 503;

// A request's head as the endpoint reads it: its method and target, the two headers Discord signs
// with and the one a reverse proxy names the client in, each as sent, and its body's length.
struct RequestHead
{
	std::string method;
	std::string target;
	std::string signature{};
	std::string timestamp{};
	std::string forwardedFor{};
	std::size_t contentLength{0};
};

// A request refused before its body is read, by the status it is answered with.
struct Refusal
{
	int status{kBadRequest};
};

// The head, everything before the blank line that ends it. Refused unless it is printable ASCII alone,
// within the bounds above, a POST (405 for another method), with a Content-Length (411 without one,
// 413 past the body's bound) and no Transfer-Encoding, and each header it reads given once: a request
// line of a method, a target and HTTP/1.0 or 1.1, and headers whose names are letters, digits and
// hyphens.
std::variant<RequestHead, Refusal> ParseHead(std::string_view head);

// Whether the text is printable ASCII alone, as every value the endpoint takes must be.
bool IsPrintableAscii(std::string_view text);

// A response: its status, and a JSON body or none.
struct Response
{
	int status{kOk};
	std::string body{};
};

// The response as HTTP/1.1 sends it, the connection closed after it.
std::string FormatResponse(const Response &response);

// Writes the response to the socket whole. One that cannot be written, its client gone, say, gets a
// line of the log, with its status and why and never its body, which may hold a token.
void SendResponse(
    int descriptor, const Response &response, const std::function<void(std::string_view)> &log);
} // namespace Manifest::Discord
