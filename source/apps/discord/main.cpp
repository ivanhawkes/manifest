// manifest-discord [--settings <file>] [--tokens <file>]: the Discord endpoint for a dedicated server's
// players (L01, D-151; docs/server.md, "Join from Discord"), behind a reverse proxy that gives Discord
// HTTPS. It answers /join with the member's token, seen by them alone, making their account on their
// first. Each connection is one request, read within its bounds and kConnectionSeconds and answered on
// a thread of its own, at most kMaxConnections at once; past that one is closed unread. The files
// default to Manifest::Host::DefaultDiscordSettings and DefaultTokens. A bad command line exits 2, and
// settings that cannot be read or an address that cannot be bound, 1; it serves until it is stopped.
#include <manifest/discord/Http.h>
#include <manifest/discord/Interactions.h>
#include <manifest/host/Locations.h>

#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <jettison/core/Log.h>

namespace
{
using namespace Manifest::Discord;

constexpr int kMaxConnections = 16;
constexpr int kBacklog = 16;
constexpr std::chrono::seconds kConnectionSeconds{5};
constexpr std::chrono::milliseconds kAcceptRetry{100};

// What is read at a time: no more than the room left for the request.
constexpr std::size_t kChunkBytes = 4'096;

// The blank line that ends a head.
constexpr std::string_view kHeadEnd = "\r\n\r\n";

// An IPv4 client of an IPv6 socket, written as its IPv4 address.
constexpr std::string_view kMappedPrefix = "::ffff:";


void Log(std::string_view line)
{
	std::fputs(std::format("manifest-discord: {}\n", line).c_str(), stderr);
}


// A socket closed when it goes.
class Socket
{
  public:
	explicit Socket(int descriptor) : m_descriptor{descriptor}
	{
	}
	Socket(const Socket &) = delete;
	Socket &operator=(const Socket &) = delete;
	~Socket()
	{
		if (m_descriptor >= 0)
			::close(m_descriptor);
	}
	int Get() const
	{
		return m_descriptor;
	}

  private:
	int m_descriptor;
};


std::runtime_error SystemError(std::string_view what)
{
	return std::runtime_error{std::format("{}: {}", what, std::strerror(errno))};
}


// Listens on the settings' address and port, and says on which.
int Listen(const Settings &settings)
{
	sockaddr_storage address{};
	socklen_t length = 0;
	auto *pIpv4 = reinterpret_cast<sockaddr_in *>(&address);
	auto *pIpv6 = reinterpret_cast<sockaddr_in6 *>(&address);
	if (inet_pton(AF_INET, settings.address.c_str(), &pIpv4->sin_addr) == 1)
	{
		pIpv4->sin_family = AF_INET;
		pIpv4->sin_port = htons(settings.port);
		length = sizeof(sockaddr_in);
	}
	else if (inet_pton(AF_INET6, settings.address.c_str(), &pIpv6->sin6_addr) == 1)
	{
		pIpv6->sin6_family = AF_INET6;
		pIpv6->sin6_port = htons(settings.port);
		length = sizeof(sockaddr_in6);
	}
	else
		throw std::runtime_error{std::format("{} is not an address", settings.address)};

	const int descriptor = ::socket(address.ss_family, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (descriptor < 0)
		throw SystemError("no socket");
	const int on = 1;
	if (::setsockopt(descriptor, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on)) != 0 ||
	    ::bind(descriptor, reinterpret_cast<sockaddr *>(&address), length) != 0 ||
	    ::listen(descriptor, kBacklog) != 0 ||
	    ::getsockname(descriptor, reinterpret_cast<sockaddr *>(&address), &length) != 0)
	{
		const std::runtime_error error = SystemError(
		    std::format("{} port {} cannot be listened on", settings.address, settings.port));
		::close(descriptor);
		throw error;
	}
	const std::uint16_t port = ntohs(address.ss_family == AF_INET ? pIpv4->sin_port : pIpv6->sin6_port);
	Log(std::format("listening on {} port {}", settings.address, port));
	return descriptor;
}


std::string PeerOf(const sockaddr_storage &address)
{
	std::array<char, INET6_ADDRSTRLEN> text{};
	const void *pBytes =
	    address.ss_family == AF_INET
	        ? static_cast<const void *>(&reinterpret_cast<const sockaddr_in &>(address).sin_addr)
	        : static_cast<const void *>(&reinterpret_cast<const sockaddr_in6 &>(address).sin6_addr);
	if (inet_ntop(address.ss_family, pBytes, text.data(), text.size()) == nullptr)
		return {};
	std::string peer{text.data()};
	if (peer.starts_with(kMappedPrefix) && peer.find('.') != std::string::npos)
		peer.erase(0, kMappedPrefix.size());
	return peer;
}


// Reads into the text until it holds at least the bytes wanted, never past the most given, by the
// deadline: false when the client closes, fails or runs out of time first.
bool ReadTo(
    int descriptor, std::string &text, std::size_t wanted, std::size_t most,
    std::chrono::steady_clock::time_point deadline)
{
	std::array<char, kChunkBytes> chunk{};
	while (text.size() < wanted && text.size() < most)
	{
		const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
		    deadline - std::chrono::steady_clock::now());
		if (left.count() <= 0)
			return false;
		pollfd ready{.fd = descriptor, .events = POLLIN, .revents = 0};
		if (::poll(&ready, 1, static_cast<int>(left.count())) <= 0)
			return false;
		const std::size_t room = std::min(chunk.size(), most - text.size());
		const ssize_t read = ::recv(descriptor, chunk.data(), room, 0);
		if (read <= 0)
			return false;
		text.append(chunk.data(), static_cast<std::size_t>(read));
	}
	return text.size() >= wanted;
}


