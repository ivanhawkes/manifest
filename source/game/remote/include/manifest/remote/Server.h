#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <jettison/host/Session.h>
#include <jettison/net/Server.h>

#include <manifest/remote/Keys.h>
#include <manifest/remote/Protocol.h>
#include <manifest/remote/Tokens.h>

namespace Manifest::Remote
{
// The administrator as whom the server sends its own commands.
inline constexpr std::string_view kServerActor = "Server";

// Serves a started session's world (Host::Start) to remote clients: each admitted by a token from
// the token file, as the actor it names, never an NPC's principal (D-097), its requests admitted
// through the world's one admission path and its snapshot filtered to what that actor may see.
// Sealed to keys made with the server's secret key, which each client pins the public half of (D-081),
// so it may be hosted on an open network. Single-threaded, as Jettison::Net is: the caller polls
// between steps and steps the world itself, which steps the same with no session. An actor may hold
// three sessions at once, each sent its own replies and the actor's snapshot; a fourth is refused as
// ServerFull. One of an actor's sessions steers its ship (D-082): the one that last took the helm, or
// the first to fly while none has, admits Fly, Undock and leaving the helm, which the others are
// refused NotAuthorised, and every session of an actor at a helm is sent a Flight about twenty times a
// second. Each welcome carries the session's world content (Jettison::Host::DescribeWorldContent), read
// once as the server is made, for the client to check against its own, and the scenario. Destroying it
// tells every client Shutdown.
class Server
{
  public:
	// Throws std::runtime_error when the token file or the key file (ReadServerKey) cannot be read, or
	// the address bound.
	Server(
	    Jettison::Host::Session &session, std::filesystem::path tokens,
	    const std::filesystem::path &key, const ServerSettings &settings = {});

	std::uint16_t Port() const;

	// The public half of the server's key, for its operator to give the clients to pin.
	const std::string &PublicKey() const
	{
		return m_publicKey;
	}

	// Admits connections and requests, waiting up to wait for the first: every request gets its
	// receipt. Reads the token file again when it has changed and closes, as Revoked, every session
	// whose token is gone from it, and as LockedOut every one whose account is locked.
	void Poll(std::chrono::milliseconds wait);

	// After a step: the completed requests' replies, each Flight due and each session's snapshot.
	void Publish();

	// For a clean stop, after the last Publish: closes every session as Shutdown once what it was sent
	// has arrived, and any admitted after it at once. Poll on while Stopping holds, to a deadline, for
	// the clients to have their last replies: destroying the server closes at once, dropping them.
	void Stop();

	bool Stopping() const;

	// The sessions admitted, for the server's status line.
	std::size_t SessionCount() const
	{
		return m_net.Sessions().size();
	}

	// What every connection has sent and received since the server started, sealed, for the status
	// line (Jettison::Net::Server::TotalTraffic).
	Jettison::Net::Traffic Traffic() const
	{
		return m_net.TotalTraffic();
	}

  private:
	// A request queued for a session: its sequence, its global order and whether it steers its actor's
	// ship or takes the helm.
	struct Pending
	{
		std::uint64_t sequence{0};
		std::uint64_t order{0};
		bool steers{false};
	};

	struct Session
	{
		Credential credential;

		// Queued here and not yet reported completed, oldest first.
		std::vector<Pending> pending;

		// The venue its last Watch named, and the burn of its trips with them as last quoted.
		std::string watched;
		std::optional<Query::Burn> burn;
		Query::TripQuotes trips;

		// Whether it is the session that steers its actor's ship, and when its next Flight is due.
		bool steering{false};
		std::chrono::steady_clock::time_point flightDue{};
	};

	using Sessions = std::map<Jettison::Net::SessionId, Session>;

	// Whether another session of the actor steers its ship: the one whose steering request last
	// succeeded or, with the requests yet to run counted, the one that sent the last of those.
	bool SteeredElsewhere(Jettison::Net::SessionId id, const Credential &actor, bool counted) const;

	// Closes a session that could not be sent what it is owed, so its client dials again and asks the
	// ledger. Returns the next.
	Sessions::iterator Drop(Sessions::iterator session);

	// Records the session's actor only when it admits it (Jettison::Net::Verifier).
	std::optional<Jettison::Net::Reason> Verify(
	    Jettison::Net::SessionId id, std::span<const std::byte> credential);

	void Admit(Jettison::Net::SessionId id, Session &session);

	void ReloadTokens();

	// Runs an admin's account command on the token file and answers it (AccountRequest, D-148). The
	// sessions it closes and the companies it retires follow at the next Poll's ReloadTokens.
	// False when the answer could not be sent.
	bool Account(Jettison::Net::SessionId id, const Session &session, const AccountRequest &request);

	// Hands to the AI the company of each player the token file says was deleted and the world has not
	// retired yet: Policy::Retire, admitted as the administrator kServerActor (D-148). Runs at each
	// Poll while one is unfinished, so one refused for a full queue is sent again once it drains.
	void RetireDeleted();

	Jettison::Host::Session &m_hosted;

	// Its world content's bytes, as each welcome sends them.
	std::vector<std::uint8_t> m_content;
	std::filesystem::path m_tokensPath;
	std::filesystem::file_time_type m_tokensWritten;
	TokenFile m_tokens;
	Sessions m_sessions;
	bool m_stopped{false};

	// The retirements admitted since the file was read, by principal, with their sequences, and whether
	// a retired player is still one in the world.
	std::map<std::string, std::uint64_t> m_retiring;
	bool m_retirementsDue{true};

	// How many principals the world had as that was last looked at: one founded since may be of a
	// player deleted meanwhile.
	std::size_t m_principals{0};

	// When views were last published, which how many the next publish makes is reckoned from.
	std::chrono::steady_clock::time_point m_published{std::chrono::steady_clock::now()};

	// Before m_net, whose configuration sets it from the secret.
	std::string m_publicKey;
	Jettison::Net::Server m_net;
};
} // namespace Manifest::Remote
