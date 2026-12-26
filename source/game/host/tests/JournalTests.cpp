#include "TestHelpers.h"

#include <manifest/host/Journal.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <jettison/core/File.h>
#include <jettison/host/Session.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/test/LogCapture.h>

#include <manifest/command/Requests.h>
#include <manifest/company/Company.h>
#include <manifest/host/RunningTime.h>
#include <manifest/host/Start.h>
#include <manifest/host/WorldDirectory.h>
#include <manifest/space/StarSystem.h>
#include <manifest/world/Periods.h>
#include <manifest/world/State.h>

namespace
{
namespace Host = Manifest::Host;
namespace Company = Manifest::Company;
using Manifest::Command::Actor;
using Manifest::Command::ActorKind;
using Manifest::Command::Completed;
using Manifest::Command::Receipt;
using Manifest::Command::Result;

const Actor kOperator{ActorKind::Administrator, "Operator"};


// A place for a world's directory, removed with the case.
class Scratch
{
  public:
	std::filesystem::path Root() const
	{
		return m_scratch.Path("world");
	}


	// Beside the world, not in it.
	std::filesystem::path Elsewhere(std::string_view name) const
	{
		return m_scratch.Path(name);
	}


	std::filesystem::path Batch(std::uint64_t sequence) const
	{
		return Root() / "journal" / std::format("{:020}", sequence);
	}


	// The snapshot taken after the batch.
	std::filesystem::path Snapshot(std::uint64_t batch) const
	{
		return Root() / "snapshots" / std::format("{:020}", batch);
	}

  private:
	Jettison::Test::Scratch m_scratch{Manifest::Test::ScratchName("journal")};
};


// The trading scenario's world as the host starts it.
struct Hosted
{
	Host::Identity Identity() const
	{
		return Host::RunningIdentity(*pSession);
	}


	// The administrator's request, its next unless a sequence is given: a company for the principal.
	Receipt Provision(const std::string &principal, std::uint64_t sequence = 0)
	{
		const std::vector<std::byte> payload = Jettison::Serialise::BinaryArchive::Write(
		    Company::Provision{principal, principal, principal + " Freight", "Kestrel"},
		    Jettison::Serialise::FormatVersion{Company::kVersion});
		return requests.Admit(
		    world, kOperator, sequence == 0 ? requests.NextSequence(kOperator) : sequence,
		    std::string{Company::kProvision}, Company::kVersion, payload);
	}


	void Take(std::uint64_t steps)
	{
		Host::ForwardTo(world, world.Clock().Step() + steps);
	}


	std::unique_ptr<Jettison::Host::Session> pSession{
	    Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"})};
	Jettison::Sim::SimWorld &world{pSession->World()};
	Manifest::Command::Requests &requests{Host::HostedServices(*pSession).requests};
};


// The durable writer until it is armed: the write that many calls on then fails, as a full disk
// fails it, with nothing in place but half of a partial file, or as a flush that fails does, with
// the file in place.
struct Disk
{
	Host::Journal::Write Writer()
	{
		return [this](const std::filesystem::path &path, std::span<const std::byte> bytes)
		{
			const bool armed = failIn > 0;
			if (armed)
				--failIn;
			const bool fails = armed && failIn == 0;
			if (!fails || afterWriting)
				Jettison::Core::WriteFileDurably(path, bytes);
			if (!fails)
				return;
			if (!afterWriting)
			{
				std::filesystem::create_directories(path.parent_path());
				std::ofstream partial{
				    path.parent_path() / (std::string{Jettison::Core::kPartialPrefix} + ".half"),
				    std::ios::binary};
				partial.write(
				    reinterpret_cast<const char *>(bytes.data()),
				    static_cast<std::streamsize>(bytes.size() / 2));
			}
			throw std::runtime_error{"no space left on device"};
		};
	}

	int failIn{0};
	bool afterWriting{false};
};


// A new world whose first flush, of one step and the request that provisions Ada, fails at the write
// that many on: the journal then takes nothing more.
void FailFirstFlush(const Scratch &scratch, int failIn, bool afterWriting)
{
	Hosted hosted;
	Disk disk;
	const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
	Host::Journal journal{directory, hosted.Identity(), {}, disk.Writer()};
	REQUIRE(hosted.Provision("Ada").status == Receipt::Status::Queued);
	journal.Advance(hosted.world, 1);
	disk.failIn = failIn;
	disk.afterWriting = afterWriting;
	CHECK_THROWS_AS(journal.Flush(), std::runtime_error);
	CHECK(journal.Head() == 0);
	CHECK_THROWS_AS(journal.Flush(), std::logic_error);
	CHECK_THROWS_AS(journal.Advance(hosted.world, 1), std::logic_error);
}


// A journal's storage that writes beside the steps, with backups where a directory is given.
Host::Storage Beside(std::filesystem::path backups = {})
{
	Host::Storage storage;
	storage.backups = std::move(backups);
	storage.beside = true;
	return storage;
}


// The durable writer, held up while the gate is shut, as a disk that does not answer holds it. A
// journal's opening writes on the caller's thread, so the gate starts open.
struct Gate
{
	Host::Journal::Write Writer(const Host::Journal::Write &behind = {})
	{
		return [this, behind](const std::filesystem::path &path, std::span<const std::byte> bytes)
		{
			open.wait(false);
			if (behind)
				behind(path, bytes);
			else
				Jettison::Core::WriteFileDurably(path, bytes);
		};
	}


	void Open()
	{
		open = true;
		open.notify_all();
	}


	// Runs the call, which must not return before the gate is opened, soon after it starts.
	void HoldsUp(const std::function<void()> &call)
	{
		std::atomic<bool> opened{false};
		const std::jthread opener{[&]
		                          {
			                          std::this_thread::sleep_for(std::chrono::milliseconds{20});
			                          opened = true;
			                          Open();
		                          }};
		call();
		CHECK(opened);
	}

