#include <manifest/host/Journal.h>

#include <algorithm>
#include <bit>
#include <charconv>
#include <chrono>
#include <exception>
#include <format>
#include <fstream>
#include <limits>
#include <optional>
#include <random>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

#include <jettison/core/Assert.h>
#include <jettison/core/Bytes.h>
#include <jettison/core/File.h>
#include <jettison/core/Hash.h>
#include <jettison/core/Log.h>
#include <jettison/core/Text.h>
#include <jettison/jobs/IoWorker.h>
#include <jettison/reflect/Reflect.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/SaveGame.h>

#include <manifest/content/ContentIdentity.h>
#include <manifest/host/Locations.h>
#include <manifest/host/Start.h>

#include "Revision.h"

namespace Manifest::Host
{
namespace
{
using Jettison::Serialise::BinaryArchive;

// Formats change in place until player testing (D-109): a changed layout is another build's, and a
// world does not outlive its build (D-111).
constexpr Jettison::Serialise::FormatVersion kFormat{1};

constexpr std::string_view kIdentityName = "identity";
constexpr std::string_view kCatalogueName = "catalogue";
constexpr std::string_view kJournalName = "journal";
constexpr std::string_view kSnapshotsName = "snapshots";

constexpr Jettison::Core::Category kJournal{"journal"};

// The newest, and the one before it for a start to fall back to when the newest does not load.
constexpr std::size_t kKeptSnapshots = 2;

// A batch is flushed early once it holds this many requests, so a flood cannot grow one without
// bound; a step adds at most a full queue to it.
constexpr std::size_t kMaxBatchRequests = 4'096;

// Written beside the steps, how many flushes and snapshots may be handed over and not yet written: a
// flush and the snapshot due with it. The next waits for them, so a disk that falls behind slows the
// world and neither drops a write nor gathers them in memory.
constexpr std::size_t kMostWaiting = 2;

// How far past a flush interval the world runs from the last step on the disk, written beside the
// steps, before it waits for what is handed over: a slow disk adds a second of the host's steps to what
// a crash loses, and no more. A flush takes some 11 ms (2026-11-25).
constexpr std::uint64_t kMostStepsBehind = 60;

constexpr std::size_t kChecksumBytes = sizeof(std::uint64_t);

// The longest file of each kind read: nothing larger is one, so nothing larger is taken into memory.
// A batch is at most kMaxBatchRequests and a step's full queue, each request its payload, its actor's
// ID and what else it holds; a content manifest is a few hundred KiB. A snapshot's is
// kMaxSnapshotBytes.
constexpr std::uintmax_t kMaxCatalogueBytes = 4 * Jettison::Core::kKibibyte;
constexpr std::uintmax_t kMaxBatchBytes = 32 * Jettison::Core::kMebibyte;

// A request's command name, its numbers and their archive's framing: a command's name is a few dozen
// bytes.
constexpr std::uintmax_t kMaxRequestOverheadBytes = Jettison::Core::kKibibyte;
static_assert(
    (kMaxBatchRequests + Command::kQueueCapacity) *
            (Command::kMaxPayloadBytes + Command::kMaxActorIdBytes + kMaxRequestOverheadBytes) +
        kMaxRequestOverheadBytes <=
    kMaxBatchBytes);
constexpr std::uintmax_t kMaxIdentityBytes = 64 * Jettison::Core::kMebibyte;

// The steps the world took, from `step`, and the requests that ran in them, in the order they ran.
struct Batch
{
	std::string world;
	std::uint64_t sequence{0};

