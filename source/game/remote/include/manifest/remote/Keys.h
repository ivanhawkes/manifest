#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Manifest::Remote
{
// The server's secret key (Jettison::Net::ServerKey), as manifest-token key writes it: the key's hex on
// one line. Throws std::runtime_error naming the file when it cannot be read or holds no secret key.
std::string ReadServerKey(const std::filesystem::path &path);

// Writes the secret key durably, the file its owner's alone (0600) from the moment it is made
// (Jettison::Core::WriteFileDurably). Throws std::runtime_error naming the file when it cannot.
void WriteServerKey(const std::filesystem::path &path, std::string_view secretKey);

// A server a client connects to, and the public half of its key, which the client pins. In a player's
// own list, the graphical client keeps the name the player gave it and their token for it beside it
// (D-128); a list a build ships, or one written by hand, has neither.
struct PinnedServer
{
	// host:port, as the console's connect takes it.
	std::string endpoint;
	std::string key;
	std::string name;
	std::string token;
};

// The servers a client knows (Manifest::Host::DefaultServers): a YAML file a build ships, or its
// player keeps.
struct ServerList
{
	std::vector<PinnedServer> servers;
};

// Throws std::runtime_error naming the file when it cannot be read or is not a server list.
ServerList ReadServers(const std::filesystem::path &path);

// The dedicated server's settings file (Manifest::Host::DefaultServerSettings), what an operator sets
// without a rebuild; a setting the file leaves out keeps its default here. The defaults are a public
// host's (L01): a guild's 60 players, two frontends each, and a few over; places enough for players
// joining while someone tries the door; and one person's bounds, a household's few players and their
// frontends, and a few mistyped tokens a minute.
struct ServerSettings
{
	// Dotted IPv4, or empty for every interface.
	std::string address{"127.0.0.1"};

	// 0 takes an ephemeral one, which the serving line names.
	std::uint16_t port{0};
	std::size_t sessions{128};

	// Connections not yet admitted, each for up to Jettison's two seconds of handshake.
	std::size_t waiting{64};

	// 0 is no bound in either, as for a load of bots on one machine.
	std::size_t connectionsPerAddress{10};
	std::size_t failedAttemptsPerMinute{4};

	// The generated regions a new world is launched with (Company::LaunchRegions, L42); a world already
	// made keeps its own.
	std::uint32_t launchRegions{0};
};

// Throws std::runtime_error naming the file when it cannot be read or is not a settings file.
ServerSettings ReadServerSettings(const std::filesystem::path &path);

// Writes the list durably, the file its owner's alone (0600) from the moment it is made, since it may
// hold tokens (Jettison::Core::WriteFileDurably). Throws std::runtime_error naming the file when it
// cannot.
void WriteServers(const std::filesystem::path &path, const ServerList &list);

// The key pinned for the endpoint, matched as written; none for one the list does not name.
std::optional<std::string> PinnedKey(const ServerList &list, std::string_view endpoint);
} // namespace Manifest::Remote