	std::atomic<bool> open{true};
};


// Every file under the directory but its lock, by its path there.
std::map<std::string, std::string> Contents(const std::filesystem::path &directory)
{
	std::map<std::string, std::string> contents;
	for (const std::filesystem::directory_entry &entry :
	     std::filesystem::recursive_directory_iterator{directory})
		if (entry.is_regular_file() && entry.path().filename() != Host::kLockName)
			contents[entry.path().lexically_relative(directory).string()] =
			    Jettison::Core::ReadTextFile(entry.path());
	return contents;
}


// What opening the world and recovering it into the fresh world throws, empty for nothing.
std::string Refusal(const Scratch &scratch, Hosted &hosted)
{
	return Jettison::Test::Refusal<std::runtime_error>(
	    [&]
	    {
		    const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		    Host::Journal journal{directory, hosted.Identity()};
		    journal.Recover(hosted.world);
	    });
}


void Put(const std::filesystem::path &path, const std::string &contents)
{
	std::ofstream{path, std::ios::binary | std::ios::trunc} << contents;
}


void Damage(const std::filesystem::path &path)
{
	std::string contents = Jettison::Core::ReadTextFile(path);
	contents[contents.size() / 2] ^= 1;
	Put(path, contents);
}


std::filesystem::path Backup(
    const std::filesystem::path &backups, const std::string &world, std::uint64_t number)
{
	return backups / std::format("{}.{:020}", world, number);
}


// What restoring the backup into the directory throws, empty for nothing.
std::string RestoreRefusal(
    const std::filesystem::path &backup, const std::filesystem::path &into, Hosted &hosted,
    const Host::Identity &running)
{
	return Jettison::Test::Refusal<std::runtime_error>(
	    [&]
	    {
		    const Host::WorldDirectory directory = Host::OpenWorldDirectory(into);
		    (void)Host::Restore(backup, directory, running, hosted.world);
	    });
}


// Whether the directory holds nothing but its lock.
bool Empty(const std::filesystem::path &directory)
{
	return std::ranges::all_of(
	    std::filesystem::directory_iterator{directory},
	    [](const std::filesystem::directory_entry &entry)
	    { return entry.path().filename() == Host::kLockName; });
}
} // namespace


TEST_CASE(
    "A new world is given its identity, and opens again only for the build and content that made it")
{
	const Scratch scratch;
	Hosted hosted;
	const Host::Identity running = hosted.Identity();
	CHECK(running.world.empty());
	CHECK(running.game.starts_with("0.0.1+"));
	CHECK(running.game.size() == std::string_view{"0.0.1+"}.size() + 40);
	CHECK(running.sdk.size() == 40);
	CHECK(running.fixedStep == 1.0 / 60.0);
	REQUIRE_FALSE(running.commands.empty());
	CHECK(std::ranges::is_sorted(running.commands, {}, &Manifest::Command::Registered::name));
	REQUIRE_FALSE(running.content.empty());

	std::string world;
	{
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		const Host::Journal journal{directory, running};
		world = journal.World();
		CHECK(world.size() == 32);
		CHECK(journal.Head() == 0);
	}
	{
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		CHECK(Host::Journal{directory, running}.World() == world);
	}

	const auto refused = [&](const Host::Identity &other, const std::string &naming)
	{
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		try
		{
			const Host::Journal journal{directory, other};
			FAIL("a world opened for an identity that did not make it");
		}
		catch (const std::runtime_error &error)
		{
			MANIFEST_CHECK_CONTAINS(error.what(), naming);
		}
	};
	Host::Identity other = running;
	other.game += "x";
	refused(other, "its game is " + running.game + ", and this one's is " + other.game);
	other = running;
	other.sdk = "another";
	refused(other, "its SDK is " + running.sdk);
	other = running;
	other.fixedStep = 1.0;
	refused(other, "its fixed step is");
	other = running;
	++other.commands.front().version;
	refused(other, "its command is " + running.commands.front().name + " at version");
	other = running;
	other.commands.pop_back();
	refused(other, "its command is " + running.commands.back().name);
	other = running;
	other.content.back() ^= 1u;
	refused(other, "its content is");

	// Content patched by an overlay is named by its first definition that differs.
	const std::unique_ptr<Jettison::Host::Session> pPatched{Host::Start(
	    {MANIFEST_MOD_DIRECTORY,
	     {std::filesystem::path{MANIFEST_HOST_OVERLAYS} / "copper"},
	     "trading"})};
	refused(
	    Host::RunningIdentity(*pPatched),
	    "; the first definition that differs is Manifest.Item item-copper");
}


TEST_CASE("A world recovered is the one that ran as its last flush left it, and what ran after is lost")
{
	const Scratch scratch;

	// A flush every hundred steps, and no snapshot.
	const Host::Cadence cadence{100, 1'000'000};
	std::uint64_t step = 0;
	std::uint64_t hash = 0;
	{
		Hosted hosted;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, hosted.Identity(), cadence};
		REQUIRE(hosted.Provision("Ada").status == Receipt::Status::Queued);
		journal.Advance(hosted.world, 1);
		CHECK(journal.Head() == 0);

		// Steps with no request are the journal's as any others are, flushed every hundred.
		journal.Advance(hosted.world, 600);
		CHECK(journal.Head() == 6);
		REQUIRE(hosted.Provision("Ada").status == Receipt::Status::Queued);
		journal.Advance(hosted.world, 3);
		journal.Flush();
		CHECK(journal.Head() == 7);
		journal.Flush();
		CHECK(journal.Head() == 7);
		step = hosted.world.Clock().Step();
		hash = hosted.world.StateHash();

		// Run, answered, and never flushed: a crash now loses it.
		REQUIRE(hosted.Provision("Ada").status == Receipt::Status::Queued);
		journal.Advance(hosted.world, 5);
		CHECK(hosted.requests.Outcome(kOperator, 3) != nullptr);
		CHECK(journal.Head() == 7);
	}

	Hosted again;
	const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
	Host::Journal journal{directory, again.Identity(), cadence};
	CHECK(journal.Head() == 7);
	journal.Recover(again.world);
	CHECK(again.world.Clock().Step() == step);
	CHECK(again.world.StateHash() == hash);
	const Completed *first = again.requests.Outcome(kOperator, 1);
	REQUIRE(first != nullptr);
	CHECK(first->result == Result::Succeeded);
	CHECK(first->step == 0);
	const Completed *second = again.requests.Outcome(kOperator, 2);
	REQUIRE(second != nullptr);
	CHECK(second->result == Result::AlreadyProvisioned);
	CHECK(second->step == 601);

	// The lost request's sequence is free again, and a retry of one that was kept is answered as
	// it was, not run again.
	CHECK(again.requests.NextSequence(kOperator) == 3);
	const Receipt retried = again.Provision("Ada", 1);
	CHECK(retried.status == Receipt::Status::Completed);
	CHECK(retried.result == Result::Succeeded);

	// And goes on from there, in a world stepped nowhere else.
	journal.Advance(again.world, 1);
	again.Take(1);
	CHECK_THROWS_AS(journal.Advance(again.world, 1), std::logic_error);
}


TEST_CASE(
    "The running clock is the host's observations, written with the steps they cover: it survives a "
    "stop and a crash, never goes back, counts no downtime, and a replay reads no clock")
{
	using namespace std::chrono_literals;
	const Scratch scratch;

	// A flush every hundred steps, and no snapshot. Any time point will do: the test is the clock.
	const Host::Cadence cadence{100, 1'000'000};
	const Host::RunningTime::Clock::time_point started{};
	const auto running = [](Hosted &hosted)
	{
		const Manifest::Host::Services services = Host::HostedServices(*hosted.pSession);
		const entt::entity clock = services.identities.Find(
		    Manifest::World::Kind::Clock, std::string{Manifest::World::kRunningClockId});
		return clock == entt::null
		           ? std::uint64_t{0}
		           : hosted.world.Registry().get<Manifest::World::RunningClock>(clock).milliseconds;
	};
	{
		Hosted hosted;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, hosted.Identity(), cadence};
		Host::RunningTime host{started};

		// Observed only as a flush is due, and written in its batch.
		const auto observe = [&](Host::RunningTime::Clock::time_point now)
		{ return [&, now] { (void)host.Observe(hosted.world, hosted.requests, now); }; };
		journal.Advance(hosted.world, 50, observe(started + 1s));
		CHECK(running(hosted) == 0);
		journal.Advance(hosted.world, 100, observe(started + 2500ms));
		CHECK(journal.Head() == 1);
		CHECK(running(hosted) == 2500);

		// A sub-millisecond, or a time before the last, observes nothing.
		CHECK_FALSE(host.Observe(hosted.world, hosted.requests, started + 2500ms + 999us));
		CHECK_FALSE(host.Observe(hosted.world, hosted.requests, started));

		// Run and never flushed: a crash loses it, its running time with it.
		journal.Advance(hosted.world, 10, observe(started + 3s));
		CHECK(host.Observe(hosted.world, hosted.requests, started + 3s));
		journal.Advance(hosted.world, 1);
		CHECK(running(hosted) == 3000);
		CHECK(journal.Head() == 1);
	}
	{
		// Replayed from the journal, with no host clock at all.
		Hosted again;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, again.Identity(), cadence};
		journal.Recover(again.world);
		CHECK(running(again) == 2500);

		// An hour down is not running: the host counts from its start again.
		Host::RunningTime host{started + 1h};
		journal.Advance(
		    again.world, 100,
		    [&] { (void)host.Observe(again.world, again.requests, started + 1h + 500ms); });
		CHECK(running(again) == 3000);

		// A clean stop keeps the time run to it.
		CHECK(host.Observe(again.world, again.requests, started + 1h + 800ms));
		journal.Stop(again.world);
		CHECK(running(again) == 3300);
	}
	Hosted last;
	const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
	Host::Journal journal{directory, last.Identity(), cadence};
	journal.Recover(last.world);
	CHECK(running(last) == 3300);
}