	// The identity of the batch before it, 0 for the first.
	std::uint64_t previous{0};
	std::uint64_t step{0};
	std::uint64_t steps{0};
	std::vector<Ran> ran;
};


void RegisterTypes()
{
	static const bool registered = []
	{
		Command::RegisterTypes();
		using namespace Jettison::Reflect;
		constexpr Attribute kSaved = Attribute::Saved;
		RegisterType<Identity>("Manifest.Host.Identity")
		    .Field<&Identity::world>("world", kSaved)
		    .Field<&Identity::game>("game", kSaved)
		    .Field<&Identity::sdk>("sdk", kSaved)
		    .Field<&Identity::fixedStep>("fixedStep", kSaved)
		    .Field<&Identity::commands>("commands", kSaved)
		    .Field<&Identity::content>("content", kSaved);
		RegisterType<Ran>("Manifest.Host.Ran")
		    .Field<&Ran::step>("step", kSaved)
		    .Field<&Ran::request>("request", kSaved);
		RegisterType<Kept>("Manifest.Host.Kept")
		    .Field<&Kept::batch>("batch", kSaved)
		    .Field<&Kept::batchId>("batchId", kSaved)
		    .Field<&Kept::snapshot>("snapshot", kSaved)
		    .Field<&Kept::step>("step", kSaved);
		RegisterType<Catalogue>("Manifest.Host.Catalogue")
		    .Field<&Catalogue::world>("world", kSaved)
		    .Field<&Catalogue::head>("head", kSaved)
		    .Field<&Catalogue::headId>("headId", kSaved)
		    .Field<&Catalogue::step>("step", kSaved)
		    .Field<&Catalogue::snapshots>("snapshots", kSaved);
		RegisterType<Batch>("Manifest.Host.Batch")
		    .Field<&Batch::world>("world", kSaved)
		    .Field<&Batch::sequence>("sequence", kSaved)
		    .Field<&Batch::previous>("previous", kSaved)
		    .Field<&Batch::step>("step", kSaved)
		    .Field<&Batch::steps>("steps", kSaved)
		    .Field<&Batch::ran>("ran", kSaved);
		return true;
	}();
	(void)registered;
}


// A record as its file holds it, its checksum after it, low byte first.
std::vector<std::byte> Framed(std::vector<std::byte> record)
{
	Jettison::Core::AppendLittleEndian(record, Jettison::Core::Fnv1a64(record), kChecksumBytes);
	return record;
}


// A file's contents with the checksum taken off the end of them.
struct Contents
{
	std::vector<std::byte> bytes;
	std::uint64_t checksum{0};
};


// Throws std::runtime_error naming the file for one that is missing, longer than any of its kind,
// cut short or changed since it was written.
Contents ReadFile(const std::filesystem::path &path, std::uintmax_t limit)
{
	std::error_code error;
	const std::uintmax_t size = std::filesystem::file_size(path, error);
	std::ifstream in{path, std::ios::binary};
	if (error || !in)
		throw std::runtime_error{std::format("{} is missing or cannot be read", path.string())};
	if (size < kChecksumBytes || size > limit)
		throw std::runtime_error{
		    std::format("{} is damaged: no such file is {} bytes long", path.string(), size)};
	std::vector<std::byte> bytes(size);
	in.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(size));
	if (!in)
		throw std::runtime_error{std::format("{} cannot be read", path.string())};
	const std::uint64_t checksum = Jettison::Core::LoadLittleEndian(
	    std::span{bytes}.subspan(size - kChecksumBytes), kChecksumBytes);
	bytes.resize(size - kChecksumBytes);
	if (checksum != Jettison::Core::Fnv1a64(bytes))
		throw std::runtime_error{
		    std::format("{} is damaged: its checksum is not its contents'", path.string())};
	return {std::move(bytes), checksum};
}


template <typename T> struct Record
{
	T value;
	std::uint64_t checksum{0};
};


// Throws as ReadFile does, and for a file that is not a T.
template <typename T> Record<T> Read(const std::filesystem::path &path, std::uintmax_t limit)
{
	const Contents contents = ReadFile(path, limit);
	try
	{
		return {BinaryArchive::Read<T>(contents.bytes, kFormat), contents.checksum};
	}
	catch (const std::exception &problem)
	{
		throw std::runtime_error{std::format("{} does not read: {}", path.string(), problem.what())};
	}
}


std::string Named(const std::vector<Command::Registered> &commands, std::size_t index)
{
	return index < commands.size()
	           ? std::format("{} at version {}", commands[index].name, commands[index].version)
	           : std::string{"none"};
}


// What a content refusal adds: the first definition that differs, or nothing when the world's
// manifest does not read, which the refusal stands without.
std::string FirstDefinitionDiffering(const Identity &made, const Identity &running)
{
	try
	{
		return std::format(
		    "; the first definition that differs is {}",
		    Content::FirstDifference(
		        std::as_bytes(std::span{made.content}), std::as_bytes(std::span{running.content})));
	}
	catch (const Jettison::Serialise::FormatError &)
	{
		return {};
	}
}


// Throws naming the first field of the world's identity the running build's does not equal.
void Hold(const std::filesystem::path &root, const Identity &made, const Identity &running)
{
	const auto refuse = [&](std::string_view field, const std::string &was, const std::string &is,
	                        const std::string &detail = {})
	{
		throw std::runtime_error{std::format(
		    "the world at {} was made by another build or other content: its {} is {}, and this "
		    "one's is {}{}",
		    root.string(), field, was, is, detail)};
	};
	if (made.game != running.game)
		refuse("game", made.game, running.game);
	if (made.sdk != running.sdk)
		refuse("SDK", made.sdk, running.sdk);
	if (std::bit_cast<std::uint64_t>(made.fixedStep) != std::bit_cast<std::uint64_t>(running.fixedStep))
		refuse("fixed step", std::format("{}", made.fixedStep), std::format("{}", running.fixedStep));
	if (made.commands != running.commands)
	{
		std::size_t first = 0;
		while (first < made.commands.size() && first < running.commands.size() &&
		       made.commands[first] == running.commands[first])
			++first;
		refuse("command", Named(made.commands, first), Named(running.commands, first));
	}
	if (made.content != running.content)
		refuse(
		    "content",
		    std::format("{:016x}", Jettison::Core::Fnv1a64(std::as_bytes(std::span{made.content}))),
		    std::format("{:016x}", Jettison::Core::Fnv1a64(std::as_bytes(std::span{running.content}))),
		    FirstDefinitionDiffering(made, running));
}


// Every digit of a 64-bit sequence, so the names sort as the batches run.
std::filesystem::path Numbered(
    const std::filesystem::path &root, std::string_view directory, std::uint64_t sequence)
{
	return root / directory / std::format("{:020}", sequence);
}


// Whether the path is the directory or within it, as they are on disk: each by its weakly canonical
// path, without the empty last element a trailing separator leaves.
bool Within(const std::filesystem::path &path, const std::filesystem::path &directory)
{
	const auto resolved = [](const std::filesystem::path &given)
	{
		const std::filesystem::path on = std::filesystem::weakly_canonical(given);
		return on.has_filename() ? on : on.parent_path();
	};
	return Jettison::Core::IsWithin(resolved(path), resolved(directory));
}


// Refuses backups within the world, where a start would read them, and a world within the backups,
// where a backup named as its directory is would be removed and written over it.
void Apart(const std::filesystem::path &backups, const std::filesystem::path &root)
{
	if (Within(backups, root))
		throw std::runtime_error{std::format(
		    "the backups at {} are within the world at {}: they go outside it", backups.string(),
		    root.string())};
	if (Within(root, backups))
		throw std::runtime_error{std::format(
		    "the world at {} is within the backups at {}: it goes outside them", root.string(),
		    backups.string())};
}


// Removes the directory's files numbered below the bound, a write's leavings among them. A file that
// will not go is left: the catalogue names none of them.
void RemoveBelow(const std::filesystem::path &directory, std::uint64_t bound)
{
	std::error_code error;
	for (std::filesystem::directory_iterator entry{directory, error}, end; !error && entry != end;
	     entry.increment(error))
	{
		const std::string name = entry->path().filename().string();
		std::uint64_t sequence = 0;
		if (std::from_chars(name.data(), name.data() + name.size(), sequence).ec == std::errc{} &&
		    sequence < bound)
		{
			std::error_code ignored;
			std::filesystem::remove(entry->path(), ignored);
		}
	}
}


// The catalogue first, so one cut off part-way is no backup. One that will not go is reported, and is
// tried again with the next.
void RemoveBackup(const std::filesystem::path &backup)
{
	std::error_code error;
	std::filesystem::remove(backup / kCatalogueName, error);
	if (!error)
		std::filesystem::remove_all(backup, error);
	if (error)
		Jettison::Core::Log(
		    Jettison::Core::Severity::Warning, kJournal, "the backup {} was not removed: {}",
		    backup.string(), error.message());
}
} // namespace


