#include <manifest/command/Requests.h>

#include <algorithm>
#include <cstddef>
#include <format>
#include <limits>
#include <memory>
#include <ranges>
#include <stdexcept>
#include <utility>
#include <vector>

#include <jettison/core/Assert.h>

#include <manifest/world/Identities.h>

namespace Manifest::Command
{
namespace
{
constexpr std::uint64_t kLast = std::numeric_limits<std::uint64_t>::max();


bool SameRequest(
    const Request &request, const std::string &command, std::uint32_t version,
    std::span<const std::byte> payload)
{
	return request.command == command && request.version == version &&
	       std::ranges::equal(std::as_bytes(std::span{request.payload}), payload);
}


bool SameRequest(const Request &left, const Request &right)
{
	return SameRequest(left, right.command, right.version, std::as_bytes(std::span{right.payload}));
}


Receipt Refused(Result result)
{
	return {Receipt::Status::Refused, result};
}


// The completed run from floor in sequence (Broken), so the sequence is the index.
const Completed *FindCompleted(const ActorLedger &ledger, std::uint64_t sequence)
{
	if (sequence < ledger.floor || sequence - ledger.floor >= ledger.completed.size())
		return nullptr;
	const Completed &completed = ledger.completed[sequence - ledger.floor];
	JETTISON_ASSERT(completed.request.sequence == sequence);
	return &completed;
}


// The actor's first sequence not completed: those from it to next are pending, in the world's queue.
std::uint64_t Done(const ActorLedger &ledger)
{
	return ledger.floor + ledger.completed.size();
}


// The global order of the actor's last completed request, 0 for none.
std::uint64_t LastOrder(const ActorLedger &ledger)
{
	return ledger.completed.empty() ? 0 : ledger.completed.back().request.order;
}


const Request *FindQueued(
    std::span<const entt::meta_any> queued, const Actor &actor, std::uint64_t sequence)
{
	for (const entt::meta_any &command : queued)
		if (const auto *request = command.try_cast<const Request>();
		    request != nullptr && request->actorKind == actor.kind && request->actorId == actor.id &&
		    request->sequence == sequence)
			return request;
	return nullptr;
}


// The ledger's rules, as Prepare holds a save to them: completed from floor in sequence, room left for
// the pending up to next, in increasing global order, each request its actor's, within the limits,
// none ordered after the last order assigned.
std::optional<std::string> Broken(const ActorLedger &ledger, std::uint64_t lastOrder)
{
	if (ledger.id.empty())
		return "an actor has no ID";
	if (ledger.id.size() > kMaxActorIdBytes)
		return "an actor's ID is longer than the limit";
	if (ledger.floor == 0 || ledger.floor > ledger.next)
		return std::format("'{}' has its floor above its next sequence", ledger.id);
	if (ledger.completed.size() > ledger.next - ledger.floor)
		return std::format("'{}' has completed requests past its next sequence", ledger.id);
	if (ledger.completed.size() > kRetainedResults || ledger.next - Done(ledger) > kPendingPerActor)
		return std::format("'{}' holds more requests than the limits allow", ledger.id);
	std::uint64_t sequence = ledger.floor;
	std::uint64_t order = 0;
	auto check = [&](const Request &request) -> std::optional<std::string>
	{
		if (request.actorKind != ledger.kind || request.actorId != ledger.id)
			return std::format("'{}' holds another actor's request", ledger.id);
		if (request.sequence != sequence++)
			return std::format("'{}' has its requests out of sequence", ledger.id);
		if (request.order == 0 || request.order > lastOrder)
			return std::format("'{}' has a request ordered after the last order", ledger.id);
		if (request.order <= order)
			return std::format("'{}' has its requests out of admission's order", ledger.id);
		if (request.payload.size() > kMaxPayloadBytes)
			return std::format("'{}' has a request larger than the payload limit", ledger.id);
		order = request.order;
		return std::nullopt;
	};
	for (const Completed &completed : ledger.completed)
		if (auto problem = check(completed.request))
			return problem;
	return std::nullopt;
}
} // namespace


ActorLedger &Requests::LedgerOf(ActorKind kind, const std::string &id)
{
	const auto [ledger, added] = m_actors.try_emplace({kind, id});
	if (added)
	{
		ledger->second.kind = kind;
		ledger->second.id = id;
	}
	return ledger->second;
}


void Requests::AddHandler(std::string name, Handler handler)
{
	if (!m_handlers.emplace(name, std::move(handler)).second)
		throw std::logic_error{std::format("the command '{}' is registered twice", name)};
}


Receipt Requests::Admit(
    Jettison::Sim::SimWorld &world, const Actor &actor, std::uint64_t sequence,
    const std::string &command, std::uint32_t version, std::span<const std::byte> payload)
{
	const auto handler = m_handlers.find(command);
	if (actor.id.empty() || actor.id.size() > kMaxActorIdBytes ||
	    !Known(handler == m_handlers.end() ? nullptr : &handler->second, actor))
		return Refused(Result::NotAuthorised);

	// A sequence already admitted answers from the ledger before the handlers are asked, so a retry
	// still has its receipt after a restart that registers another version of its command.
	const auto known = m_actors.find({actor.kind, actor.id});
	const ActorLedger *pLedger = known == m_actors.end() ? nullptr : &known->second;
	if (pLedger && sequence != 0 && sequence < pLedger->floor)
		return Refused(Result::RequestTooOld);
	if (pLedger && sequence != 0 && sequence < pLedger->next)
	{
		if (const Completed *completed = FindCompleted(*pLedger, sequence))
			return SameRequest(completed->request, command, version, payload)
			           ? Receipt{Receipt::Status::Completed, completed->result,
			                     completed->request.order, completed->step}
			           : Refused(Result::RequestConflict);
		const Request *pending = FindQueued(world.Commands().Pending(), actor, sequence);
		JETTISON_VERIFY(pending != nullptr);
		return SameRequest(*pending, command, version, payload)
		           ? Receipt{Receipt::Status::Queued, Result::Succeeded, pending->order}
		           : Refused(Result::RequestConflict);
	}

	if (handler == m_handlers.end() || handler->second.version != version)
		return Refused(Result::UnsupportedCommand);
	if (!Sends(handler->second, actor))
		return Refused(Result::NotAuthorised);
	if (payload.size() > kMaxPayloadBytes)
		return Refused(Result::PayloadTooLarge);
	if (!Decodes(handler->second, payload))
		return Refused(Result::MalformedPayload);
	if (handler->second.screen)
		if (const Result screened = handler->second.screen(handler->second.read(payload));
		    screened != Result::Succeeded)
			return Refused(screened);
	const std::uint64_t next = pLedger ? pLedger->next : kFirstSequence;
	if (sequence != next)
		return Refused(Result::SequenceGap);
	if (next == kLast || m_order == kLast)
		return Refused(Result::SequenceExhausted);
	const bool clock = actor.kind == ActorKind::Administrator && actor.id == kClockActor;
	if ((pLedger && next - Done(*pLedger) >= kPendingPerActor) ||
	    world.Commands().Pending().size() >= kQueueCapacity - (clock ? 0 : 1))
		return Refused(Result::QueueFull);

	Request request{actor.kind, actor.id, sequence, m_order + 1, command, version, {}};
	request.payload.reserve(payload.size());
	for (const std::byte byte : payload)
		request.payload.push_back(std::to_integer<std::uint8_t>(byte));
	world.Commands().Push(std::move(request));
	++m_order;
	++LedgerOf(actor.kind, actor.id).next;
	return {Receipt::Status::Queued, Result::Succeeded, m_order};
}


Result Requests::ActOn(
    Jettison::Sim::SimWorld &world, const Actor &actor, std::string_view command, std::uint32_t version,
    const entt::meta_any &payload)
{
	const auto handler = m_handlers.find(std::string{command});
	if (handler == m_handlers.end() || handler->second.version != version)
		return Result::UnsupportedCommand;
	if (actor.id.empty() || !Known(&handler->second, actor) || !Sends(handler->second, actor))
		return Result::NotAuthorised;
	const std::uint64_t running = std::exchange(m_running, 0);
	const std::uint64_t order =
	    std::exchange(m_runningOrder, std::numeric_limits<std::uint64_t>::max());
	const Result result = handler->second.apply(world, actor, payload);
	m_running = running;
	m_runningOrder = order;
	return result;
}


bool Requests::Decodes(const Handler &handler, std::span<const std::byte> payload)
{
	try
	{
		return static_cast<bool>(handler.read(payload));
	}
	catch (const Jettison::Serialise::FormatError &)
	{
		return false;
	}
}


bool Requests::Known(const Handler *pHandler, const Actor &actor) const
{
	if (actor.kind != ActorKind::Principal)
		return true;
	return (pHandler != nullptr && pHandler->newcomers == Newcomers::Admitted) ||
	       m_identities.Find(World::Kind::Principal, actor.id) != entt::null;
}


bool Requests::Sends(const Handler &handler, const Actor &actor)
{
	return handler.sender == actor.kind ||
	       (handler.newcomers == Newcomers::Admitted && actor.kind == ActorKind::Principal);
}


std::vector<Registered> Requests::Commands() const
{
	std::vector<Registered> commands;
	commands.reserve(m_handlers.size());
	for (const auto &[name, handler] : m_handlers)
		commands.push_back({name, handler.version});
	return commands;
}


std::uint64_t Requests::NextSequence(const Actor &actor) const
{
	const auto known = m_actors.find({actor.kind, actor.id});
	return known == m_actors.end() ? kFirstSequence : known->second.next;
}


const Completed *Requests::Outcome(const Actor &actor, std::uint64_t sequence) const
{
	const auto known = m_actors.find({actor.kind, actor.id});
	return known == m_actors.end() ? nullptr : FindCompleted(known->second, sequence);
}


void Requests::Execute(Jettison::Sim::SimWorld &world, const Request &request)
{
	ActorLedger &ledger = LedgerOf(request.actorKind, request.actorId);
	const std::uint64_t done = Done(ledger);
	if (done < ledger.next && request.sequence == done)
	{
		// The queue holds a pending request alone, so its order is what is left to check.
		if (request.order <= LastOrder(ledger) || request.order > m_order)
			throw std::logic_error{std::format(
			    "request {} of '{}' is not the one admitted", request.sequence, request.actorId)};
	}
	else if (
	    done == ledger.next && request.sequence == ledger.next && request.order > m_order &&
	    ledger.next != kLast)
	{
		m_order = request.order;
		++ledger.next;
	}
	else if (const Completed *completed = FindCompleted(ledger, request.sequence);
	         completed && SameRequest(completed->request, request))
	{
		return;
	}
	else
	{
		throw std::logic_error{std::format(
		    "request {} of '{}' is not one its ledger admitted", request.sequence, request.actorId)};
	}

	const auto handler = m_handlers.find(request.command);
	const Actor actor{request.actorKind, request.actorId};
	m_running = request.sequence;
	m_runningOrder = request.order;
	const Result result =
	    handler == m_handlers.end() || handler->second.version != request.version
	        ? Result::UnsupportedCommand
	        : handler->second.apply(
	              world, actor, handler->second.read(std::as_bytes(std::span{request.payload})));
	m_running = 0;
	m_runningOrder = std::numeric_limits<std::uint64_t>::max();
	ledger.completed.push_back({request, world.Clock().Step(), result});
	if (ledger.completed.size() > kRetainedResults)
	{
		ledger.completed.pop_front();
		ledger.floor = ledger.completed.front().request.sequence;
	}
}


void Requests::Save(Jettison::Serialise::BinaryWriter &writer) const
{
	RequestLedger saved{m_order, {}};
	for (const ActorLedger &ledger : m_actors | std::views::values)
		saved.actors.push_back(ledger);
	writer.Write(saved);
}


std::any Requests::Prepare(
    Jettison::Serialise::BinaryReader &reader, const entt::registry & /*loaded*/,
    std::span<const entt::meta_any> queued, double /*simSeconds*/) const
{
	RequestLedger saved;
	reader.Read(saved);
	std::map<Key, ActorLedger> actors;
	for (ActorLedger &ledger : saved.actors)
	{
		if (const std::optional<std::string> problem = Broken(ledger, saved.order))
			reader.Fail(*problem);
		Key key{ledger.kind, ledger.id};
		if (!actors.emplace(std::move(key), std::move(ledger)).second)
			reader.Fail("an actor's ledger is saved twice");
	}

	// A pending sequence the queue lacks would answer its retry as queued for ever, and two queued
	// out of admission's order would run out of it.
	if (queued.size() > kQueueCapacity)
		reader.Fail("the queue holds more commands than its limit");
	std::map<Key, std::uint64_t> covered;
	std::uint64_t lastOrder = 0;
	for (const entt::meta_any &command : queued)
	{
		const auto *request = command.try_cast<const Request>();
		if (request == nullptr)
			continue;
		Key key{request->actorKind, request->actorId};
		const auto ledger = actors.find(key);
		std::uint64_t &count = covered[key];
		if (ledger == actors.end() || request->sequence != Done(ledger->second) + count ||
		    request->sequence >= ledger->second.next || request->order <= lastOrder ||
		    request->order <= LastOrder(ledger->second) || request->order > saved.order)
			reader.Fail(
			    std::format(
			        "request {} of '{}' is queued out of order or not pending in its ledger",
			        request->sequence, request->actorId));
		if (request->payload.size() > kMaxPayloadBytes)
			reader.Fail(
			    std::format(
			        "request {} of '{}' is larger than the payload limit", request->sequence,
			        request->actorId));

		// Execute reads a request's payload as the step runs it, so one it cannot read is refused here
		// rather than stopping that step.
		if (const auto handler = m_handlers.find(request->command);
		    handler != m_handlers.end() && handler->second.version == request->version &&
		    !Decodes(handler->second, std::as_bytes(std::span{request->payload})))
			reader.Fail(
			    std::format(
			        "request {} of '{}' has a payload its command cannot read", request->sequence,
			        request->actorId));
		lastOrder = request->order;
		++count;
	}
	for (const auto &[key, ledger] : actors)
		if (Done(ledger) + covered[key] != ledger.next)
			reader.Fail(
			    std::format("'{}' has a request pending that the queue does not hold", ledger.id));
	return Loaded{saved.order, std::move(actors)};
}


void Requests::Commit(std::any &prepared) noexcept
{
	auto &loaded = *std::any_cast<Loaded>(&prepared);
	m_order = loaded.order;
	m_actors = std::move(loaded.actors);
}


Requests &RegisterRequests(Jettison::Sim::SimWorld &world, const World::Identities &identities)
{
	auto requests = std::make_unique<Requests>(identities);
	Requests &added = *requests;
	world.RegisterCommand<Request>([&added](Jettison::Sim::SimWorld &target, const Request &request)
	                               { added.Execute(target, request); });
	world.AddService("Manifest.Requests", std::move(requests));
	return added;
}
} // namespace Manifest::Command