TEST_CASE(
    "A queue full of others' requests leaves the host's clock its place, at a flush and at a stop")
{
	using namespace std::chrono_literals;
	const Scratch scratch;
	const Host::Cadence cadence{100, 1'000'000};
	const Host::RunningTime::Clock::time_point started{};

	// As many as are let in, each but the first refused as it runs.
	const auto crowd = [](Hosted &hosted)
	{
		const std::vector<std::byte> payload = Jettison::Serialise::BinaryArchive::Write(
		    Company::Provision{"Ada", "Ada", "Ada Freight", "Kestrel"},
		    Jettison::Serialise::FormatVersion{Company::kVersion});
		Result last = Result::Succeeded;
		for (int host = 0; last == Result::Succeeded; ++host)
		{
			const Actor actor{ActorKind::Administrator, std::format("Host{}", host)};
			for (std::size_t sent = 0;
			     sent < Manifest::Command::kPendingPerActor && last == Result::Succeeded; ++sent)
				last = hosted.requests
				           .Admit(
				               hosted.world, actor, hosted.requests.NextSequence(actor),
				               std::string{Company::kProvision}, Company::kVersion, payload)
				           .result;
		}
		CHECK(last == Result::QueueFull);
	};
	const auto running = [](Hosted &hosted)
	{
		const Manifest::Host::Services services = Host::HostedServices(*hosted.pSession);
		return hosted.world.Registry()
		    .get<Manifest::World::RunningClock>(services.identities.Find(
		        Manifest::World::Kind::Clock, std::string{Manifest::World::kRunningClockId}))
		    .milliseconds;
	};
	{
		Hosted hosted;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, hosted.Identity(), cadence};
		Host::RunningTime host{started};
		crowd(hosted);
		journal.Advance(
		    hosted.world, 100,
		    [&] { CHECK(host.Observe(hosted.world, hosted.requests, started + 1s)); });
		CHECK(journal.Head() == 1);
	}
	{
		Hosted again;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, again.Identity(), cadence};
		journal.Recover(again.world);
		CHECK(running(again) == 1000);

		// One place is all it has: a second before the queue runs is refused, said and kept.
		Host::RunningTime host{started};
		crowd(again);
		CHECK(host.Observe(again.world, again.requests, started + 2s));
		const Jettison::Test::LogCapture log{"running", Jettison::Core::Severity::Error};
		CHECK_FALSE(host.Observe(again.world, again.requests, started + 3s));
		REQUIRE(log.Messages().size() == 1);
		MANIFEST_CHECK_CONTAINS(log.Messages()[0], "1000 ms of running time were not taken: QueueFull");
		journal.Stop(again.world);
		CHECK(running(again) == 3000);
		CHECK(host.Observe(again.world, again.requests, started + 3s));
	}
	Hosted last;
	CHECK(Refusal(scratch, last).empty());
	CHECK(running(last) == 3000);
}


TEST_CASE(
    "Snapshots are kept two deep with the batches since the older, and a start loads the newest that "
    "reads")
{
	const Scratch scratch;

	// A flush every ten steps and a snapshot every forty.
	const Host::Cadence cadence{10, 40};
	std::uint64_t hash = 0;
	{
		Hosted hosted;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, hosted.Identity(), cadence};
		REQUIRE(hosted.Provision("Ada").status == Receipt::Status::Queued);
		for (int advance = 0; advance < 26; ++advance)
			journal.Advance(hosted.world, 5);
		CHECK(journal.Head() == 13);
		hash = hosted.world.StateHash();
	}

	// Snapshots after batches 4, 8 and 12: the last two are kept, with every batch after the older.
	CHECK_FALSE(std::filesystem::exists(scratch.Snapshot(4)));
	CHECK(std::filesystem::exists(scratch.Snapshot(8)));
	CHECK(std::filesystem::exists(scratch.Snapshot(12)));
	CHECK_FALSE(std::filesystem::exists(scratch.Batch(8)));
	CHECK(std::filesystem::exists(scratch.Batch(9)));
	CHECK(std::filesystem::exists(scratch.Batch(13)));

	std::uint64_t step = 130;
	const auto recovers = [&]
	{
		Hosted again;
		CHECK(Refusal(scratch, again).empty());
		CHECK(again.world.Clock().Step() == step);
		CHECK(again.world.StateHash() == hash);
		const Completed *outcome = again.requests.Outcome(kOperator, 1);
		REQUIRE(outcome != nullptr);
		CHECK(outcome->result == Result::Succeeded);
	};
	recovers();

	// The newest does not read: the one before it and the batches since reach the same world.
	Damage(scratch.Snapshot(12));
	recovers();

	// Served on from there, the next snapshot is kept beside the one that read, not the damaged one:
	// without the next, that one and its batches still reach the world.
	{
		Hosted again;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, again.Identity(), cadence};
		journal.Recover(again.world);
		journal.Advance(again.world, 10);
		journal.Flush();
		CHECK(std::filesystem::exists(scratch.Snapshot(14)));
		step = again.world.Clock().Step();
		hash = again.world.StateHash();
	}
	recovers();
	std::filesystem::remove(scratch.Snapshot(14));
	recovers();

	// Neither reads, and the batches before them are gone: there is nowhere to start from.
	std::filesystem::remove(scratch.Snapshot(8));
	Hosted last;
	MANIFEST_CHECK_CONTAINS(Refusal(scratch, last), scratch.Snapshot(8).string() + " is missing");
}


TEST_CASE(
    "One long advance flushes and snapshots at each step a short one would, and reaches its world")
{
	std::uint64_t stepped = 0;
	{
		const Scratch scratch;
		Hosted hosted;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, hosted.Identity(), {10, 40}};
		REQUIRE(hosted.Provision("Ada").status == Receipt::Status::Queued);
		for (int advance = 0; advance < 13; ++advance)
			journal.Advance(hosted.world, 10);
		stepped = hosted.world.StateHash();
	}
	const Scratch scratch;
	{
		Hosted hosted;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, hosted.Identity(), {10, 40}};
		REQUIRE(hosted.Provision("Ada").status == Receipt::Status::Queued);
		journal.Advance(hosted.world, 130);
		CHECK(journal.Head() == 13);
		CHECK(hosted.world.StateHash() == stepped);
	}
	CHECK(std::filesystem::exists(scratch.Snapshot(8)));
	CHECK(std::filesystem::exists(scratch.Snapshot(12)));
	CHECK(std::filesystem::exists(scratch.Batch(9)));
	Hosted again;
	CHECK(Refusal(scratch, again).empty());
	CHECK(again.world.StateHash() == stepped);
}


TEST_CASE("A world with one snapshot, which does not read, is recovered from its start")
{
	const Scratch scratch;
	std::uint64_t hash = 0;
	{
		Hosted hosted;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, hosted.Identity(), {10, 40}};
		REQUIRE(hosted.Provision("Ada").status == Receipt::Status::Queued);
		journal.Advance(hosted.world, 50);
		CHECK(journal.Head() == 5);
		hash = hosted.world.StateHash();
	}
	REQUIRE(std::filesystem::exists(scratch.Snapshot(4)));
	Damage(scratch.Snapshot(4));
	Hosted again;
	CHECK(Refusal(scratch, again).empty());
	CHECK(again.world.Clock().Step() == 50);
	CHECK(again.world.StateHash() == hash);
}


