#pragma once

#include <entt/entity/registry.hpp>
#include <entt/meta/meta.hpp>

#include <any>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <jettison/serialise/Archive.h>
#include <jettison/sim/SimWorld.h>

#include <manifest/command/Request.h>

namespace Manifest::World
{
class Identities;
}

namespace Manifest::Command
{
// A request that has run, kept while it is within its actor's retention.
struct Completed
{
	Request request;

	// The clock's step it ran at the start of.
	std::uint64_t step{0};
	Result result{Result::Succeeded};
};

// An actor's first request's sequence.
inline constexpr std::uint64_t kFirstSequence = 1;

// One actor's progress: every sequence below `next` has been admitted, those from `floor` are
// completed (oldest first) then pending, and those below `floor` are pruned, refused as too old. The
// world's queue alone holds the pending requests.
struct ActorLedger
{
	ActorKind kind{ActorKind::Principal};
	std::string id;
	std::uint64_t next{kFirstSequence};
	std::uint64_t floor{kFirstSequence};

	// A deque, as each completion past retention drops the oldest.
	std::deque<Completed> completed;
};

// The saved part of Requests.
struct RequestLedger
{
	// The last global order assigned.
	std::uint64_t order{0};

	// In (kind, id) order.
	std::vector<ActorLedger> actors;
};

// A request admitted as its actor's next (Requests::Submit): the sequence it was given, and what
// admission answered.
struct Submitted
{
	std::uint64_t sequence{0};
	Receipt receipt;
};

// Whether a command admits, beside its sender's kind, every principal, one the world does not have
// yet included: a player's own start (D-122), whose handler holds it to the sender's own principal.
enum class Newcomers
{
	Refused,
	Admitted
};

// The one admission path into the world and the ledger of every actor's requests
// (docs/world.md, "Admission" and "Retries and the ledger"). Admission checks the actor, the command
// and the sequence, assigns the next global order and queues the request on the world, so it runs at
// the start of the next step in admission order. The queue holds a pending request; the ledger, its
// actor's progress and completed requests. Running it rechecks nothing admission promised: its
// command's handler checks the world as it then is. The ledger is saved; the handlers are registered
// again at start-up, as the world's are.
class Requests final : public Jettison::Sim::WorldService
{
  public:
	// The identities must outlive this: the world's own service.
	explicit Requests(const World::Identities &identities) : m_identities{identities}
	{
	}

	// How a command runs: its payload read as T at its version, then applied. Only an actor of the
	// sender's kind may send it, and a principal too where it admits newcomers. A handler returning
	// anything but Succeeded has written nothing a rejection must preserve. Throws std::logic_error for
	// a name registered twice.
	template <typename T>
	void Register(
	    std::string name, std::uint32_t version, ActorKind sender,
	    std::function<Result(Jettison::Sim::SimWorld &, const Actor &, const T &)> apply,
	    Newcomers newcomers = Newcomers::Refused)
	{
		const Jettison::Serialise::FormatVersion format{version};
		AddHandler(
		    std::move(name),
		    {version, sender, newcomers, [format](std::span<const std::byte> payload)
		     { return entt::meta_any{Jettison::Serialise::BinaryArchive::Read<T>(payload, format)}; },
		     [apply = std::move(apply)](
		         Jettison::Sim::SimWorld &world, const Actor &actor, const entt::meta_any &payload)
		     {
			     const T *pPayload = payload.try_cast<const T>();
			     return pPayload != nullptr ? apply(world, actor, *pPayload) : Result::MalformedPayload;
		     }});
	}

	// What admission asks of a registered command's payload before it queues one, refusing what does
	// not succeed. No replay asks again and no save holds it, so it may rest on a server's own
	// settings, which the world does not have; Act, an agent of the world's own, is not asked. Throws
	// std::out_of_range for a command not registered.
	template <typename T> void Screen(std::string_view name, std::function<Result(const T &)> screen)
	{
		m_handlers.at(std::string{name}).screen =
		    [screen = std::move(screen)](const entt::meta_any &payload)
		{ return screen(payload.cast<const T &>()); };
	}

	// The one way a request reaches the world. A refusal consumes no sequence; a sequence already
	// admitted answers as the request it named did, or RequestConflict for a different command or
	// payload, and one pruned from retention is RequestTooOld, never a new request.
	Receipt Admit(
	    Jettison::Sim::SimWorld &world, const Actor &actor, std::uint64_t sequence,
	    const std::string &command, std::uint32_t version, std::span<const std::byte> payload);

