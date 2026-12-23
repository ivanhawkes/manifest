#include <manifest/remote/Client.h>

#include <algorithm>
#include <iterator>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <jettison/core/Text.h>
#include <jettison/serialise/Archive.h>

namespace Manifest::Remote
{
namespace
{
using Jettison::Serialise::BinaryArchive;

constexpr Jettison::Serialise::FormatVersion kFormat{kVersion};

// The ports an endpoint may name: 0 is no port to connect to.
constexpr std::uint16_t kLeastPort = 1;

constexpr const char *kNothingHeld =
    "This client was given no world content of its own to check the server's against";


Jettison::Net::ClientConfig Config(
    std::string address, std::uint16_t port, std::string serverKey, std::string_view token,
    std::optional<Jettison::Net::SimulatedConditions> simulated)
{
	RegisterTypes();
	Jettison::Net::ClientConfig config;
	config.address = std::move(address);
	config.port = port;
	config.serverKey = std::move(serverKey);
	config.protocol = {std::string{kProtocol}, kVersion};
	config.limits.maxMessageBytes = kMaxMessageBytes;
	const auto bytes = std::as_bytes(std::span{token});
	config.credential.assign(bytes.begin(), bytes.end());
	config.simulated = simulated;
	return config;
}
} // namespace


std::optional<Endpoint> ParseEndpoint(std::string_view text)
{
	const std::size_t colon = text.rfind(':');
	if (colon == std::string_view::npos || colon == 0)
		return std::nullopt;
	const std::optional<std::uint16_t> port =
	    Jettison::Core::ParseNumber<std::uint16_t>(text.substr(colon + 1));
	if (!port || *port < kLeastPort)
		return std::nullopt;
	return Endpoint{std::string{text.substr(0, colon)}, *port};
}


Client::Client(
    std::string address, std::uint16_t port, std::string serverKey, std::string_view token,
    std::optional<Jettison::Net::SimulatedConditions> simulated)
    : m_net{Config(std::move(address), port, std::move(serverKey), token, simulated)}
{
}


void Client::Hold(Jettison::Host::WorldContent content)
{
	m_held = std::move(content);
}


std::vector<Reply> Client::Poll(std::chrono::milliseconds wait)
{
	using Event = Jettison::Net::ClientEvent;
	std::vector<Reply> replies;
	m_flights.clear();
	for (Event &event : m_net.Poll(wait))
	{
		// Refused, the connection closing: nothing more of the server's is taken.
		if (m_refused && event.type != Event::Type::Closed)
			continue;

		// The server is trusted as far as its own encoding: a body that does not decode throws.
		switch (event.type)
		{
			case Event::Type::Admitted: break;
			case Event::Type::Closed: m_closed = event.reason; break;
			case Event::Type::Snapshot:
				m_latest = BinaryArchive::Read<Query::Snapshot>(event.message.body, kFormat);
				break;
			case Event::Type::Message:
				if (event.message.kind == static_cast<Jettison::Net::MessageKind>(Kind::Welcome))
				{
					auto welcome = BinaryArchive::Read<Welcome>(event.message.body, kFormat);
					m_refused = m_held ? Jettison::Host::ContentDifference(
					                         *m_held, Jettison::Host::DecodeWorldContent(
					                                      std::as_bytes(std::span{welcome.content})))
					                   : std::optional<std::string>{kNothingHeld};
					if (m_refused)
						m_net.Disconnect();
					else
						m_welcome = std::move(welcome);
				}
				else if (event.message.kind == static_cast<Jettison::Net::MessageKind>(Kind::Flight))
					m_flights.push_back(BinaryArchive::Read<Flight>(event.message.body, kFormat));
				else if (event.message.kind == static_cast<Jettison::Net::MessageKind>(Kind::Accounts))
					m_accounts = BinaryArchive::Read<AccountReply>(event.message.body, kFormat);
				else if (event.message.kind == static_cast<Jettison::Net::MessageKind>(Kind::Reply))
				{
					replies.push_back(BinaryArchive::Read<Reply>(event.message.body, kFormat));
					Answered(replies.back());
				}
				break;
		}
	}
	return replies;
}


void Client::Answered(const Reply &reply)
{
	const auto answered = std::ranges::find(m_unanswered, reply.sequence);
	if (!m_welcome || answered == m_unanswered.end())
		return;

	// A refused sequence was not consumed, but a request sent after it under the server's next is
	// admitted, and keeps it.
	std::uint64_t &next = m_welcome->nextSequence;
	if (reply.receipt.status == Command::Receipt::Status::Refused)
	{
		next = reply.nextSequence;
		for (auto later = std::next(answered); later != m_unanswered.end(); ++later)
			if (*later == next)
				++next;
	}
	else
		next = std::max(next, reply.sequence + 1);
	m_unanswered.erase(answered);
}


std::optional<std::uint64_t> Client::Submit(
    std::string_view command, std::uint32_t version, std::span<const std::byte> payload)
{
	if (!m_welcome || !Retry(m_welcome->nextSequence, command, version, payload))
		return std::nullopt;
	return m_welcome->nextSequence++;
}


bool Client::Retry(
    std::uint64_t sequence, std::string_view command, std::uint32_t version,
    std::span<const std::byte> payload)
{
	if (!m_welcome || m_closed)
		return false;
	const auto *pFirst = reinterpret_cast<const std::uint8_t *>(payload.data());
	const Remote::Submit submit{
	    sequence, std::string{command}, version, {pFirst, pFirst + payload.size()}};
	const bool sent = m_net.Send(
	    Jettison::Net::Channel::Reliable, static_cast<Jettison::Net::MessageKind>(Kind::Submit),
	    BinaryArchive::Write(submit, kFormat));
	if (sent)
		m_unanswered.push_back(sequence);
	return sent;
}


void Client::Watch(std::string_view venueId, const std::optional<Query::Burn> &trips)
{
	if (!m_welcome || m_closed || (venueId == m_watched && trips == m_trips))
		return;
	if (m_net.Send(
	        Jettison::Net::Channel::Reliable, static_cast<Jettison::Net::MessageKind>(Kind::Watch),
	        BinaryArchive::Write(Remote::Watch{std::string{venueId}, trips}, kFormat)))
	{
		m_watched = venueId;
		m_trips = trips;
	}
}


std::optional<std::uint64_t> Client::Account(AccountRequest request)
{
	if (!m_welcome || m_closed)
		return std::nullopt;
	request.id = ++m_accountRequests;
	if (!m_net.Send(
	        Jettison::Net::Channel::Reliable, static_cast<Jettison::Net::MessageKind>(Kind::Account),
	        BinaryArchive::Write(request, kFormat)))
		return std::nullopt;
	return request.id;
}


void Client::Disconnect()
{
	m_net.Disconnect();
}


bool Redials(Jettison::Net::Reason reason)
{
	using Jettison::Net::Reason;
	return reason == Reason::Closed || reason == Reason::HandshakeTimeout ||
	       reason == Reason::Shutdown || reason == Reason::Unresolved ||
	       reason == Reason::TooManyAttempts;
}


std::vector<std::uint64_t> Outbox::Kept() const
{
	std::vector<std::uint64_t> sequences;
	sequences.reserve(m_kept.size());
	for (const Request &request : m_kept)
		sequences.push_back(request.sequence);
	return sequences;
}


std::optional<Outbox::Sent> Outbox::Send(
    Client &client, std::string_view command, std::uint32_t version, std::span<const std::byte> payload)
{
	if (!m_next)
		return std::nullopt;
	Request &request = m_kept.emplace_back(
	    Request{(*m_next)++, std::string{command}, version, {payload.begin(), payload.end()}});
	request.sent = client.Retry(request.sequence, command, version, payload);
	request.awaiting = request.sent;
	return Sent{request.sequence, request.sent};
}


bool Outbox::Hear(const Reply &reply)
{
	const auto under = [&](const Request &request) { return request.sequence == reply.sequence; };
	auto heard = std::ranges::find_if(
	    m_kept, [&](const Request &request) { return request.awaiting && under(request); });
	if (heard == m_kept.end())
		heard = std::ranges::find_if(m_kept, under);
	if (heard == m_kept.end())
		return true;
	const bool newest = std::none_of(std::next(heard), m_kept.end(), under);
	if (reply.receipt.status == Command::Receipt::Status::Refused)
	{
		// What was sent after it under the server's next, in turn, is admitted and keeps its sequence;
		// past that it is refused as a gap. Another session of the actor's may have taken a sequence
		// since, and the answers to come then say so.
		m_next = reply.nextSequence;
		for (auto later = std::next(heard); later != m_kept.end(); ++later)
			if (later->awaiting)
			{
				later->gap = later->sequence > *m_next;
				if (later->sequence == *m_next)
					++*m_next;
			}
	}
	else
		m_next = std::max(*m_next, reply.sequence + 1);
	if (reply.receipt.status == Command::Receipt::Status::Queued)
	{
		heard->awaiting = false;
		heard->gap = false;
		return newest;
	}
	m_kept.erase(heard);
	return newest;
}


std::vector<Outbox::Resent> Outbox::Welcome(Client &client)
{
	// A request refused as a gap holds back no sequence: the server refuses it again.
	m_next = client.Welcomed()->nextSequence;
	for (const Request &request : m_kept)
		if (!request.gap)
			m_next = std::max(*m_next, request.sequence + 1);
	std::vector<Resent> resent;
	for (Request &request : m_kept)
	{
		request.awaiting =
		    client.Retry(request.sequence, request.command, request.version, request.payload);
		if (request.awaiting)
		{
			resent.push_back({request.sequence, request.sent});
			request.sent = true;
		}
	}
	return resent;
}


bool Outbox::Redials(const Client &client) const
{
	return client.Closed() && !client.Refused() && m_next && Remote::Redials(*client.Closed());
}


std::vector<std::uint64_t> Outbox::Abandon()
{
	std::vector<std::uint64_t> dropped = Kept();
	m_kept.clear();
	m_next.reset();
	return dropped;
}
} // namespace Manifest::Remote