TEST_CASE("A batch that could not be written is not in the journal, and the world starts without it")
{
	const Scratch scratch;
	FailFirstFlush(scratch, 1, false);
	CHECK_FALSE(std::filesystem::exists(scratch.Batch(1)));

	Hosted again;
	const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
	Host::Journal journal{directory, again.Identity()};
	CHECK(journal.Head() == 0);
	journal.Recover(again.world);
	CHECK(again.world.Clock().Step() == 0);
	CHECK(again.requests.NextSequence(kOperator) == 1);

	// The half-written file beside it is in no one's way.
	journal.Advance(again.world, 1);
	journal.Flush();
	CHECK(journal.Head() == 1);
}


TEST_CASE("A batch the catalogue was never made to name is an orphan: not run, and written over")
{
	const Scratch scratch;
	FailFirstFlush(scratch, 2, false);
	CHECK(std::filesystem::exists(scratch.Batch(1)));
	{
		Hosted again;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, again.Identity()};
		CHECK(journal.Head() == 0);
		journal.Recover(again.world);
		CHECK(again.world.Clock().Step() == 0);
		CHECK(again.requests.NextSequence(kOperator) == 1);
		journal.Advance(again.world, 2);
		journal.Flush();
	}
	Hosted last;
	CHECK(Refusal(scratch, last).empty());
	CHECK(last.world.Clock().Step() == 2);
	CHECK(last.requests.NextSequence(kOperator) == 1);
}


TEST_CASE(
    "A flush that failed with its catalogue in place was made: a start has its step and its request")
{
	const Scratch scratch;
	FailFirstFlush(scratch, 2, true);

	Hosted again;
	const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
	Host::Journal journal{directory, again.Identity()};
	CHECK(journal.Head() == 1);
	journal.Recover(again.world);
	CHECK(again.world.Clock().Step() == 1);
	const Completed *outcome = again.requests.Outcome(kOperator, 1);
	REQUIRE(outcome != nullptr);
	CHECK(outcome->result == Result::Succeeded);
	CHECK(outcome->step == 0);
}


TEST_CASE("A batch missing, damaged or out of its chain, or a catalogue so, stops the start")
{
	const Scratch scratch;
	const Scratch elsewhere;
	{
		Hosted hosted;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, hosted.Identity()};
		journal.Advance(hosted.world, 1);
		journal.Flush();
		journal.Advance(hosted.world, 1);
		journal.Flush();
		const Host::WorldDirectory other = Host::OpenWorldDirectory(elsewhere.Root());
		const Host::Journal another{other, hosted.Identity()};
	}

	// Each fault is in the first batch or before it, so the world it is recovered into is still new.
	Hosted fresh;
	const std::string first = Jettison::Core::ReadTextFile(scratch.Batch(1));
	Damage(scratch.Batch(1));
	MANIFEST_CHECK_CONTAINS(Refusal(scratch, fresh), scratch.Batch(1).string() + " is damaged");
	Put(scratch.Batch(1), first.substr(0, first.size() - 1));
	MANIFEST_CHECK_CONTAINS(Refusal(scratch, fresh), scratch.Batch(1).string() + " is damaged");
	Put(scratch.Batch(1), "");
	MANIFEST_CHECK_CONTAINS(Refusal(scratch, fresh), "no such file is 0 bytes long");
	Put(scratch.Batch(1), Jettison::Core::ReadTextFile(scratch.Batch(2)));
	MANIFEST_CHECK_CONTAINS(Refusal(scratch, fresh), "the chain is broken");
	std::filesystem::remove(scratch.Batch(1));
	MANIFEST_CHECK_CONTAINS(Refusal(scratch, fresh), scratch.Batch(1).string() + " is missing");
	Put(scratch.Batch(1), first);

	const std::filesystem::path catalogue = scratch.Root() / "catalogue";
	const std::string named = Jettison::Core::ReadTextFile(catalogue);
	Put(catalogue, named.substr(0, named.size() / 2));
	MANIFEST_CHECK_CONTAINS(Refusal(scratch, fresh), catalogue.string() + " is damaged");
	Put(catalogue, Jettison::Core::ReadTextFile(elsewhere.Root() / "catalogue"));
	MANIFEST_CHECK_CONTAINS(Refusal(scratch, fresh), "is the catalogue of another world");

	// A world with no catalogue is not made again over its journal.
	std::filesystem::remove(catalogue);
	MANIFEST_CHECK_CONTAINS(Refusal(scratch, fresh), catalogue.string() + " is missing");
	CHECK(fresh.world.Clock().Step() == 0);

	Put(catalogue, named);
	CHECK(Refusal(scratch, fresh).empty());
	CHECK(fresh.world.Clock().Step() == 2);
}


TEST_CASE(
    "A clean stop runs what was queued in one last step and leaves a snapshot a start replays none "
    "after")
{
	const Scratch scratch;
	std::uint64_t hash = 0;
	{
		Hosted hosted;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, hosted.Identity()};
		journal.Advance(hosted.world, 10);

		// Admitted, and the server stopped before its step.
		REQUIRE(hosted.Provision("Ada").status == Receipt::Status::Queued);
		journal.Stop(hosted.world);
		CHECK(hosted.world.Clock().Step() == 11);
		const Completed *outcome = hosted.requests.Outcome(kOperator, 1);
		REQUIRE(outcome != nullptr);
		CHECK(outcome->result == Result::Succeeded);
		CHECK(outcome->step == 10);
		CHECK(journal.Head() == 1);
		CHECK(std::filesystem::exists(scratch.Snapshot(1)));
		hash = hosted.world.StateHash();

		// Stopped again with nothing since: nothing is written.
		const std::string catalogue = Jettison::Core::ReadTextFile(scratch.Root() / "catalogue");
		journal.Stop(hosted.world);
		CHECK(Jettison::Core::ReadTextFile(scratch.Root() / "catalogue") == catalogue);
	}

	// The start needs no batch: it loads the snapshot, which is of the last step.
	std::filesystem::remove(scratch.Batch(1));
	Hosted again;
	CHECK(Refusal(scratch, again).empty());
	CHECK(again.world.Clock().Step() == 11);
	CHECK(again.world.StateHash() == hash);
	CHECK(again.Provision("Ada", 1).status == Receipt::Status::Completed);
}


