#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/host/WorldContent.h>
#include <jettison/net/Client.h>

#include <manifest/query/Query.h>
#include <manifest/remote/Protocol.h>

namespace Manifest::Remote
{
// A server's address and port, as host:port names them.
struct Endpoint
{
	std::string host;
	std::uint16_t port{0};

	bool operator==(const Endpoint &) const = default;
};

// The endpoint host:port names, split at the last colon; none for no host, or a port that is not a
// whole number from 1 to 65535.
std::optional<Endpoint> ParseEndpoint(std::string_view text);

// The client end of Server, for a frontend: connects with a token as it is made, to the server holding
// the key it pins (PinnedKey), and is welcomed as the token's actor, or closed with the reason:
// KeyMismatch for a server that does not hold it. A welcome whose world content differs from the
// content the client holds (Hold) is not taken: the client disconnects, refused with the difference
// (Jettison::Host::ContentDifference). It submits intentions and keeps the newest snapshot; it never
// steps or holds a world. To reconnect, make another.
class Client
{
  public:
	// Throws std::runtime_error when the address does not resolve, and std::invalid_argument for a
	// server key that is not one (Jettison::Net::ClientConfig::serverKey). A test plays a slower
	// network with simulated conditions (Jettison::Net::ClientConfig::simulated).
	Client(
	    std::string address, std::uint16_t port, std::string serverKey, std::string_view token,
	    std::optional<Jettison::Net::SimulatedConditions> simulated = std::nullopt);

	// What arrived, waiting up to wait for the first of it: the replies in order. A snapshot only
	// replaces Latest, and one older than it is dropped by the transport.
	std::vector<Reply> Poll(std::chrono::milliseconds wait = std::chrono::milliseconds{0});

	// The world content this client runs on, given before the welcome arrives: a welcome before it is
	// refused, as one of content the client cannot check.
	void Hold(Jettison::Host::WorldContent content);

	// Set once the server's welcome arrives and its content is the client's: who this is and what it
	// sends next.
	const std::optional<Welcome> &Welcomed() const
	{
		return m_welcome;
	}

	// Why the connection ended, once it has: a refusal at the handshake or a closing after it.
	const std::optional<Jettison::Net::Reason> &Closed() const
	{
		return m_closed;
	}

	// Why the welcome was not taken, its world content not the client's: the connection is then
	// closing, and Closed follows.
	const std::optional<std::string> &Refused() const
	{
		return m_refused;
	}

	const std::optional<Query::Snapshot> &Latest() const
	{
		return m_latest;
	}

	// The Flights that arrived with the last Poll, oldest first, and none of an earlier one's: a Flight
	// older than one given is dropped by the transport.
	std::vector<Flight> TakeFlights()
	{
		return std::exchange(m_flights, {});
	}

	// Sends a request under the next sequence and returns it; none before the welcome or after
	// closing. Its receipt comes back as a Reply; after a refusal the next sequence is the server's,
	// past any request sent since that the server admits.
	std::optional<std::uint64_t> Submit(
	    std::string_view command, std::uint32_t version, std::span<const std::byte> payload);

	// Sends a request again under the sequence it was first sent with, as after a reconnect when its
	// completion never arrived: the ledger answers it as the request it named, never running it twice.
	// False before the welcome, after closing, or when it cannot be sent.
	bool Retry(
	    std::uint64_t sequence, std::string_view command, std::uint32_t version,
	    std::span<const std::byte> payload);

	// The venue whose tenders the snapshots also hold, from one sent after the server hears of it
	// (Query::Snapshot::tendersAt); empty for none; and the burn the trips they hold are quoted at
	// (Query::Snapshot::trips), none for no trips. Sent only when either changes, and not before the
	// welcome or after closing, so a caller names them again at each Poll.
	void Watch(std::string_view venueId, const std::optional<Query::Burn> &trips = {});

	// Sends an admin's account command (D-148), its id the next of the client's count, and returns it;
	// none before the welcome, after closing, or when it cannot be sent. Its answer comes as Accounts.
	std::optional<std::uint64_t> Account(AccountRequest request);

