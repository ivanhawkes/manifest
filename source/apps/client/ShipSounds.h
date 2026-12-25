#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <entt/entt.hpp>
#include <glm/vec3.hpp>

#include <jettison/physics/Flight.h>

namespace Jettison::Physics
{
class PhysicsWorld;
}

namespace Manifest::Client
{
struct HelmReadout;

// What there is to hear of the ship flown this frame: all that ShipSounds plays from. Nothing outside
// the ship has a place in it, since nothing there has a way to the pilot.
struct ShipNoise
{
	// What its thrusters fire (Travel::Fired).
	Jettison::Physics::Thrust thrust;
	bool powered{false};

	// Whether a pad's clamps hold it, or are closing on it.
	bool clamped{false};

	// How fast its hull met what it has come to touch since the last frame, in metres a second.
	double knock{0.0};

	// Whether its landing gear is on its way out or up.
	bool gearMoving{false};

	// The warnings up that sound (ReadWarnings), by name.
	std::vector<std::string> warnings;

	// Whether the docks fly it in, and have it all but down.
	bool docksLand{false};

	// Not the ship last listened to, so what holds it is not news.
	bool taken{false};
};

// The sounds of the ship flown as its pilot hears them (docs/client.md, "The ship's sounds"): through
// its hull, dulled, or in its cabin's air. It is the only thing in the client that plays a ship's
// sound. Each is an entity's in the scene (Jettison::Audio::DrivenSoundComponent, SoundComponent) that
// stands where the camera is, so every view hears what the seat does, with no side to it and no
// distance.
class ShipSounds
{
  public:
	// What there is to hear of the ship in the world of that physics, once a frame: what it touches and
	// how it is held are told against the frame before.
	ShipNoise Listen(
	    const entt::registry &world, const Jettison::Physics::PhysicsWorld &physics, entt::entity ship,
	    const HelmReadout &helm);

	// Once a frame, the cameras moved and before the shell's audio.update: the sounds brought to the
	// noise, none for no ship flown, whose last blows are heard out. One the docks flew in till then is
	// down, and its pad's clamps are heard to close, though its pilot has no helm by then.
	void Update(
	    entt::registry &scene, const glm::dvec3 &listener, const std::optional<ShipNoise> &noise,
	    double seconds);

	// The scene its sounds are in is going, and they with it.
	void Forget();

  private:
	enum class Loop : std::uint8_t
	{
		Drive,
		Burn,
		Thrusters,
		Hum,
		Gear
	};
	static constexpr std::size_t kLoops = 5;
	enum class Blow : std::uint8_t
	{
		Valve,
		ClampsClose,
		ClampsOpen,
		Knock,
		Warning,
		GearHome
	};

	void Start(entt::registry &scene);

	// The sounds that go on brought to the noise, and what it has that is new struck.
	void Follow(entt::registry &scene, const ShipNoise &noise, double seconds);

	// The blow heard at the share of its volume, unless one as loud is still to be heard.
	void Strike(entt::registry &scene, Blow blow, double share = 1.0);

	// The sounds that go on, null before they are made, and those that end by themselves.
	std::array<entt::entity, kLoops> m_loops{
	    entt::null, entt::null, entt::null, entt::null, entt::null};
	std::vector<entt::entity> m_blows;

	// What its thrusters have fired of late, each way against its opposite.
	Jettison::Physics::Thrust m_push;

	// How far a gentle burn has settled, 0 to 1; whether the thrusters have been still since their
	// valve was last heard; the seconds until clamps closing are home, and until the sounds of a ship
	// left go; and what was held and warned of a frame ago.
	double m_settled{0.0};
	bool m_still{true};
	std::optional<double> m_closing;
	std::optional<double> m_leaving;
	bool m_clamped{false};
	bool m_docksLand{false};
	bool m_gearMoving{false};
	std::vector<std::string> m_warnings;

	// The ship as last listened to.
	struct Heard
	{
		entt::entity ship{entt::null};
		glm::dvec3 velocity{0.0};
		bool clamped{false};
		std::vector<entt::entity> touching;
	};
	Heard m_heard;
};
} // namespace Manifest::Client