TEST_CASE("A backup is written with each snapshot, the newest kept, and one cut off is none and goes")
{
	const Scratch scratch;
	const std::filesystem::path backups = scratch.Elsewhere("backups");
	Hosted hosted;
	Disk disk;
	const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());

	// A flush every ten steps, a snapshot every forty and two backups kept.
	Host::Journal journal{directory, hosted.Identity(), {10, 40}, disk.Writer(), {backups, 2}};
	const std::string world = journal.World();
	REQUIRE(hosted.Provision("Ada").status == Receipt::Status::Queued);
	for (int advance = 0; advance < 26; ++advance)
		journal.Advance(hosted.world, 5);

	// Snapshots after batches 4, 8 and 12, and the last two backed up.
	CHECK_FALSE(std::filesystem::exists(Backup(backups, world, 1)));
	CHECK(std::filesystem::exists(Backup(backups, world, 2) / "catalogue"));
	CHECK(std::filesystem::exists(Backup(backups, world, 3) / "catalogue"));

	// The next, after batch 16: the batch, the catalogue, the snapshot and the catalogue again, then
	// the backup's identity, its snapshot and, failing, its catalogue. The world goes on.
	for (int advance = 0; advance < 5; ++advance)
		journal.Advance(hosted.world, 5);
	disk.failIn = 7;
	journal.Advance(hosted.world, 5);
	CHECK(journal.Head() == 16);
	CHECK(std::filesystem::exists(scratch.Snapshot(16)));
	CHECK(std::filesystem::exists(Backup(backups, world, 4) / "identity"));
	CHECK_FALSE(std::filesystem::exists(Backup(backups, world, 4) / "catalogue"));
	CHECK(std::filesystem::exists(Backup(backups, world, 2)));

	// The one after: the one cut off goes, and the oldest.
	for (int advance = 0; advance < 8; ++advance)
		journal.Advance(hosted.world, 5);
	CHECK(journal.Head() == 20);
	CHECK_FALSE(std::filesystem::exists(Backup(backups, world, 2)));
	CHECK(std::filesystem::exists(Backup(backups, world, 3) / "catalogue"));
	CHECK_FALSE(std::filesystem::exists(Backup(backups, world, 4)));
	CHECK(std::filesystem::exists(Backup(backups, world, 5) / "catalogue"));
}


TEST_CASE(
    "A world restored from an older backup makes its own beside the later ones, and keeps the newest")
{
	const Scratch scratch;
	const std::filesystem::path backups = scratch.Elsewhere("backups");
	const Host::Cadence cadence{10, 40};
	std::string world;
	const auto whole = [&](std::uint64_t number)
	{ return std::filesystem::exists(Backup(backups, world, number) / "catalogue"); };
	{
		Hosted hosted;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, hosted.Identity(), cadence, {}, {backups, 2}};
		world = journal.World();
		journal.Advance(hosted.world, 120);
		REQUIRE(whole(2));
		REQUIRE(whole(3));
	}
	Hosted again;
	const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Elsewhere("restored"));
	(void)Host::Restore(Backup(backups, world, 2), directory, again.Identity(), again.world);

	// Served with the backups kept, and come to batch 12 again, where its first backup fails at its
	// first write, after four flushes' files and the snapshot's: the one made at that batch before
	// the restore stands.
	Disk disk;
	Host::Journal journal{directory, again.Identity(), cadence, disk.Writer(), {backups, 2}};
	disk.failIn = 11;
	journal.Advance(again.world, 40);
	CHECK(journal.Head() == 12);
	CHECK(disk.failIn == 0);
	CHECK(whole(2));
	CHECK(whole(3));

	// Later ones take the place of the oldest made, whatever batch they are of.
	journal.Advance(again.world, 40);
	CHECK_FALSE(whole(2));
	CHECK(whole(3));
	CHECK_FALSE(std::filesystem::exists(Backup(backups, world, 4)));
	CHECK(whole(5));
	journal.Advance(again.world, 40);
	CHECK_FALSE(whole(3));
	CHECK(whole(5));
	CHECK(whole(6));
}


TEST_CASE("A backup that cannot be read is not taken for one cut off, and nothing is removed meanwhile")
{
	const Scratch scratch;
	const std::filesystem::path backups = scratch.Elsewhere("backups");
	Hosted hosted;
	const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
	Host::Journal journal{directory, hosted.Identity(), {10, 40}, {}, {backups, 2}};
	journal.Advance(hosted.world, 80);
	const std::filesystem::path unread = Backup(backups, journal.World(), 2);
	std::filesystem::permissions(unread, std::filesystem::perms::none);
	{
		const Jettison::Test::LogCapture log{"journal", Jettison::Core::Severity::Warning};
		journal.Advance(hosted.world, 40);
		REQUIRE(log.Messages().size() == 1);
		MANIFEST_CHECK_CONTAINS(log.Messages()[0], unread.string() + " cannot be read");
	}
	std::filesystem::permissions(unread, std::filesystem::perms::owner_all);
	for (const std::uint64_t number : {1U, 2U, 3U})
		CHECK(std::filesystem::exists(Backup(backups, journal.World(), number) / "catalogue"));

	// Read again, the oldest go with the next; one that will not go is reported and stays.
	const std::filesystem::path fixed = Backup(backups, journal.World(), 1);
	std::filesystem::permissions(
	    fixed, std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);
	{
		const Jettison::Test::LogCapture log{"journal", Jettison::Core::Severity::Warning};
		journal.Advance(hosted.world, 40);
		REQUIRE(log.Messages().size() == 1);
		MANIFEST_CHECK_CONTAINS(log.Messages()[0], fixed.string() + " was not removed");
	}
	std::filesystem::permissions(fixed, std::filesystem::perms::owner_all);
	CHECK_FALSE(std::filesystem::exists(unread));
}


TEST_CASE(
    "A snapshot cut off, or written and never named, is passed over for the one before it and its "
    "batches")
{
	// The second snapshot's writes: its world's last batch, the catalogue naming it, the snapshot,
	// then the catalogue naming that. The third and fourth fail, the fourth after it landed too.
	struct Interrupted
	{
		int failIn;
		bool afterWriting;
	};
	for (const Interrupted interrupted :
	     {Interrupted{3, false}, Interrupted{4, false}, Interrupted{4, true}})
	{
		CAPTURE(interrupted.failIn);
		CAPTURE(interrupted.afterWriting);
		const Scratch scratch;
		std::uint64_t hash = 0;
		{
			Hosted hosted;
			Disk disk;
			const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
			Host::Journal journal{directory, hosted.Identity(), {40, 40}, disk.Writer()};
			REQUIRE(hosted.Provision("Ada").status == Receipt::Status::Queued);
			journal.Advance(hosted.world, 40);
			REQUIRE(std::filesystem::exists(scratch.Snapshot(1)));
			disk.failIn = interrupted.failIn;
			disk.afterWriting = interrupted.afterWriting;
			CHECK_THROWS_AS(journal.Advance(hosted.world, 40), std::runtime_error);
			CHECK(journal.Head() == 2);
			hash = hosted.world.StateHash();
		}

		// Nothing a start needs was removed: the older snapshot and the batch after it.
		CHECK(std::filesystem::exists(scratch.Snapshot(1)));
		CHECK(std::filesystem::exists(scratch.Batch(2)));
		CHECK(std::filesystem::exists(scratch.Snapshot(2)) == (interrupted.failIn == 4));
		{
			Hosted again;
			const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
			Host::Journal journal{directory, again.Identity()};
			journal.Recover(again.world);
			CHECK(again.world.Clock().Step() == 80);
			CHECK(again.world.StateHash() == hash);

			// A stop writes the snapshot again, over one never named.
			journal.Stop(again.world);
		}
		Hosted last;
		CHECK(Refusal(scratch, last).empty());
		CHECK(last.world.StateHash() == hash);
	}
}


