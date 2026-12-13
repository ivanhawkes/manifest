#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <utility>

#include <manifest/world/Identities.h>

namespace Manifest::World
{
// What a module works out from its world's content: made as this is, which throws what making it does,
// and again once the content has grown or a save is loaded (Identities::ContentVersion), as it is next
// asked for. Copies share the one value. Asked for on the stepping thread alone, outside any pass
// shared over threads, and the reference it gives is good until the content next grows.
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
		if (!made.value || made.version != made.identities.ContentVersion())
		{
			made.value = std::make_unique<const T>(made.make());
			made.version = made.identities.ContentVersion();
		}
		return *made.value;
	}

	const T *operator->() const
	{
		return &**this;
	}

  private:
	struct Made
	{
		const Identities &identities;
		std::function<T()> make;
		std::unique_ptr<const T> value{};
		std::uint64_t version{0};
	};

	std::shared_ptr<Made> m_made;
};
} // namespace Manifest::World