// What the journal's writes need, on the heap so that a journal can be moved with work handed over.
// From head to longestWrite is the caller's; the rest is the worker's while it has work, where there is
// one. The worker is given bytes, never a record to serialise: the types' registry is the caller's
// thread's, which registers some as they are first used.
struct Journal::Files
{
	~Files();

	// The batch the snapshot follows, the snapshot's file and that of a catalogue naming it alone.
	void Backup(
	    std::uint64_t batch, std::span<const std::byte> snapshot,
	    std::span<const std::byte> alone) const;

	std::filesystem::path root;
	std::string world;
	Write write;
	Storage storage;

	// A write failed, and nothing handed over after it is written: a catalogue then would name batches
	// after one that was lost.
	bool failed{false};

	// The head and step of the catalogue known to be on the disk, how much is handed over, and the
	// longest any took from there to be seen written.
	std::uint64_t head{0};
	std::uint64_t step{0};
	std::size_t waiting{0};
	std::chrono::nanoseconds longestWrite{};

	// Last, so that its thread has ended before what it uses goes.
	std::optional<Jettison::Jobs::IoWorker> worker;
};


Journal::Files::~Files()
{
	if (!worker)
		return;
	worker->WaitIdle();
	try
	{
		worker->Drain();
	}
	catch (const std::exception &problem)
	{
		Jettison::Core::Log(
		    Jettison::Core::Severity::Error, kJournal, "the world at {} was not all written: {}",
		    root.string(), problem.what());
	}
}