TEST_CASE("A backup restores into an empty directory, to its head, and is only read")
{
	const Scratch scratch;
	const std::filesystem::path backups = scratch.Elsewhere("backups");
	std::filesystem::path backup;
	std::uint64_t step = 0;
	std::uint64_t hash = 0;
	std::uint64_t head = 0;
	{
		Hosted hosted;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, hosted.Identity(), {10, 1'000'000}, {}, {backups}};
		REQUIRE(hosted.Provision("Ada").status == Receipt::Status::Queued);
		journal.Advance(hosted.world, 25);
		REQUIRE(hosted.Provision("Bea").status == Receipt::Status::Queued);
		journal.Stop(hosted.world);
		step = hosted.world.Clock().Step();
		hash = hosted.world.StateHash();
		head = journal.Head();
		backup = Backup(backups, journal.World(), 1);
	}
	const std::string catalogue = Jettison::Core::ReadTextFile(backup / "catalogue");
	const std::string snapshot =
	    Jettison::Core::ReadTextFile(backup / "snapshots" / std::format("{:020}", head));
	{
		Hosted again;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Elsewhere("restored"));
		Host::Journal journal = Host::Restore(backup, directory, again.Identity(), again.world);
		CHECK(journal.Head() == head);
		CHECK(again.world.Clock().Step() == step);
		CHECK(again.world.StateHash() == hash);

		// The retry history with it: a retry answered as before, not run again.
		CHECK(again.Provision("Ada", 1).status == Receipt::Status::Completed);
		CHECK(again.requests.NextSequence(kOperator) == 3);

		// And served on from there, and stopped.
		journal.Advance(again.world, 1);
		journal.Stop(again.world);
	}
	CHECK(Jettison::Core::ReadTextFile(backup / "catalogue") == catalogue);
	CHECK(Jettison::Core::ReadTextFile(backup / "snapshots" / std::format("{:020}", head)) == snapshot);

	// The restored world is one a server opens.
	{
		Hosted served;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Elsewhere("restored"));
		Host::Journal journal{directory, served.Identity()};
		journal.Recover(served.world);
		CHECK(served.world.Clock().Step() == step + 1);
	}

	Hosted fresh;
	MANIFEST_CHECK_CONTAINS(
	    RestoreRefusal(backup, scratch.Root(), fresh, fresh.Identity()),
	    "is not empty: a backup is restored only into an empty directory");
	const std::filesystem::path into = scratch.Elsewhere("refused");
	Host::Identity other = fresh.Identity();
	other.game += "x";
	MANIFEST_CHECK_CONTAINS(
	    RestoreRefusal(backup, into, fresh, other), "was made by another build or other content");
	CHECK(Empty(into));

	// Every file whole, but the snapshot a later one's, which is found only as the copy is recovered:
	// what was written goes again.
	const std::filesystem::path named = backup / "snapshots" / std::format("{:020}", head);
	std::filesystem::copy_file(
	    scratch.Elsewhere("restored") / "snapshots" / std::format("{:020}", head + 1), named,
	    std::filesystem::copy_options::overwrite_existing);
	MANIFEST_CHECK_CONTAINS(
	    RestoreRefusal(backup, into, fresh, fresh.Identity()),
	    "is not the snapshot the catalogue names");
	CHECK(Empty(into));
	CHECK(fresh.world.Clock().Step() == 0);

	// So the backup as it was goes into the same directory.
	Put(named, snapshot);
	Hosted whole;
	CHECK(RestoreRefusal(backup, into, whole, whole.Identity()).empty());
	CHECK(whole.world.StateHash() == hash);

	// Found damaged before anything is written: into a directory that takes no file, the refusal is
	// the damage and not the write.
	Damage(named);
	std::filesystem::remove_all(into);
	std::filesystem::create_directory(into);
	Put(into / Host::kLockName, "");
	std::filesystem::permissions(
	    into, std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec);
	MANIFEST_CHECK_CONTAINS(RestoreRefusal(backup, into, fresh, fresh.Identity()), "is damaged");
	std::filesystem::permissions(into, std::filesystem::perms::owner_all);
}


TEST_CASE("A save larger than a snapshot may be is not written, and the journal keeps the world")
{
	const Scratch scratch;
	{
		Hosted hosted;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, hosted.Identity(), {10, 40}, {}, {{}, 1, 1024}};
		journal.Advance(hosted.world, 30);
		try
		{
			journal.Advance(hosted.world, 10);
			FAIL("a snapshot larger than the storage allows was written");
		}
		catch (const std::runtime_error &error)
		{
			MANIFEST_CHECK_CONTAINS(error.what(), "more than a snapshot may be (1024 bytes");
		}
		CHECK(journal.Head() == 4);
		CHECK_FALSE(std::filesystem::exists(scratch.Snapshot(4)));
	}
	Hosted again;
	CHECK(Refusal(scratch, again).empty());
	CHECK(again.world.Clock().Step() == 40);
}


TEST_CASE("Backups within the world's directory are refused before the world is made")
{
	const Scratch scratch;
	Hosted hosted;
	const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
	for (const std::filesystem::path &backups :
	     {scratch.Root() / "backups", std::filesystem::path{scratch.Root().string() + "/"}})
	{
		try
		{
			const Host::Journal journal{directory, hosted.Identity(), {}, {}, {backups}};
			FAIL("backups within the world were taken");
		}
		catch (const std::runtime_error &error)
		{
			MANIFEST_CHECK_CONTAINS(error.what(), "are within the world at");
		}
	}
	CHECK(Empty(scratch.Root()));
}


TEST_CASE(
    "A world within its backups is refused, and backups led into the world by a symlink after "
    "a directory made on the way")
{
	const Scratch scratch;
	Hosted hosted;
	{
		// A backup named as this world's directory is would be removed and written over it.
		const std::filesystem::path backups = scratch.Elsewhere("backups");
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(backups / "world.1");
		CHECK_THROWS_WITH_AS(
		    (Host::Journal{directory, hosted.Identity(), {}, {}, {backups}}),
		    doctest::Contains("is within the backups at"), std::runtime_error);
	}

	// "missing" is not there to be resolved until it is made, and the link after it is the world.
	const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
	std::filesystem::create_directory_symlink(scratch.Root(), scratch.Elsewhere("link"));
	const std::filesystem::path backups = scratch.Elsewhere("missing") / ".." / "link" / "backups";
	CHECK_THROWS_WITH_AS(
	    (Host::Journal{directory, hosted.Identity(), {}, {}, {backups}}),
	    doctest::Contains("are within the world at"), std::runtime_error);
	CHECK_FALSE(std::filesystem::exists(scratch.Root() / "identity"));
}


TEST_CASE(
    "Written beside the steps, a world's files are the ones written on them, byte for byte and in "
    "order")
{
	const Scratch scratch;
	const std::filesystem::path made = scratch.Elsewhere("made");
	{
		const Hosted hosted;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(made);
		const Host::Journal journal{directory, hosted.Identity()};
	}

	// The one world, its identity drawn once, run twice from its start.
	struct Run
	{
		std::vector<std::string> order;
		std::map<std::string, std::string> files;
		std::uint64_t hash{0};
	};
	const auto run = [&](const std::string &name, bool beside)
	{
		const std::filesystem::path root = scratch.Elsewhere(name);
		std::filesystem::create_directory(root);
		std::filesystem::copy(made, root / "world", std::filesystem::copy_options::recursive);
		Run result;
		Hosted hosted;
		{
			const Host::WorldDirectory directory = Host::OpenWorldDirectory(root / "world");
			Host::Storage storage = Beside(root / "backups");
			storage.beside = beside;
			Host::Journal journal{
			    directory,
			    hosted.Identity(),
			    {10, 40},
			    [&](const std::filesystem::path &path, std::span<const std::byte> bytes)
			    {
				    result.order.push_back(path.lexically_relative(root).string());
				    Jettison::Core::WriteFileDurably(path, bytes);
			    },
			    storage};
			journal.Recover(hosted.world);
			for (const std::string principal : {"Ada", "Bea", "Ada"})
			{
				REQUIRE(hosted.Provision(principal).status == Receipt::Status::Queued);
				journal.Advance(hosted.world, 45);
			}
			journal.Stop(hosted.world);
			CHECK(journal.Head() == 14);
			CHECK(journal.Step() == 135);
		}
		result.files = Contents(root);
		result.hash = hosted.world.StateHash();
		return result;
	};
	const Run on = run("on", false);
	const Run beside = run("beside", true);
	CHECK(beside.order == on.order);
	CHECK(beside.files == on.files);
	CHECK(beside.hash == on.hash);
}


