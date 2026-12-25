#include <manifest/remote/Server.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

#include <glm/geometric.hpp>

#include <jettison/core/Assert.h>
#include <jettison/core/Bytes.h>
#include <jettison/core/Log.h>
#include <jettison/dock/Docks.h>
#include <jettison/host/WorldContent.h>
#include <jettison/net/Key.h>
#include <jettison/physics/Components.h>
#include <jettison/physics/Flight.h>
#include <jettison/physics/Parts.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/Controller.h>

#include <manifest/host/Start.h>
#include <manifest/policy/Policy.h>
#include <manifest/query/Query.h>
#include <manifest/remote/Keys.h>
#include <manifest/remote/Protocol.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/State.h>
#include <manifest/world/World.h>

namespace Manifest::Remote
{
namespace
{
using Jettison::Serialise::BinaryArchive;
using Jettison::Serialise::FormatVersion;

constexpr Jettison::Core::Category kServer{"server"};
constexpr FormatVersion kFormat{kVersion};

// Sessions one actor may hold at once: a few frontends watching, as an idle game's player keeps, one of
// which steers a ship flown by hand (D-082).
constexpr std::size_t kSessionsPerActor = 3;

// How often a session whose actor holds a helm is sent a Flight: as often as its pilot's controls may
// change (the client's kFlyLeastSeconds).
constexpr std::chrono::milliseconds kFlightInterval{50};

// What a request does to the steering of its actor's ship: Fly, Undock and leaving the helm steer it,
// and taking the helm makes the session the one that steers.
enum class Steering : std::uint8_t
{
	None,
	Takes,
	Steers
};

// How often a session is sent its snapshot: a second, as an idle game's player watches it, where the
// economy turns hourly and journeys take minutes to days.
constexpr std::chrono::milliseconds kSnapshotInterval{1'000};

// The fewest sessions a publish makes views for, where that many are due; more when the time since the
// last calls for it, to reach every session twice over in an interval, as on a fast server. The
// sessions left are sent theirs by the next. Sixty players' views, about 2 ms each with 24 markets,
// made at once would stall the loop for 0.1 s (L01, 2026-12-07).
constexpr std::size_t kViewsAPublish = 4;


Jettison::Net::ServerConfig Config(
    const ServerSettings &settings, std::string secretKey, std::string &publicKey)
{
	publicKey = Jettison::Net::PublicKeyOf(secretKey);
	Jettison::Net::ServerConfig config;
	config.address = settings.address;
	config.port = settings.port;
	config.maxSessions = settings.sessions;
	config.maxPending = settings.waiting;
	config.maxConnectionsPerAddress = settings.connectionsPerAddress;
	config.maxFailedAttempts = settings.failedAttemptsPerMinute;
	config.failedAttemptWindow = std::chrono::minutes{1};

	// Moved, not copied, so the one text of it is the engine's, which wipes it once read.
	config.secretKey = std::move(secretKey);
	config.protocol = std::string{kProtocol};
	config.versions = {kVersion};
	config.snapshotInterval = kSnapshotInterval;
	config.limits.maxMessageBytes = kMaxMessageBytes;
	return config;
}


Command::Actor ActorOf(const Credential &credential)
{
	return {credential.kind, credential.id};
}


// A principal the world's own NPC is (D-097), as whom no client connects, whatever the token file says.
bool IsNpc(Jettison::Host::Session &session, const Credential &credential)
{
	if (credential.kind != Command::ActorKind::Principal)
		return false;
	const entt::entity principal =
	    Host::HostedServices(session).identities.Find(World::Kind::Principal, credential.id);
	const auto *pPrincipal = session.World().Registry().try_get<World::Principal>(principal);
	return pPrincipal != nullptr && pPrincipal->npc;
}


std::vector<std::uint8_t> WorldContentOf(const Jettison::Host::Session &session)
{
	const std::vector<std::byte> bytes =
	    Jettison::Host::EncodeWorldContent(Jettison::Host::DescribeWorldContent(session.Files()));
	const auto *pFirst = reinterpret_cast<const std::uint8_t *>(bytes.data());
	return {pFirst, pFirst + bytes.size()};
}


Steering SteeringOf(const Submit &submit)
{
	if (submit.command == Travel::kFly || submit.command == Travel::kUndock ||
	    submit.command == Travel::kGear)
		return Steering::Steers;
	if (submit.command != Travel::kHelm)
		return Steering::None;
	try
	{
		const auto helm = BinaryArchive::Read<Travel::Helm>(
		    std::as_bytes(std::span{submit.payload}), FormatVersion{submit.version});
		return helm.take ? Steering::Takes : Steering::Steers;
	}
	catch (const Jettison::Serialise::FormatError &)
	{
		// The admission refuses it, as any payload that does not read.
		return Steering::None;
	}
}


bool SameActor(const Credential &one, const Credential &other)
{
	return one.kind == other.kind && one.id == other.id;
}


// The ship the actor flies at the world's step, as a Flight: none while the actor is at no helm.
std::optional<Flight> FlightOf(
    const Jettison::Sim::SimWorld &world, const World::Identities &identities, const Credential &actor)
{
	namespace Physics = Jettison::Physics;
	namespace Sim = Jettison::Sim;
	if (actor.kind != Command::ActorKind::Principal)
		return std::nullopt;
	const entt::registry &registry = world.Registry();
	entt::entity flown = entt::null;
	for (const auto [ship, record, helm] : registry.view<const World::Ship, const Sim::Helm>().each())
		if (World::Owns(registry, identities, actor.id, ship))
			flown = ship;
	if (flown == entt::null)
		return std::nullopt;
	const auto motion = [&registry](entt::entity ship)
	{
		const auto *pVelocity = registry.try_get<Physics::Velocity>(ship);
		const auto *pVehicle = registry.try_get<Jettison::Dock::Vehicle>(ship);
		const Physics::Thrust thrust = Travel::Fired(registry, ship);
		const Physics::Part *pGear = Travel::GearOf(registry, ship);
		return ShipMotion{
		    registry.get<World::Identity>(ship).id,
		    pVehicle != nullptr ? pVehicle->definition : "",
		    registry.get<Sim::Transform>(ship),
		    pVelocity != nullptr ? *pVelocity : Physics::Velocity{},
		    Travel::InSteps(thrust.linear),
		    Travel::InSteps(thrust.angular),
		    pGear != nullptr ? static_cast<float>(pGear->position) : 1.0f,
		    pGear == nullptr || pGear->target > 0.0};
	};
	Flight flight;
	flight.step = world.Clock().Step();
	flight.ship = motion(flown);
	if (const auto *pFrame = registry.try_get<Physics::LocalFrame>(flown))
		flight.frame = pFrame->body;
	if (const auto *pControls = registry.try_get<Physics::FlightControls>(flown))
	{
		flight.linear = pControls->linear;
		flight.angular = pControls->angular;
		flight.assist = pControls->assist;
		if (registry.valid(pControls->reference))
			if (const auto *pRails = registry.try_get<Physics::OnRails>(pControls->reference))
				flight.referenceVenueId = pRails->body;
	}
	if (const auto *pDocking = registry.try_get<Jettison::Dock::Docking>(flown))
	{
		FlightDocking &docking = flight.docking.emplace();
		docking.stage = pDocking->stage;
		docking.fly = pDocking->fly;
		docking.feature = pDocking->feature;
		if (registry.valid(pDocking->berth))
		{
			const auto &berth = registry.get<Jettison::Dock::Berth>(pDocking->berth);
			docking.berth = berth.number;
			docking.state = berth.state;
			docking.lapses = berth.lapses;
			docking.nearest = berth.nearest;
		}
	}
	for (const auto [station, platform, rails] :
	     registry.view<const Jettison::Dock::Platform, const Physics::OnRails>().each())
		if (rails.body == flight.frame)
			for (const entt::entity berth : platform.berths)
				flight.berths.push_back(registry.get<Jettison::Dock::Berth>(berth).state);
	const std::uint64_t frame = registry.get<Sim::InFrame>(flown).frame;
	std::vector<std::pair<double, entt::entity>> near;
	for (const auto [ship, record, transform, inFrame] :
	     registry.view<const World::Ship, const Sim::Transform, const Sim::InFrame>().each())
		if (const double metres = glm::distance(transform.position, flight.ship.transform.position);
		    ship != flown && inFrame.frame == frame && metres <= kNearMetres)
			near.emplace_back(metres, ship);
	std::ranges::sort(near);
	near.resize(std::min(near.size(), kMostNearShips));
	for (const auto &[metres, ship] : near)
		flight.near.push_back(motion(ship));
	return flight;
}


std::filesystem::file_time_type WrittenAt(const std::filesystem::path &path)
{
	std::error_code error;
	return std::filesystem::last_write_time(path, error);
}


// False, logged, when a message that must arrive could not be queued.
template <typename T>
bool Send(Jettison::Net::Server &net, Jettison::Net::SessionId id, const T &message)
{
	constexpr Kind kKind = std::is_same_v<T, Welcome>        ? Kind::Welcome
	                       : std::is_same_v<T, AccountReply> ? Kind::Accounts
	                       : std::is_same_v<T, Flight>       ? Kind::Flight
	                                                         : Kind::Reply;

	// A Flight is soon stale, so it is never sent again: a lost one is passed by the next.
	constexpr Jettison::Net::Channel kChannel =
	    kKind == Kind::Flight ? Jettison::Net::Channel::Unreliable : Jettison::Net::Channel::Reliable;
	if (net.Send(
	        id, kChannel, static_cast<Jettison::Net::MessageKind>(kKind),
	        BinaryArchive::Write(message, kFormat)) ||
	    kKind == Kind::Flight)
		return true;
	constexpr std::string_view kName = kKind == Kind::Welcome    ? "welcome"
	                                   : kKind == Kind::Accounts ? "answer to an account command"
	                                                             : "reply";
	Jettison::Core::Log(
	    Jettison::Core::Severity::Error, kServer, "session {} could not be sent its {}, and is closed",
	    static_cast<std::uint32_t>(id), kName);
	return false;
}
} // namespace


Server::Server(
    Jettison::Host::Session &session, std::filesystem::path tokens, const std::filesystem::path &key,
    const ServerSettings &settings)
    : m_hosted{session}, m_content{WorldContentOf(session)}, m_tokensPath{std::move(tokens)},
      m_tokensWritten{WrittenAt(m_tokensPath)}, m_tokens{ReadTokens(m_tokensPath)},
      m_net{
          Config(settings, ReadServerKey(key), m_publicKey),
          [this](Jettison::Net::SessionId id, std::span<const std::byte> credential)
          { return Verify(id, credential); }}
{
	RegisterTypes();
	RetireDeleted();
}


std::uint16_t Server::Port() const
{
	return m_net.Port();
}


std::optional<Jettison::Net::Reason> Server::Verify(
    Jettison::Net::SessionId id, std::span<const std::byte> credential)
{
	using Jettison::Net::Reason;
	const std::string_view token = Jettison::Core::AsText(credential);
	std::optional<Credential> resolved = Resolve(m_tokens, token);
	if (!resolved || IsNpc(m_hosted, *resolved))
		return Reason::BadCredential;
	if (resolved->locked)
		return Reason::LockedOut;
	const auto held = static_cast<std::size_t>(std::ranges::count_if(
	    m_sessions, [&](const auto &entry) { return SameActor(entry.second.credential, *resolved); }));
	if (held >= kSessionsPerActor)
	{
		Jettison::Core::Log(
		    Jettison::Core::Severity::Info, kServer, "{} already has {} sessions", resolved->id,
		    kSessionsPerActor);
		return Reason::ServerFull;
	}
	Session &session = m_sessions[id] = {};
	session.credential = std::move(*resolved);
	return std::nullopt;
}


void Server::Poll(std::chrono::milliseconds wait)
{
	ReloadTokens();
	RetireDeleted();
	using Event = Jettison::Net::ServerEvent;
	for (const Event &event : m_net.Poll(wait))
	{
		const auto session = m_sessions.find(event.session);
		if (session == m_sessions.end())
			continue;
		const Command::Actor actor = ActorOf(session->second.credential);
		if (event.type == Event::Type::Closed)
		{
			Jettison::Core::Log(
			    Jettison::Core::Severity::Info, kServer, "{} left: {}", actor.id,
			    Jettison::Net::ReasonName(event.reason));
			m_sessions.erase(session);
			continue;
		}
		if (m_stopped)
		{
			m_net.Disconnect(event.session, Jettison::Net::Reason::Shutdown);
			m_sessions.erase(session);
			continue;
		}
		Jettison::Core::Log(Jettison::Core::Severity::Info, kServer, "{} joined", actor.id);
		const Command::Requests &requests = Host::HostedServices(m_hosted).requests;
		if (!Send(
		        m_net, event.session,
		        Welcome{
		            actor.kind, actor.id, requests.NextSequence(actor), m_content,
		            session->second.credential.role,
		            Host::HostedServices(m_hosted).fleet.Content().scenario}))
			Drop(session);
	}

	// A verified session whose admission has not yet been polled has no queue, so takes nothing.
	for (auto session = m_sessions.begin(); session != m_sessions.end();)
	{
		const auto next = std::next(session);
		Admit(session->first, session->second);
		session = next;
	}
}


void Server::Admit(Jettison::Net::SessionId id, Session &session)
{
	Command::Requests &requests = Host::HostedServices(m_hosted).requests;
	const Command::Actor actor = ActorOf(session.credential);
	while (const std::optional<Jettison::Net::Message> message = m_net.Receive(id))
	{
		Submit submit;
		try
		{
			if (message->kind == static_cast<Jettison::Net::MessageKind>(Kind::Watch))
			{
				auto watch = BinaryArchive::Read<Watch>(message->body, kFormat);
				if (watch.venueId.size() > kMaxVenueIdBytes ||
				    (watch.trips && watch.trips->shipId.size() > kMaxVenueIdBytes))
					throw std::runtime_error{"a venue's or a ship's ID too long"};
				session.watched = std::move(watch.venueId);
				session.burn = watch.trips;
				continue;
			}
			if (message->kind == static_cast<Jettison::Net::MessageKind>(Kind::Account))
			{
				if (!Account(id, session, BinaryArchive::Read<AccountRequest>(message->body, kFormat)))
				{
					Drop(m_sessions.find(id));
					return;
				}
				continue;
			}
			if (message->kind != static_cast<Jettison::Net::MessageKind>(Kind::Submit))
				throw std::runtime_error{"not a request"};
			submit = BinaryArchive::Read<Submit>(message->body, kFormat);
		}
		catch (const std::exception &error)
		{
			Jettison::Core::Log(
			    Jettison::Core::Severity::Warning, kServer, "{} sent a bad message: {}", actor.id,
			    error.what());
			m_net.Disconnect(id, Jettison::Net::Reason::BadMessage);
			m_sessions.erase(id);
			return;
		}
		// A sequence already admitted is the ledger's to answer as the request it named, whoever steers
		// now, and a retry of one still queued takes no steering.
		const bool retry = submit.sequence != 0 && submit.sequence < requests.NextSequence(actor);
		const Steering steering = retry ? Steering::None : SteeringOf(submit);
		const Command::Receipt receipt =
		    steering == Steering::Steers && SteeredElsewhere(id, session.credential, true)
		        ? Command::Receipt{Command::Receipt::Status::Refused, Command::Result::NotAuthorised}
		        : requests.Admit(
		              m_hosted.World(), actor, submit.sequence, submit.command, submit.version,
		              std::as_bytes(std::span{submit.payload}));
		if (receipt.status == Command::Receipt::Status::Queued)
			session.pending.push_back({submit.sequence, receipt.order, steering != Steering::None});
		if (!Send(m_net, id, Reply{submit.sequence, receipt, requests.NextSequence(actor)}))
		{
			Drop(m_sessions.find(id));
			return;
		}
	}
}


void Server::Publish()
{
	const Host::Services services = Host::HostedServices(m_hosted);

	// The steering requests that succeeded, by global order, with their sessions.
	std::map<std::uint64_t, Jettison::Net::SessionId> steered;
	for (auto entry = m_sessions.begin(); entry != m_sessions.end();)
	{
		const Jettison::Net::SessionId id = entry->first;
		Session &session = entry->second;
		const Command::Actor actor = ActorOf(session.credential);
		bool told = true;
		std::erase_if(
		    session.pending,
		    [&](const Pending &request)
		    {
			    const Command::Completed *outcome = services.requests.Outcome(actor, request.sequence);
			    if (outcome == nullptr)
				    return false;
			    if (request.steers && outcome->result == Command::Result::Succeeded)
				    steered.emplace(request.order, id);
			    told = Send(
			               m_net, id,
			               Reply{
			                   request.sequence,
			                   {Command::Receipt::Status::Completed, outcome->result,
			                    outcome->request.order, outcome->step},
			                   services.requests.NextSequence(actor)}) &&
			           told;
			    return true;
		    });
		entry = told ? std::next(entry) : Drop(entry);
	}
	for (const auto &[order, id] : steered)
		if (const auto steers = m_sessions.find(id); steers != m_sessions.end())
			for (auto &[other, held] : m_sessions)
				if (SameActor(held.credential, steers->second.credential))
					held.steering = other == id;
	const Jettison::Sim::SimWorld &world = m_hosted.World();
	const auto now = std::chrono::steady_clock::now();
	for (auto &[id, session] : m_sessions)
		if (now >= session.flightDue)
			if (std::optional<Flight> flight = FlightOf(world, services.identities, session.credential))
			{
				flight->steers = !SteeredElsewhere(id, session.credential, false);
				(void)Send(m_net, id, *flight);
				session.flightDue = now + kFlightInterval;
			}
	const double intervals = std::chrono::duration<double>(now - m_published) / kSnapshotInterval;
	std::size_t views = std::max(
	    kViewsAPublish, static_cast<std::size_t>(std::ceil(
	                        2.0 * std::min(intervals, 1.0) * static_cast<double>(m_sessions.size()))));
	m_published = now;
	m_net.SendSnapshots(
	    world.Clock().Step(),
	    [&](Jettison::Net::SessionId id) -> std::optional<std::vector<std::byte>>
	    {
		    const auto session = m_sessions.find(id);
		    if (session == m_sessions.end() || views == 0)
			    return std::nullopt;
		    --views;
		    const Command::Actor actor = ActorOf(session->second.credential);
		    Query::Snapshot snapshot =
		        Query::Observe(world, services.identities, actor, session->second.watched);
		    session->second.trips.Add(
		        snapshot, world, services.identities, services.fleet, actor, session->second.burn);
		    return BinaryArchive::Write(snapshot, kFormat);
	    });
}


bool Server::SteeredElsewhere(Jettison::Net::SessionId id, const Credential &actor, bool counted) const
{
	std::optional<Jettison::Net::SessionId> steers;
	std::uint64_t last = 0;
	for (const auto &[other, session] : m_sessions)
	{
		if (!SameActor(session.credential, actor))
			continue;
		if (session.steering && last == 0)
			steers = other;
		for (const Pending &request : session.pending)
			if (counted && request.steers && request.order > last)
			{
				steers = other;
				last = request.order;
			}
	}
	return steers && *steers != id;
}


Server::Sessions::iterator Server::Drop(Sessions::iterator session)
{
	m_net.Disconnect(session->first, Jettison::Net::Reason::Closed);
	return m_sessions.erase(session);
}


void Server::Stop()
{
	m_stopped = true;
	for (const auto &[id, session] : m_sessions)
		m_net.Disconnect(id, Jettison::Net::Reason::Shutdown);
	m_sessions.clear();
}


bool Server::Stopping() const
{
	return m_net.Closing();
}


void Server::ReloadTokens()
{
	const std::filesystem::file_time_type written = WrittenAt(m_tokensPath);
	if (written == m_tokensWritten)
		return;
	m_tokensWritten = written;
	try
	{
		m_tokens = ReadTokens(m_tokensPath);
	}
	catch (const std::runtime_error &error)
	{
		// The last good set stays: a token is revoked by the CLI rewriting the file, not by losing it.
		Jettison::Core::Log(Jettison::Core::Severity::Warning, kServer, "{}", error.what());
		return;
	}
	for (auto session = m_sessions.begin(); session != m_sessions.end();)
	{
		// Kept with its account as it now stands, its role changed perhaps; closed once its token is
		// revoked or replaced or its account deleted, or its account is locked out.
		const auto kept =
		    std::ranges::find(m_tokens.tokens, session->second.credential.digest, &Credential::digest);
		if (kept != m_tokens.tokens.end() && !kept->locked)
		{
			session->second.credential = *kept;
			++session;
			continue;
		}
		const Jettison::Net::Reason reason = kept != m_tokens.tokens.end()
		                                         ? Jettison::Net::Reason::LockedOut
		                                         : Jettison::Net::Reason::Revoked;
		Jettison::Core::Log(
		    Jettison::Core::Severity::Info, kServer, "{} closed: {}", session->second.credential.id,
		    Jettison::Net::ReasonName(reason));
		m_net.Disconnect(session->first, reason);
		session = m_sessions.erase(session);
	}
	m_retiring.clear();
	m_retirementsDue = true;
}


bool Server::Account(Jettison::Net::SessionId id, const Session &session, const AccountRequest &request)
{
	const Credential &sender = session.credential;
	AccountReply reply{.id = request.id, .refusal = {}, .token = {}, .accounts = {}};
	const auto viewed = [&](const TokenFile &file)
	{
		reply.accounts.clear();
		for (const Credential &account : file.tokens)
			if (account.kind == Command::ActorKind::Principal)
				reply.accounts.push_back(
				    {account.id, account.email, account.role, account.locked, !account.digest.empty()});
		std::ranges::sort(reply.accounts, {}, &AccountView::id);
	};
	try
	{
		if (sender.kind != Command::ActorKind::Administrator && sender.role != Role::Admin)
			throw std::invalid_argument{"only an admin changes accounts"};
		viewed(m_tokens);
		if (request.verb != "list")
			EditTokens(
			    m_tokensPath,
			    [&](TokenFile &file)
			    {
				    const Credential *pAccount =
				        Find(file, Command::ActorKind::Principal, request.accountId);
				    if ((pAccount != nullptr && pAccount->role == Role::Admin) ||
				        request.role == Role::Admin)
					    throw std::invalid_argument{
					        "an admin's account is made and changed only on the server"};
				    const AccountCommand command{
				        .verb = request.verb,
				        .kind = Command::ActorKind::Principal,
				        .id = request.accountId,
				        .email = request.email,
				        .role = request.role,
				        .ban = request.ban};
				    reply.token = RunAccountCommand(file, command);
				    viewed(file);
			    },
			    std::chrono::milliseconds::zero());
		Jettison::Core::Log(
		    Jettison::Core::Severity::Info, kServer, "{}: account {} {}", sender.id, request.verb,
		    request.accountId);
	}
	catch (const std::exception &error)
	{
		reply.refusal = error.what();
		reply.token.clear();
		Jettison::Core::Log(
		    Jettison::Core::Severity::Info, kServer, "{}: account {} {} refused: {}", sender.id,
		    request.verb, request.accountId, reply.refusal);
	}
	return Send(m_net, id, reply);
}


void Server::RetireDeleted()
{
	const entt::registry &registry = m_hosted.World().Registry();
	const std::size_t principals = registry.view<const World::Principal>().size();
	if (!m_retirementsDue && principals == m_principals)
		return;
	m_principals = principals;
	const Host::Services services = Host::HostedServices(m_hosted);
	const Command::Actor host{Command::ActorKind::Administrator, std::string{kServerActor}};
	bool unfinished = false;
	for (const std::string &id : m_tokens.retired)
	{
		const entt::entity principal = services.identities.Find(World::Kind::Principal, id);
		if (principal == entt::null || registry.get<const World::Principal>(principal).npc)
			continue;
		unfinished = true;

		// Queued and not yet run.
		const auto admitted = m_retiring.find(id);
		if (admitted != m_retiring.end() && !services.requests.Outcome(host, admitted->second))
			continue;
		const Command::Submitted retire = services.requests.Submit(
		    m_hosted.World(), host, Policy::kRetire, Policy::kVersion, Policy::Retire{id});

		// The server's administrator sends a registered command, so only a full queue refuses it, and
		// it goes again at a later poll.
		JETTISON_ASSERT(
		    retire.receipt.status == Command::Receipt::Status::Queued ||
		    retire.receipt.result == Command::Result::QueueFull);
		if (retire.receipt.status == Command::Receipt::Status::Queued)
		{
			m_retiring[id] = retire.sequence;
			Jettison::Core::Log(
			    Jettison::Core::Severity::Info, kServer, "{}'s company passes to the AI", id);
		}
	}
	m_retirementsDue = unfinished;
}
} // namespace Manifest::Remote