Identity RunningIdentity(Jettison::Host::Session &session)
{
	const Services services = HostedServices(session);
	Identity identity;
	identity.game = kGameRevision;
	identity.sdk = kSdkRevision;
	identity.fixedStep = session.World().FixedStep();
	identity.commands = services.requests.Commands();
	identity.content.reserve(services.content.manifest.size());
	for (const std::byte byte : services.content.manifest)
		identity.content.push_back(std::to_integer<std::uint8_t>(byte));
	return identity;
}


Journal::Journal(
    const WorldDirectory &directory, Identity running, Cadence cadence, Write write, Storage storage)
    : m_pFiles{std::make_unique<Files>()}, m_root{directory.root}, m_cadence{cadence}
{
	RegisterTypes();
	Files &files = *m_pFiles;
	files.root = m_root;
	files.write = write ? std::move(write)
	                    : Write{[](const std::filesystem::path &path, std::span<const std::byte> bytes)
	                            { Jettison::Core::WriteFileDurably(path, bytes); }};
	files.storage = std::move(storage);
	if (files.storage.beside)
		files.worker.emplace();
	const std::filesystem::path &backups = files.storage.backups;
	if (!backups.empty())
	{
		Apart(backups, m_root);

		// Private to its owner when it is made here, as the world's directory is. Then again: a
		// path is resolved on disk only as far as it is there, and a symlink after a component
		// made just now, through "..", may lead into the world.
		MakePrivateDirectories(backups);
		Apart(backups, m_root);
	}
	const std::filesystem::path identity = m_root / kIdentityName;
	const std::filesystem::path catalogue = m_root / kCatalogueName;
	if (!std::filesystem::exists(identity) && !std::filesystem::exists(catalogue) &&
	    !std::filesystem::exists(m_root / kJournalName))
	{
		std::random_device device;
		running.world = std::format("{:08x}{:08x}{:08x}{:08x}", device(), device(), device(), device());
		files.world = m_catalogue.world = running.world;

		// The identity first: a world cut off between the two has no catalogue, and is refused
		// rather than made again over whatever else is there.
		files.write(identity, Framed(BinaryArchive::Write(running, kFormat)));
		files.write(catalogue, Framed(BinaryArchive::Write(m_catalogue, kFormat)));
		return;
	}
	const Identity made = Read<Identity>(identity, kMaxIdentityBytes).value;
	Hold(m_root, made, running);
	m_catalogue = Read<Catalogue>(catalogue, kMaxCatalogueBytes).value;
	if (m_catalogue.world != made.world)
		throw std::runtime_error{
		    std::format("{} is the catalogue of another world", catalogue.string())};
	m_at = m_catalogue.step;
	files.world = m_catalogue.world;
	files.head = m_catalogue.head;
	files.step = m_catalogue.step;
}