TEST_CASE("A crash between any two writes beside the steps leaves a world a start recovers as it ran")
{
	const Scratch scratch;
	std::map<std::uint64_t, std::uint64_t> hashes;
	int writes = 0;
	{
		Hosted hosted;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());

		// The world as each write leaves it: what a crash before the next would.
		const auto copying = [&](const std::filesystem::path &path, std::span<const std::byte> bytes)
		{
			Jettison::Core::WriteFileDurably(path, bytes);
			std::filesystem::copy(
			    scratch.Root(), scratch.Elsewhere(std::format("crash-{}", ++writes)),
			    std::filesystem::copy_options::recursive);
		};
		Host::Journal journal{directory, hosted.Identity(), {10, 20}, copying, Beside()};
		hashes[0] = hosted.world.StateHash();
		REQUIRE(hosted.Provision("Ada").status == Receipt::Status::Queued);
		for (int flush = 0; flush < 6; ++flush)
		{
			journal.Advance(hosted.world, 10);
			hashes[hosted.world.Clock().Step()] = hosted.world.StateHash();
		}
	}

	// The opening's two, six flushes' and three snapshots'.
	REQUIRE(writes == 20);
	std::uint64_t last = 0;
	for (int crash = 2; crash <= writes; ++crash)
	{
		CAPTURE(crash);
		Hosted again;
		const Host::WorldDirectory directory =
		    Host::OpenWorldDirectory(scratch.Elsewhere(std::format("crash-{}", crash)));
		Host::Journal journal{directory, again.Identity(), {10, 20}, {}, Beside()};
		journal.Recover(again.world);
		const std::uint64_t step = again.world.Clock().Step();
		CHECK(step >= last);
		CHECK(step == journal.Step());
		REQUIRE(hashes.contains(step));
		CHECK(again.world.StateHash() == hashes[step]);
		CHECK((again.requests.Outcome(kOperator, 1) != nullptr) == (step > 0));
		last = step;
	}
	CHECK(last == 60);
}


TEST_CASE(
    "A slow disk holds no step until the world is a second past a flush interval, and loses nothing")
{
	const Scratch scratch;
	Gate gate;
	std::uint64_t hash = 0;
	{
		Hosted hosted;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, hosted.Identity(), {100, 1'000'000}, gate.Writer(), Beside()};
		gate.open = false;
		CHECK(hosted.Provision("Ada").status == Receipt::Status::Queued);
		journal.Advance(hosted.world, 100);

		// Handed over and not on the disk: the world and its answers run on, and the head does not.
		journal.Advance(hosted.world, 60);
		CHECK(hosted.requests.Outcome(kOperator, 1) != nullptr);
		CHECK(journal.Head() == 0);
		CHECK(journal.Step() == 0);
		gate.HoldsUp([&] { journal.Advance(hosted.world, 1); });
		CHECK(journal.Head() == 1);
		CHECK(journal.Step() == 100);
		CHECK(journal.TakeCosts().longestWrite >= std::chrono::milliseconds{20});

		// A flush and the one after it wait; a third waits for them.
		gate.open = false;
		journal.Flush();
		journal.Advance(hosted.world, 1);
		journal.Flush();
		journal.Advance(hosted.world, 1);
		CHECK(journal.Head() == 1);
		gate.HoldsUp([&] { journal.Flush(); });
		CHECK(journal.Head() == 3);
		hash = hosted.world.StateHash();
	}
	Hosted again;
	CHECK(Refusal(scratch, again).empty());
	CHECK(again.world.Clock().Step() == 163);
	CHECK(again.world.StateHash() == hash);
}


TEST_CASE("A write that fails beside the steps throws from the next call, and none after it is made")
{
	// Of a flush, its batch or the catalogue naming it, or the catalogue once it is in place.
	struct Failing
	{
		int failIn;
		bool afterWriting;
	};
	for (const Failing failing : {Failing{1, false}, Failing{2, false}, Failing{2, true}})
	{
		CAPTURE(failing.failIn);
		CAPTURE(failing.afterWriting);
		const Scratch scratch;
		{
			Hosted hosted;
			Disk disk;
			Gate gate;
			const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
			Host::Journal journal{
			    directory, hosted.Identity(), {}, gate.Writer(disk.Writer()), Beside()};
			disk.failIn = failing.failIn;
			disk.afterWriting = failing.afterWriting;
			gate.open = false;
			CHECK(hosted.Provision("Ada").status == Receipt::Status::Queued);
			journal.Advance(hosted.world, 1);
			journal.Flush();

			// Handed over before the first is known to have failed.
			journal.Advance(hosted.world, 1);
			journal.Flush();
			gate.Open();
			CHECK_THROWS_WITH_AS(
			    journal.Stop(hosted.world), "no space left on device", std::runtime_error);
			CHECK(journal.Head() == 0);
			CHECK_THROWS_AS(journal.Flush(), std::logic_error);
			CHECK_THROWS_AS(journal.Advance(hosted.world, 1), std::logic_error);
			CHECK_THROWS_AS(journal.Stop(hosted.world), std::logic_error);
		}
		CHECK_FALSE(std::filesystem::exists(scratch.Batch(2)));
		CHECK(std::filesystem::exists(scratch.Batch(1)) == (failing.failIn == 2));
		Hosted again;
		CHECK(Refusal(scratch, again).empty());
		CHECK(again.world.Clock().Step() == (failing.afterWriting ? 1 : 0));
	}
}


TEST_CASE(
    "What is handed over is written before a stop returns or a journal goes, or its failure logged")
{
	const Scratch scratch;
	Gate gate;
	Hosted hosted;
	const Host::Cadence cadence{10, 1'000'000};
	{
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{
		    directory, hosted.Identity(), cadence, gate.Writer(), Beside(scratch.Elsewhere("backups"))};
		gate.open = false;
		journal.Advance(hosted.world, 10);
		gate.HoldsUp([&] { journal.Stop(hosted.world); });
		CHECK(journal.Head() == 1);
		CHECK(std::filesystem::exists(scratch.Snapshot(1)));
		CHECK(
		    std::filesystem::exists(
		        Backup(scratch.Elsewhere("backups"), journal.World(), 1) / "catalogue"));

		// The server leaving by another's exception: the journal goes with a flush handed over.
		gate.open = false;
		journal.Advance(hosted.world, 10);
		gate.Open();
	}
	const Jettison::Test::LogCapture log{"journal", Jettison::Core::Severity::Error};
	{
		Hosted again;
		Disk disk;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, again.Identity(), cadence, disk.Writer(), Beside()};
		CHECK(journal.Head() == 2);
		journal.Recover(again.world);
		CHECK(again.world.StateHash() == hosted.world.StateHash());
		CHECK(log.Messages().empty());
		disk.failIn = 1;
		journal.Advance(again.world, 10);
	}
	REQUIRE(log.Messages().size() == 1);
	MANIFEST_CHECK_CONTAINS(log.Messages()[0], "was not all written: no space left on device");
}


#ifdef MANIFEST_HOST_KEEPER
// The storage of a world whose scripts keep keys: the session's.
Host::Storage Scripted(Jettison::Host::Session &session)
{
	Host::Storage storage;
	storage.pScripts = &session.Scripts();
	return storage;
}


