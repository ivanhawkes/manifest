#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include <jettison/vfs/Pack.h>

#include <manifest/discord/Http.h>
#include <manifest/remote/Tokens.h>

namespace YAML
{
class Node;
} // namespace YAML

namespace Manifest::Discord
{
// Discord's /join for a dedicated server's players (L01, D-151; docs/server.md, "Join from Discord"):
// Discord posts each use of the command, signed with the application's key, and the answer, seen by the
// member alone, is their token. Nothing secret is kept here: the application's public key checks each
// request, and a token is never logged.

// The endpoint's settings file, version 1: a setting it leaves out keeps its default, and each is
// checked against its form (CheckSettings) before the endpoint starts.
struct Settings
{
	// A numeric IPv4 or IPv6 address, and a port, 0 for an ephemeral one, which the listening line
	// names.
	std::string address{"127.0.0.1"};
	std::uint16_t port{47721};

	// The target the reverse proxy forwards the interactions to.
	std::string path{"/interactions"};

	// The application's Ed25519 public key, from Discord's developer portal, as 64 hex characters.
	std::string publicKey{};

	// The Discord server whose members may join, and the role a member needs: Discord IDs.
	std::string guild{};
	std::string role{};

	// The reverse proxy's address, whose X-Forwarded-For names the client a request is counted for;
	// empty when nothing proxies, and every request is counted for the address it came from.
	std::string proxy{};

	// Added to the reply that hands a token over, such as the server's address and key: printable ASCII
	// and newlines, at most kMaxWelcomeBytes.
	std::string welcome{};
};

inline constexpr std::size_t kMaxWelcomeBytes = 1'000;

// How long after a request came its token may still be issued: Discord gives the reply up three seconds
// after it posts, and the member's old token is gone by then, so the rest is for the file's write and
// the reply.
inline constexpr std::chrono::milliseconds kIssueWithin{2'000};

// A reply that its member alone sees, its content as it is, UTF-8 and all, a JSON string.
Response Reply(std::string_view content);

// Throws std::invalid_argument naming the first setting not of its form.
void CheckSettings(const Settings &settings);

// Throws std::runtime_error naming the file when it cannot be read, is not a settings file or holds a
// setting not of its form.
Settings ReadSettings(const std::filesystem::path &path);

// At most a number of events by key in each window of seconds, the window starting with a key's first
// event. It tracks a bounded number of keys, forgetting those whose window has passed when it is full;
// a new key while every window is current is refused, so a flood of keys cannot grow it.
class RateLimit
{
  public:
	RateLimit(std::size_t most, std::int64_t windowSeconds, std::size_t keys);

	// Counts the event and says whether it is allowed.
	bool Allow(const std::string &key, std::int64_t now);

  private:
	struct Window
	{
		std::int64_t start{0};
		std::size_t count{0};
	};

	std::size_t m_most;
	std::int64_t m_windowSeconds;
	std::size_t m_keys;
	std::unordered_map<std::string, Window> m_windows;
};

// The account a Discord member joins as, and their new token: the account linked to their Discord ID,
// its token replaced, or a new player's account named their username, of the email, and linked. Refused
// with std::invalid_argument, its message the member's to read, for a Discord ID banned; a linked
// account that is not a player's, since only the server's operator changes those, or is locked out; a
// username another account has or had; a first join without an email; and an email the accounts
// refuse, banned or another's, alike, so the reply tells no one whose email is whose.
std::string Join(
    Remote::TokenFile &file, const std::string &user, const std::string &username,
    const std::optional<std::string> &email);

// The endpoint: what the server's connection loop asks of each request, from any of its threads.
class Endpoint
{
  public:
	// A refused request gets one line of the log; a token is never in it. Throws std::invalid_argument
	// for settings not of their form, and std::runtime_error when libsodium cannot start.
	Endpoint(
	    Settings settings, std::filesystem::path tokens, std::function<void(std::string_view)> log);

	// Before the body is read: a target that is not the settings' path (404), a client past its
	// requests a minute (429) or a proxy's X-Forwarded-For whose last entry is not an address (400).
	// None to read the body.
	std::optional<Response> Screen(const RequestHead &head, std::string_view peer, std::int64_t now);

	// The request's answer: 401 unless its signature, of its timestamp and body, is the application's,
	// the timestamp within kSignatureAgeSeconds of now and the same request not answered before; only
	// then is the body parsed. A PING is answered PONG and /join as Join does, in a reply its member
	// alone sees; another interaction is 400. A token is issued by the time given or not at all, the
	// account as it was.
	Response Handle(
	    const RequestHead &head, std::string_view body, std::int64_t now,
	    std::chrono::steady_clock::time_point issueBy);

	static constexpr std::int64_t kSignatureAgeSeconds = 300;

  private:
	bool Verify(const RequestHead &head, std::string_view body, std::int64_t now);
	Response Answer(
	    const YAML::Node &interaction, std::int64_t now, std::chrono::steady_clock::time_point issueBy);

	Settings m_settings;
	std::filesystem::path m_tokens;
	std::function<void(std::string_view)> m_log;
	Jettison::Vfs::PackKey m_publicKey{};

	// Guards the limits and the requests answered.
	std::mutex m_mutex;
	RateLimit m_requests;
	RateLimit m_joins;
	std::unordered_map<std::string, std::int64_t> m_answered;
};
} // namespace Manifest::Discord