Journal::~Journal() = default;


Journal::Journal(Journal &&) noexcept = default;


std::uint64_t Journal::Head() const
{
	return m_pFiles->head;
}


std::uint64_t Journal::Step() const
{
	return m_pFiles->step;
}


void Journal::Recover(Jettison::Sim::SimWorld &world)
{
	std::uint64_t after = 0;
	std::uint64_t previous = 0;
	Jettison::Script::ScriptStore store;

	// Once two snapshots are kept the first batch is gone, and past the older there is nowhere to
	// start from.
	const bool pruned =
	    m_catalogue.head > 0 && !std::filesystem::exists(Numbered(m_root, kJournalName, 1));

	// One that does not load leaves the catalogue: the next written is then kept beside one that did,
	// and what that one needs is not pruned.
	std::vector<Kept> &snapshots = m_catalogue.snapshots;
	for (; !snapshots.empty(); snapshots.pop_back())
	{
		const Kept &kept = snapshots.back();
		const std::filesystem::path path = Numbered(m_root, kSnapshotsName, kept.batch);
		try
		{
			const Contents snapshot = ReadFile(path, kMaxSnapshotBytes);
			if (snapshot.checksum != kept.snapshot)
				throw std::runtime_error{
				    std::format("{} is not the snapshot the catalogue names", path.string())};
			const Jettison::Sim::SaveGame save = Jettison::Sim::SaveGame::Read(snapshot.bytes);
			const Jettison::Sim::SaveSection *pKeys = save.FindSection(Jettison::Script::kStoreSection);
			Jettison::Script::ScriptStore keys = pKeys != nullptr
			                                         ? Jettison::Script::ReadStore(pKeys->data)
			                                         : Jettison::Script::ScriptStore{};
			world.Load(save.world);
			store = std::move(keys);
			after = kept.batch;
			previous = kept.batchId;
			break;
		}
		catch (const std::runtime_error &problem)
		{
			if (pruned && snapshots.size() == 1)
				throw;
			Jettison::Core::Log(
			    Jettison::Core::Severity::Warning, kJournal, "{}; starting from before it",
			    problem.what());
		}
	}
	for (std::uint64_t sequence = after + 1; sequence <= m_catalogue.head; ++sequence)
	{
		const std::filesystem::path path = Numbered(m_root, kJournalName, sequence);
		const auto [batch, id] = Read<Batch>(path, kMaxBatchBytes);
		const auto broken = [&]
		{
			return std::runtime_error{std::format(
			    "{} is not the batch the world's journal has next: the chain is broken",
			    path.string())};
		};
		if (batch.world != m_catalogue.world || batch.sequence != sequence ||
		    batch.previous != previous || batch.step != world.Clock().Step() || batch.steps == 0 ||
		    batch.steps > std::numeric_limits<std::uint64_t>::max() - batch.step ||
		    batch.ran.size() > kMaxBatchRequests + Command::kQueueCapacity ||
		    (sequence == m_catalogue.head && id != m_catalogue.headId))
			throw broken();
		previous = id;
		const std::uint64_t until = batch.step + batch.steps;
		for (const Ran &ran : batch.ran)
		{
			if (ran.step < world.Clock().Step() || ran.step >= until)
				throw broken();
			ForwardTo(world, ran.step);
			world.Commands().Push(ran.request);
		}
		ForwardTo(world, until);

		// What the engine raises is presentation's, and a replay presents none of it.
		(void)world.Events().Take();
	}
	if (world.Clock().Step() != m_catalogue.step)
		throw std::runtime_error{std::format(
		    "{} names step {}, where its journal ends at step {}", (m_root / kCatalogueName).string(),
		    m_catalogue.step, world.Clock().Step())};

	// shortcut: the keys are the snapshot's, so a crash loses what scripts kept since it, while the
	// world runs on to the last flush; batches carry the keys once a script can change the world.
	if (m_pFiles->storage.pScripts != nullptr)
		m_pFiles->storage.pScripts->SetStore(std::move(store));
}


void Journal::Check()
{
	if (m_uncertain)
		throw std::logic_error{"a write failed, and the world's journal takes no other"};
	if (!m_pFiles->worker)
		return;
	m_uncertain = true;
	m_pFiles->worker->Drain();
	m_uncertain = false;
}