	// The server's last answer to an account command, once one has come.
	const std::optional<AccountReply> &Accounts() const
	{
		return m_accounts;
	}

	// Closes the connection once what is queued is sent, at the next Poll: poll after it, or the
	// server hears the client go only when it times out.
	void Disconnect();

  private:
	// Settles the next sequence on an admission's answer.
	void Answered(const Reply &reply);

	Jettison::Net::Client m_net;
	std::optional<Jettison::Host::WorldContent> m_held;
	std::optional<Welcome> m_welcome;
	std::optional<Jettison::Net::Reason> m_closed;
	std::optional<std::string> m_refused;
	std::optional<Query::Snapshot> m_latest;
	std::vector<Flight> m_flights;

	// The sequences of the requests sent and not yet answered, in the order sent.
	std::vector<std::uint64_t> m_unanswered;

	// As the server last heard it.
	std::string m_watched;
	std::optional<Query::Burn> m_trips;
	std::uint64_t m_accountRequests{0};
	std::optional<AccountReply> m_accounts;
};

// Whether a connection that closed so is dialled again with the same token, after a welcome: the
// server gone quiet or restarting, or the name servers with it. A credential, key, protocol, content or
// message it refused stays refused, and a full server is left for the player to try again, so no
// refusal is dialled in a loop (D-125).
bool Redials(Jettison::Net::Reason reason);

// What a frontend sends over its connections, kept until heard complete or refused: sent again under
// its own sequence on the next connection, whose ledger answers it as the request it named, so it
// never runs twice (docs/server.md, "Retries across reconnects"). The client's model and the console
// keep one.
class Outbox
{
  public:
	// A request kept: its sequence, and whether it went now or waits for a connection.
	struct Sent
	{
		std::uint64_t sequence{};
		bool sent{false};
	};

	// A request sent again on a welcome: its sequence, and whether it had gone before.
	struct Resent
	{
		std::uint64_t sequence{};
		bool again{false};
	};

	// The sequence the next request takes: none before the first welcome, or after Abandon.
	const std::optional<std::uint64_t> &Next() const
	{
		return m_next;
	}

	// The sequences kept, oldest first: one twice while a request refused as a gap (Hear) awaits its
	// refusal.
	std::vector<std::uint64_t> Kept() const;

	// The request kept under the next sequence and sent on the connection, or kept to send once one
	// is welcomed; none, nothing kept, before the first welcome.
	std::optional<Sent> Send(
	    Client &client, std::string_view command, std::uint32_t version,
	    std::span<const std::byte> payload);

	// A reply heard: a request complete or refused is no longer kept. A refusal, which consumes no
	// sequence, makes the next sequence the server's, past the requests sent after it on the connection
	// that the server's next reaches, as it does when another session of the actor's had used the one
	// refused; the rest are refused as a gap, and new requests take their sequences.
	// An admission's answer is the oldest request's sent under its sequence and not yet answered, as
	// the server answers in the order sent. False when a newer request is kept under the reply's
	// sequence, so what a frontend recorded under that sequence is not the request answered.
	bool Hear(const Reply &reply);

	// The connection's welcome taken: the next sequence goes on from what is kept, or from a later one
	// the welcome names, another session of the actor's having sent it, and everything kept is sent
	// again in order. Those that went.
	std::vector<Resent> Welcome(Client &client);

	// Whether the connection, closed, is dialled again: closed after a welcome, and not refused
	// (Redials).
	bool Redials(const Client &client) const;

	// Everything kept dropped, the next sequence with it, as for a connection given up: the sequences
	// dropped.
	std::vector<std::uint64_t> Abandon();

  private:
	struct Request
	{
		std::uint64_t sequence{};
		std::string command;
		std::uint32_t version{};
		std::vector<std::byte> payload;
		bool sent{false};

		// Sent on this connection and its admission not yet answered; and sent before the refusal of
		// one before it was heard, so refused as a gap.
		bool awaiting{false};
		bool gap{false};
	};

	std::vector<Request> m_kept;
	std::optional<std::uint64_t> m_next;
};
} // namespace Manifest::Remote