	// Runs the command's handler for the actor at once, as a request admitted for them would run, for
	// an agent of the world's own, a standing policy's job (D-097): no admission, sequence, ledger or
	// queue, and nothing recorded, since the state that sent it sends it again in a replay, as
	// Jettison's SimWorld::Apply does. Running() is 0 while it runs. The payload is handed to the
	// handler as it is, never written and read. UnsupportedCommand for a command not registered at the
	// version, NotAuthorised for an actor admission would refuse as one, MalformedPayload for a payload
	// not of the command's type.
	template <typename T>
	Result Act(
	    Jettison::Sim::SimWorld &world, const Actor &actor, std::string_view command,
	    std::uint32_t version, const T &payload)
	{
		return ActOn(world, actor, command, version, entt::forward_as_meta(payload));
	}

	// The payload written at the version and admitted under the actor's next sequence.
	template <typename T>
	Submitted Submit(
	    Jettison::Sim::SimWorld &world, const Actor &actor, std::string_view command,
	    std::uint32_t version, const T &payload)
	{
		const std::uint64_t sequence = NextSequence(actor);
		const std::vector<std::byte> bytes = Jettison::Serialise::BinaryArchive::Write(
		    payload, Jettison::Serialise::FormatVersion{version});
		return {sequence, Admit(world, actor, sequence, std::string{command}, version, bytes)};
	}

	// The sequence of the request whose handler is running, for a handler to record; 0 outside one.
	std::uint64_t Running() const
	{
		return m_running;
	}

	// The global order of the request whose handler is running, for a handler to record; past every
	// request's outside one, as an agent's Act is, which runs after its step's requests.
	std::uint64_t RunningOrder() const
	{
		return m_runningOrder;
	}

	// Every command registered, in name order.
	std::vector<Registered> Commands() const;

	// The sequence an actor submits next, advertised on reconnect: 1 for one never seen.
	std::uint64_t NextSequence(const Actor &actor) const;

	// The request as it completed, held until the next step or load: null for a sequence pending,
	// pruned or never admitted.
	const Completed *Outcome(const Actor &actor, std::uint64_t sequence) const;

	// The world's handler for a Request, as admission queued it or a replay delivers it. A replayed
	// request admitted after the start the replay began from advances its actor's ledger here, so
	// replay rebuilds the ledger without admission; one already completed is not run twice. Throws
	// std::logic_error for a request the ledger cannot have admitted.
	void Execute(Jettison::Sim::SimWorld &world, const Request &request);

	void Save(Jettison::Serialise::BinaryWriter &writer) const override;

	// Fails the save for a ledger that breaks its own rules or the limits, or a queue that does not
	// hold exactly every actor's pending sequences, in sequence and admission's order, each one a
	// payload its command can read.
	std::any Prepare(
	    Jettison::Serialise::BinaryReader &reader, const entt::registry &loaded,
	    std::span<const entt::meta_any> queued, double simSeconds) const override;

	void Commit(std::any &prepared) noexcept override;

  private:
	// A command's payload read from its bytes, throwing Jettison::Serialise::FormatError for bytes it
	// cannot read, and the command run on a payload, MalformedPayload for one not of its type.
	struct Handler
	{
		std::uint32_t version{1};
		ActorKind sender{ActorKind::Principal};
		Newcomers newcomers{Newcomers::Refused};
		std::function<entt::meta_any(std::span<const std::byte>)> read;
		std::function<Result(Jettison::Sim::SimWorld &, const Actor &, const entt::meta_any &)> apply;
		std::function<Result(const entt::meta_any &)> screen{};
	};

	using Key = std::pair<ActorKind, std::string>;

	// What Prepare reads from a save, for Commit to move into place.
	struct Loaded
	{
		std::uint64_t order{0};
		std::map<Key, ActorLedger> actors;
	};

	// The actor's ledger, made new at their first request.
	ActorLedger &LedgerOf(ActorKind kind, const std::string &id);

	void AddHandler(std::string name, Handler handler);

	Result ActOn(
	    Jettison::Sim::SimWorld &world, const Actor &actor, std::string_view command,
	    std::uint32_t version, const entt::meta_any &payload);

	// Whether the payload reads as the handler's command.
	static bool Decodes(const Handler &handler, std::span<const std::byte> payload);

	// Whether admission takes the actor at all: an administrator, a principal the world has, or any
	// principal for a command that admits newcomers. Null, a command not registered, checks the actor
	// alone, since the ledger still answers a retry of one.
	bool Known(const Handler *pHandler, const Actor &actor) const;

	// Whether the actor's kind may send the command: its sender's, or a principal where it admits
	// newcomers.
	static bool Sends(const Handler &handler, const Actor &actor);

	const World::Identities &m_identities;
	std::map<std::string, Handler> m_handlers;
	std::uint64_t m_order{0};
	std::map<Key, ActorLedger> m_actors;
	std::uint64_t m_running{0};
	std::uint64_t m_runningOrder{std::numeric_limits<std::uint64_t>::max()};
};

// Registers the Request command on the world and adds the Requests service, which the world owns
// and the returned reference reaches for the world's lifetime. RegisterTypes must have run.
Requests &RegisterRequests(Jettison::Sim::SimWorld &world, const World::Identities &identities);
} // namespace Manifest::Command