void Journal::Expect(const Jettison::Sim::SimWorld &world)
{
	Check();
	if (world.Clock().Step() != m_at)
		throw std::logic_error{std::format(
		    "the world is at step {}, where its journal left it at step {}", world.Clock().Step(),
		    m_at)};
}


void Journal::Advance(
    Jettison::Sim::SimWorld &world, std::uint64_t steps, const std::function<void()> &beforeFlush,
    const std::function<void()> &afterRun)
{
	Expect(world);
	const std::uint64_t until = m_at + steps;

	// To each flush and snapshot due on the way, so a long advance keeps the cadence a short one does.
	while (m_at < until)
	{
		Check();
		if (m_pFiles->worker && until - Step() > m_cadence.flushSteps + kMostStepsBehind)
		{
			m_pFiles->worker->WaitIdle();
			Check();
		}
		const std::uint64_t snapshot =
		    m_catalogue.snapshots.empty() ? 0 : m_catalogue.snapshots.back().step;
		const std::uint64_t due =
		    std::min(m_catalogue.step + m_cadence.flushSteps, snapshot + m_cadence.snapshotSteps);
		if (beforeFlush &&
		    (due <= until || m_ran.size() + world.Commands().Pending().size() >= kMaxBatchRequests))
			beforeFlush();
		for (const entt::meta_any &command : world.Commands().Pending())
		{
			// Anything else queued would run now and not in a replay.
			const auto *pRequest = command.try_cast<const Command::Request>();
			JETTISON_VERIFY(pRequest != nullptr);
			m_ran.push_back({m_at, *pRequest});
			++m_costs.requestsRun;
		}
		ForwardTo(world, std::clamp(due, m_at + 1, until));
		m_at = world.Clock().Step();
		if (afterRun)
			afterRun();
		if (m_at - m_catalogue.step >= m_cadence.flushSteps || m_ran.size() >= kMaxBatchRequests)
			Flush();
		if (m_at - snapshot >= m_cadence.snapshotSteps)
			Snapshot(world);
	}
}


void Journal::Flush()
{
	Check();
	if (m_at == m_catalogue.step)
		return;
	const auto started = std::chrono::steady_clock::now();
	const Batch batch{m_catalogue.world, m_catalogue.head + 1,    m_catalogue.headId,
	                  m_catalogue.step,  m_at - m_catalogue.step, m_ran};
	std::vector<std::byte> record = BinaryArchive::Write(batch, kFormat);

	// The bounds above keep it so; past them a start would refuse the batch it was given.
	JETTISON_VERIFY(record.size() + kChecksumBytes <= kMaxBatchBytes);
	Catalogue next = m_catalogue;
	next.head = batch.sequence;
	next.headId = Jettison::Core::Fnv1a64(record);
	next.step = m_at;
	Publish(std::move(next), Numbered(m_root, kJournalName, batch.sequence), Framed(std::move(record)));
	m_ran.clear();
	m_costs.longestFlush = std::max<std::chrono::nanoseconds>(
	    m_costs.longestFlush, std::chrono::steady_clock::now() - started);
}