// A mod's script runs in the server's session (Host::Start) and keeps a number by key, which the
// snapshot of a clean stop holds and a start's recovery gives back to the script.
TEST_CASE("A mod's script runs in the server's session, and what it keeps outlives a stop and a start")
{
	const Scratch scratch;
	const std::filesystem::path overlay = scratch.Elsewhere("keeper");
	std::filesystem::create_directories(overlay);
	std::filesystem::copy(
	    std::filesystem::path{MANIFEST_HOST_OVERLAYS} / "keeper", overlay,
	    std::filesystem::copy_options::recursive);
	std::filesystem::create_directories(overlay / "scripts");
	std::filesystem::copy_file(MANIFEST_HOST_KEEPER, overlay / "scripts/keeper.wasm");
	const auto start = [&overlay]
	{ return Host::Start({MANIFEST_MOD_DIRECTORY, {overlay}, "trading"}); };
	const auto recall = [](Jettison::Host::Session &session)
	{ return session.Scripts().Call("keeper", "recall", {}); };
	const std::vector<std::int32_t> none{-1};
	const std::vector<std::int32_t> seven{7};
	{
		const Jettison::Test::LogCapture log{"script", Jettison::Core::Severity::Warning};
		const std::unique_ptr<Jettison::Host::Session> pSession = start();
		REQUIRE(pSession->Scripts().Scripts().size() == 1);

		// Built against this build's bindings, so it carries their layouts and loads unwarned.
		const std::string bindings = pSession->Scripts().WriteRustModule();
		if (Jettison::Core::ReadTextFile(
		        std::filesystem::path{MANIFEST_HOST_SCRIPTS} / "jettison_script.rs") != bindings)
		{
			const std::filesystem::path written =
			    std::filesystem::path{MANIFEST_HOST_SCRIPT_OUTPUT} / "jettison_script.rs";
			std::ofstream{written, std::ios::binary} << bindings;
			FAIL_CHECK(
			    "tests/scripts/jettison_script.rs is not what this build's types make; what they make "
			    "is at ",
			    written.string());
		}
		CHECK(log.Messages().empty());
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, Host::RunningIdentity(*pSession), {}, {}, Scripted(*pSession)};
		journal.Recover(pSession->World());
		CHECK(recall(*pSession) == none);
		CHECK(pSession->Scripts().Call("keeper", "remember", seven));
		journal.Advance(pSession->World(), 1);
		journal.Stop(pSession->World());
	}

	const std::unique_ptr<Jettison::Host::Session> pSession = start();
	CHECK(recall(*pSession) == none);
	const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
	Host::Journal journal{directory, Host::RunningIdentity(*pSession), {}, {}, Scripted(*pSession)};
	journal.Recover(pSession->World());
	CHECK(recall(*pSession) == seven);
	CHECK(pSession->World().Clock().Step() == 1);

	// What a script keeps of the events a snapshot covers is in that snapshot, one due on the way and
	// a stop's alike: no replay raises them again.
	const auto provision = [&](const std::string &principal)
	{
		Manifest::Command::Requests &requests = Host::HostedServices(*pSession).requests;
		CHECK(
		    requests
		        .Submit(
		            pSession->World(), kOperator, Company::kProvision, Company::kVersion,
		            Company::Provision{principal, principal, principal + " Freight", "Kestrel"})
		        .receipt.status == Receipt::Status::Queued);
	};
	int raised = 0;
	const auto count = [&]
	{
		raised += static_cast<int>(pSession->World().Events().Take().size());
		CHECK(pSession->Scripts().Call("keeper", "remember", std::vector<std::int32_t>{raised}));
	};
	const auto kept = [&]
	{
		const std::unique_ptr<Jettison::Host::Session> pNext = start();
		std::filesystem::remove_all(scratch.Elsewhere("copy"));
		std::filesystem::copy(
		    scratch.Root(), scratch.Elsewhere("copy"), std::filesystem::copy_options::recursive);
		const Host::WorldDirectory copied = Host::OpenWorldDirectory(scratch.Elsewhere("copy"));
		Host::Journal next{copied, Host::RunningIdentity(*pNext), {}, {}, Scripted(*pNext)};
		next.Recover(pNext->World());
		return recall(*pNext);
	};
	Host::Journal served{
	    directory, Host::RunningIdentity(*pSession), {10, 10}, {}, Scripted(*pSession)};
	served.Recover(pSession->World());
	provision("Ada");
	served.Advance(pSession->World(), 10, {}, count);
	CHECK(raised > 0);
	CHECK(kept() == std::vector<std::int32_t>{raised});
	const int before = raised;
	provision("Bea");
	served.Stop(pSession->World(), count);
	CHECK(raised > before);
	CHECK(kept() == std::vector<std::int32_t>{raised});
}
#endif


TEST_CASE("A frontier system generated as the map crowds is recovered from the journal as it ran")
{
	const Scratch scratch;

	// A flush and a snapshot only when asked for.
	const Host::Cadence cadence{
	    std::numeric_limits<std::uint64_t>::max() / 2, std::numeric_limits<std::uint64_t>::max() / 2};
	const std::uint64_t frame = Jettison::Sim::FrameId("SystemFrontier1");
	std::uint64_t hash = 0;
	Manifest::Space::GeneratedSystem generated;
	{
		Hosted hosted;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, hosted.Identity(), cadence};

		// Three ships for the trading world's 172,000 people, fewer than the frontier's for each ship:
		// through its interval, a system is generated as its last step runs.
		for (const std::string name : {"Ada", "Bea", "Cyd"})
			REQUIRE(hosted.Provision(name).status == Receipt::Status::Queued);
		const Manifest::Content::ContentSet &content =
		    Host::HostedServices(*hosted.pSession).fleet.Content();
		journal.Advance(
		    hosted.world,
		    Manifest::World::PeriodsOf(hosted.world.FixedStep(), content.tuning.economy.intervalSeconds)
		            .daySteps *
		        content.tuning.frontier.intervalDays);
		const auto *pGenerated = Manifest::Space::GeneratedOf(hosted.world.Registry(), frame);
		REQUIRE(pGenerated);
		generated = *pGenerated;
		journal.Flush();
		hash = hosted.world.StateHash();
	}

	// Recovered after the crash, the replay generates it again, as it was.
	Hosted again;
	const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
	Host::Journal journal{directory, again.Identity(), cadence};
	journal.Recover(again.world);
	CHECK(again.world.StateHash() == hash);
	const auto *pRecovered = Manifest::Space::GeneratedOf(again.world.Registry(), frame);
	REQUIRE(pRecovered);
	CHECK(*pRecovered == generated);
}


TEST_CASE("The regions a world is launched with are recovered from its journal as they were made")
{
	const Scratch scratch;
	constexpr std::uint32_t kLaunched = 5;
	std::uint64_t hash = 0;
	std::size_t regions = 0;
	{
		Hosted hosted;
		regions = hosted.world.Registry().view<const Manifest::World::Region>().size() + kLaunched;
		const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
		Host::Journal journal{directory, hosted.Identity()};
		REQUIRE(
		    hosted.requests
		        .Submit(
		            hosted.world, kOperator, Company::kLaunchRegions, Company::kVersion,
		            Company::LaunchRegions{kLaunched})
		        .receipt.status == Receipt::Status::Queued);
		journal.Advance(hosted.world, 1);
		CHECK(hosted.world.Registry().view<const Manifest::World::Region>().size() == regions);
		journal.Flush();
		hash = hosted.world.StateHash();
	}

	Hosted again;
	const Host::WorldDirectory directory = Host::OpenWorldDirectory(scratch.Root());
	Host::Journal journal{directory, again.Identity()};
	journal.Recover(again.world);
	CHECK(again.world.StateHash() == hash);
	CHECK(again.world.Registry().view<const Manifest::World::Region>().size() == regions);
}