void Send(int descriptor, const Response &response)
{
	const std::string bytes = FormatResponse(response);
	std::string_view left{bytes};
	while (!left.empty())
	{
		const ssize_t sent = ::send(descriptor, left.data(), left.size(), MSG_NOSIGNAL);
		if (sent <= 0)
			return;
		left.remove_prefix(static_cast<std::size_t>(sent));
	}
}


void Answer(int descriptor, const std::string &peer, Endpoint &endpoint)
{
	const auto deadline = std::chrono::steady_clock::now() + kConnectionSeconds;
	const auto now = []
	{
		return std::chrono::duration_cast<std::chrono::seconds>(
		           std::chrono::system_clock::now().time_since_epoch())
		    .count();
	};

	// The head, read a chunk at a time until its blank line, and never past its bound and a body's.
	std::string text;
	std::size_t end = std::string::npos;
	const std::size_t most = kMaxHeadBytes + kHeadEnd.size() + kMaxBodyBytes;
	while ((end = text.find(kHeadEnd)) == std::string::npos)
	{
		if (text.size() > kMaxHeadBytes + kHeadEnd.size())
			return Send(descriptor, {kHeadersTooLarge});
		if (!ReadTo(descriptor, text, text.size() + 1, most, deadline))
			return Send(descriptor, {kRequestTimeout});
	}
	const std::variant<RequestHead, Refusal> parsed = ParseHead(std::string_view{text}.substr(0, end));
	if (const auto *pRefusal = std::get_if<Refusal>(&parsed))
		return Send(descriptor, {pRefusal->status});
	const auto &head = std::get<RequestHead>(parsed);
	if (std::optional<Response> refused = endpoint.Screen(head, peer, now()))
		return Send(descriptor, *refused);

	// The body, of its stated length and no more.
	std::string body = text.substr(end + kHeadEnd.size());
	if (body.size() > head.contentLength)
		return Send(descriptor, {kBadRequest});
	if (!ReadTo(descriptor, body, head.contentLength, head.contentLength, deadline))
		return Send(descriptor, {kRequestTimeout});
	Send(descriptor, endpoint.Handle(head, body, now()));
}


int Usage()
{
	std::fputs("usage: manifest-discord [--settings <file>] [--tokens <file>]\n", stderr);
	return Jettison::Core::kUsageExitCode;
}
} // namespace


int main(int argc, char **argv)
{
	const std::vector<std::string_view> arguments(argv + 1, argv + argc);
	std::optional<std::filesystem::path> settingsPath;
	std::optional<std::filesystem::path> tokensPath;
	if (arguments.size() % 2 != 0)
		return Usage();
	for (std::size_t index = 0; index < arguments.size(); index += 2)
	{
		if (arguments[index] == "--settings" && !settingsPath)
			settingsPath = arguments[index + 1];
		else if (arguments[index] == "--tokens" && !tokensPath)
			tokensPath = arguments[index + 1];
		else
			return Usage();
	}

	std::optional<Endpoint> endpoint;
	std::optional<Socket> listener;
	try
	{
		const Settings settings =
		    ReadSettings(settingsPath ? *settingsPath : Manifest::Host::DefaultDiscordSettings());
		endpoint.emplace(settings, tokensPath ? *tokensPath : Manifest::Host::DefaultTokens(), Log);
		listener.emplace(Listen(settings));
	}
	catch (const std::exception &error)
	{
		Log(error.what());
		return 1;
	}

	std::atomic<int> connections{0};
	while (true)
	{
		sockaddr_storage address{};
		socklen_t length = sizeof(address);
		const int descriptor =
		    ::accept4(listener->Get(), reinterpret_cast<sockaddr *>(&address), &length, SOCK_CLOEXEC);
		if (descriptor < 0)
		{
			// Out of descriptors, say: wait rather than spin.
			if (errno != EINTR && errno != ECONNABORTED)
				std::this_thread::sleep_for(kAcceptRetry);
			continue;
		}
		if (connections.load() >= kMaxConnections)
		{
			::close(descriptor);
			continue;
		}
		++connections;
		std::thread{[descriptor, peer = PeerOf(address), &endpoint, &connections]
		            {
			            {
				            const Socket socket{descriptor};
				            Answer(socket.Get(), peer, *endpoint);
			            }
			            --connections;
		            }}
		    .detach();
	}
}