void Journal::Snapshot(Jettison::Sim::SimWorld &world)
{
	Flush();
	const auto started = std::chrono::steady_clock::now();

	// Between steps a hosted world has nothing queued but a request not yet run, which no batch
	// holds and a snapshot must not either.
	JETTISON_VERIFY(world.Commands().Pending().empty());
	Files &files = *m_pFiles;
	const Storage &storage = files.storage;
	Jettison::Sim::SaveGame save = Jettison::Sim::SaveGame::Of(world, m_catalogue.world);
	if (storage.pScripts != nullptr)
		save.AddSection(
		    std::string{Jettison::Script::kStoreSection},
		    Jettison::Script::WriteStore(storage.pScripts->Store()));
	std::vector<std::byte> state = save.Write();
	if (state.size() + kChecksumBytes > storage.snapshotBytes)
		throw std::runtime_error{std::format(
		    "the world's save is {} bytes, more than a snapshot may be ({} bytes with its checksum), "
		    "and is not written",
		    state.size(), storage.snapshotBytes)};
	Catalogue next = m_catalogue;
	next.snapshots.push_back({next.head, next.headId, Jettison::Core::Fnv1a64(state), next.step});
	if (next.snapshots.size() > kKeptSnapshots)
		next.snapshots.erase(next.snapshots.begin());

	// Once the catalogue names two, what is older goes: until then a start may need the first batch.
	std::optional<std::uint64_t> older;
	if (next.snapshots.size() == kKeptSnapshots)
		older = next.snapshots.front().batch;
	const Catalogue alone{next.world, next.head, next.headId, next.step, {next.snapshots.back()}};
	Publish(
	    std::move(next), Numbered(m_root, kSnapshotsName, m_catalogue.head), Framed(std::move(state)),
	    [&files, older, batch = alone.head,
	     named = Framed(BinaryArchive::Write(alone, kFormat))](std::span<const std::byte> file)
	    {
		    if (older)
		    {
			    RemoveBelow(files.root / kSnapshotsName, *older);
			    RemoveBelow(files.root / kJournalName, *older + 1);
		    }
		    files.Backup(batch, file, named);
	    });
	m_costs.longestSnapshot = std::max<std::chrono::nanoseconds>(
	    m_costs.longestSnapshot, std::chrono::steady_clock::now() - started);
}


void Journal::Stop(Jettison::Sim::SimWorld &world, const std::function<void()> &afterRun)
{
	Expect(world);
	if (!world.Commands().Pending().empty())
		Advance(world, 1, {}, afterRun);
	if (m_catalogue.snapshots.empty() || m_catalogue.snapshots.back().step != m_at)
		Snapshot(world);
	if (m_pFiles->worker)
		m_pFiles->worker->WaitIdle();
	Check();
}


void Journal::Publish(
    Catalogue next, std::filesystem::path path, std::vector<std::byte> file,
    std::function<void(std::span<const std::byte>)> after)
{
	Files &files = *m_pFiles;
	m_catalogue = std::move(next);
	auto work = [&files, path = std::move(path), file = std::move(file),
	             named = Framed(BinaryArchive::Write(m_catalogue, kFormat)), after = std::move(after)]
	{
		if (files.failed)
			return;
		files.failed = true;
		files.write(path, file);
		files.write(files.root / kCatalogueName, named);
		if (after)
			after(file);
		files.failed = false;
	};
	auto written = [&files, head = m_catalogue.head, step = m_catalogue.step,
	                handed = std::chrono::steady_clock::now()]
	{
		files.head = head;
		files.step = step;
		--files.waiting;
		files.longestWrite = std::max<std::chrono::nanoseconds>(
		    files.longestWrite, std::chrono::steady_clock::now() - handed);
	};

	// Until it returns: a writer that throws, now or at what was handed over before, may have left
	// either file in place.
	m_uncertain = true;
	if (files.waiting >= kMostWaiting)
	{
		files.worker->WaitIdle();
		files.worker->Drain();
	}
	++files.waiting;
	if (files.worker)
		files.worker->Enqueue(std::move(work), std::move(written));
	else
	{
		work();
		written();
	}
	m_uncertain = false;
}


Journal::Costs Journal::TakeCosts()
{
	Costs costs = std::exchange(m_costs, {});
	costs.longestWrite = std::exchange(m_pFiles->longestWrite, {});
	return costs;
}


