#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <utility>

#include <manifest/world/Identities.h>

namespace Manifest::World
{
// What a module works out from its world's content: made as this is, which throws what making it does,
// and again once the content has grown or a save is loaded (Identities::ContentVersion), as it is next
// asked for. Copies share the one value. Asked for by systems, which may run side by side
// (Jettison::Sim::SimWorld::SetParallelSystems): the first to ask after the content grew makes it, the
// others wait for it. Never inside a pass shared over threads, and the reference it gives is good
// until the content next grows, which no system run beside others does.
template <typename T> class FromContent
{
  public:
	// The identities, and whatever make reaches, outlive it.
	FromContent(const Identities &identities, std::function<T()> make)
	    : m_made{std::make_shared<Made>(identities, std::move(make))}
	{
		(void)**this;
	}

	const T &operator*() const
	{
		Made &made = *m_made;
		const std::uint64_t current = made.identities.ContentVersion();
		if (made.version.load(std::memory_order_acquire) != current)
		{
			const std::scoped_lock lock{made.making};
			if (made.version.load(std::memory_order_relaxed) != current)
			{
				made.value = std::make_unique<const T>(made.make());
				made.version.store(current, std::memory_order_release);
			}
		}
		return *made.value;
	}

	const T *operator->() const
	{
		return &**this;
	}

  private:
	static constexpr std::uint64_t kNone = std::numeric_limits<std::uint64_t>::max();

	struct Made
	{
		const Identities &identities;
		std::function<T()> make;
		std::unique_ptr<const T> value{};

		// The content version value was made at; none before the first.
		std::atomic<std::uint64_t> version{kNone};
		std::mutex making{};
	};

	std::shared_ptr<Made> m_made;
};
} // namespace Manifest::World