void Journal::Files::Backup(
    std::uint64_t batch, std::span<const std::byte> snapshot, std::span<const std::byte> alone) const
{
	if (storage.backups.empty())
		return;
	// Numbered as they are made and not by batch, which a world restored from an older backup comes to
	// again: no backup is written over another, and the newest made are the ones kept.
	const std::string prefix = world + ".";
	std::uint64_t last = 0;
	std::vector<std::filesystem::path> complete;
	bool known = true;
	try
	{
		MakePrivateDirectories(storage.backups);
		for (const std::filesystem::directory_entry &entry :
		     std::filesystem::directory_iterator{storage.backups})
		{
			const std::string found = entry.path().filename().string();
			if (!found.starts_with(prefix))
				continue;
			const auto number = Jettison::Core::ParseNumber<std::uint64_t>(
			    std::string_view{found}.substr(prefix.size()));
			if (!number)
				continue;
			last = std::max(last, *number);

			// One with no catalogue was cut off as it was written, and goes.
			std::error_code error;
			if (std::filesystem::exists(entry.path() / kCatalogueName, error))
				complete.push_back(entry.path());
			else if (!error)
				RemoveBackup(entry.path());
			else
			{
				known = false;
				Jettison::Core::Log(
				    Jettison::Core::Severity::Warning, kJournal,
				    "the backup {} cannot be read, and no complete one is removed until it can: {}",
				    entry.path().string(), error.message());
			}
		}
		const std::filesystem::path into = storage.backups / std::format("{}{:020}", prefix, last + 1);
		write(into / kIdentityName, Framed(ReadFile(root / kIdentityName, kMaxIdentityBytes).bytes));
		write(Numbered(into, kSnapshotsName, batch), snapshot);
		write(into / kCatalogueName, alone);
	}
	catch (const std::runtime_error &problem)
	{
		// The world's own files are whole: a backup that failed costs the server nothing but itself.
		Jettison::Core::Log(
		    Jettison::Core::Severity::Error, kJournal, "the backup of batch {} in {} was not made: {}",
		    batch, storage.backups.string(), problem.what());
		return;
	}
	if (!known)
		return;

	// The newest are kept with it. Names sort as they were made.
	std::ranges::sort(complete);
	const std::size_t others = storage.kept == 0 ? 0 : storage.kept - 1;
	for (std::size_t index = 0; index + others < complete.size(); ++index)
		RemoveBackup(complete[index]);
}


Journal Restore(
    const std::filesystem::path &backup, const WorldDirectory &directory, Identity running,
    Jettison::Sim::SimWorld &world)
{
	RegisterTypes();
	const std::filesystem::path &root = directory.root;
	for (const std::filesystem::directory_entry &entry : std::filesystem::directory_iterator{root})
		if (entry.path().filename() != kLockName)
			throw std::runtime_error{std::format(
			    "the world at {} is not empty: a backup is restored only into an empty directory",
			    root.string())};

	// Refused before anything is written: another build's, or a catalogue not the world's.
	const Identity made = Read<Identity>(backup / kIdentityName, kMaxIdentityBytes).value;
	Hold(backup, made, running);
	const Catalogue catalogue = Read<Catalogue>(backup / kCatalogueName, kMaxCatalogueBytes).value;
	if (catalogue.world != made.world)
		throw std::runtime_error{
		    std::format("{} is the catalogue of another world", (backup / kCatalogueName).string())};

	// What a start may need: each snapshot named and every batch after the oldest, or every batch of
	// a world with none. The catalogue last.
	std::vector<std::pair<std::filesystem::path, std::uintmax_t>> files{
	    {kIdentityName, kMaxIdentityBytes}};
	for (const Kept &kept : catalogue.snapshots)
		files.emplace_back(Numbered({}, kSnapshotsName, kept.batch), kMaxSnapshotBytes);
	const std::uint64_t first = catalogue.snapshots.empty() ? 1 : catalogue.snapshots.front().batch + 1;
	for (std::uint64_t sequence = first; sequence <= catalogue.head; ++sequence)
		files.emplace_back(Numbered({}, kJournalName, sequence), kMaxBatchBytes);
	files.emplace_back(kCatalogueName, kMaxCatalogueBytes);

	// Every file checked before the first is written, and again as it is copied.
	for (const auto &[name, limit] : files)
		(void)ReadFile(backup / name, limit);
	try
	{
		for (const auto &[name, limit] : files)
			Jettison::Core::WriteFileDurably(root / name, Framed(ReadFile(backup / name, limit).bytes));
		Journal journal{directory, std::move(running)};
		journal.Recover(world);
		return journal;
	}
	catch (const std::runtime_error &)
	{
		// The catalogue first: whatever else will not go, a server refuses a world without one.
		std::error_code ignored;
		std::filesystem::remove(root / kCatalogueName, ignored);
		std::filesystem::remove(root / kIdentityName, ignored);
		std::filesystem::remove_all(root / kSnapshotsName, ignored);
		std::filesystem::remove_all(root / kJournalName, ignored);
		throw;
	}
}
} // namespace Manifest::Host
