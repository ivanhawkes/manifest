#include "ShipSounds.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <jettison/audio/DrivenSounds.h>
#include <jettison/audio/SoundSources.h>
#include <jettison/dock/Docks.h>
#include <jettison/physics/Components.h>
#include <jettison/physics/PhysicsWorld.h>
#include <jettison/scene/Components.h>

#include <manifest/client/CabinPages.h>
#include <manifest/client/HelmReadout.h>
#include <manifest/travel/Travel.h>

#include "StationView.h"
#include "Thrusters.h"

namespace Manifest::Client
{
namespace
{
namespace Audio = Jettison::Audio;
namespace Dock = Jettison::Dock;
namespace Physics = Jettison::Physics;
namespace Scene = Jettison::Scene;

// How a sound comes to the pilot. There is no third: a radio's will be the voice bus's, when there is
// one.
enum class Way : std::uint8_t
{
	Hull,
	Air
};

// What the hull takes off what comes through it (AudioSystem::SetMuffle): a low-pass at about 1.5 kHz
// and 7 dB.
constexpr float kHullMuffle = 0.9f;

float MuffleOf(Way way)
{
	return way == Way::Hull ? kHullMuffle : 0.0f;
}


// The definitions of the sounds that go on (defs/driven-sounds), in ShipSounds::Loop's order.
struct Loops
{
	std::string_view sound;
	Way way;
};
constexpr std::array kLoopSounds{
    Loops{"hull-drive", Way::Hull}, Loops{"hull-burn", Way::Hull}, Loops{"hull-thrusters", Way::Hull},
    Loops{"cabin-hum", Way::Air}, Loops{"hull-gear", Way::Hull}};

// The sounds heard once, in ShipSounds::Blow's order, each at its loudest.
struct Blows
{
	std::string_view sound;
	Way way;
	float volume;
};
constexpr std::array kBlowSounds{
    Blows{"audio/hull-thruster-valve.wav", Way::Hull, 0.25f},
    Blows{"audio/hull-clamps-close.wav", Way::Hull, 0.5f},
    Blows{"audio/hull-clamps-open.wav", Way::Hull, 0.45f},
    Blows{"audio/hull-knock.wav", Way::Hull, 0.9f},
    Blows{"audio/cabin-warning.wav", Way::Air, 0.12f},
    Blows{"audio/hull-gear-home.wav", Way::Hull, 0.4f}};

// The share of the main drive's thrust from which a burn is a hard one.
constexpr double kHardBurn = 0.5;

// How long a gentle burn takes to settle and how quickly anything else stirs it, in seconds, and what
// is left of its volume then.
constexpr double kSettleSeconds = 40.0;
constexpr double kStirSeconds = 3.0;
constexpr double kSettledVolume = 0.5;

// How long the sounds that go on have to fall silent as the pilot leaves the ship, over the 50 ms a
// volume eases for.
constexpr double kLeaveSeconds = 0.1;

// How long a push takes to be felt, in seconds: the docks' steering turns a ship by full thrust one way
// and the other step by step, which comes to nothing, and is not heard. And the least of a thruster's
// thrust that is, over what is left of that.
constexpr double kPushSeconds = 0.1;
constexpr double kLeastJet = 0.1;

// The thrust at which a thruster's valve is heard to open, over what holding a ship steady takes.
constexpr double kValveThrust = 0.15;

// The slowest meeting that is heard, over what a hull at rest on a deck shifts by, and one as loud as
// any, in metres a second.
constexpr double kLeastKnock = 0.05;
constexpr double kFullKnock = 8.0;

// How near its pad a ship the docks fly in is as good as down, in metres: they clamp it from a little
// over one.
constexpr double kAllButDown = 2.0;

// The warnings that are the pilot's own doing, and so are not sounded.
constexpr std::array<std::string_view, 2> kUnsounded{"docks", "assist"};

// Loudness goes by about the root of a share, so half a thrust is heard as more than half as loud.
double LoudnessOf(double share)
{
	return std::sqrt(std::clamp(share, 0.0, 1.0));
}


// The share of the way from the least to all of a thrust, 0 under it.
double Over(double least, double share)
{
	return std::max((share - least) / (1.0 - least), 0.0);
}


void Place(entt::registry &scene, entt::entity entity, const glm::dvec3 &listener)
{
	scene.get<Scene::WorldTransformComponent>(entity).matrix[3] = glm::dvec4{listener, 1.0};
}


entt::entity MakeSource(entt::registry &scene)
{
	const entt::entity source = scene.create();
	scene.emplace<Scene::BuiltComponent>(source);
	scene.emplace<Scene::WorldTransformComponent>(source);
	return source;
}
} // namespace


ShipNoise ShipSounds::Listen(
    const entt::registry &world, const Physics::PhysicsWorld &physics, entt::entity ship,
    const HelmReadout &helm)
{
	ShipNoise noise;
	noise.thrust = Manifest::Travel::Fired(world, ship);

	// The magazine feeds what makes its power as it does its drive: the game has no other.
	noise.powered = helm.pellets > 0;
	noise.gearMoving = helm.gear == "moving";
	noise.docksLand = helm.autoDocking && helm.distance < kAllButDown;
	const auto *docking = world.try_get<Dock::Docking>(ship);
	noise.clamped = docking != nullptr && docking->stage == Dock::Stage::Docked;
	for (const CabinWarning &warning : ReadWarnings(helm))
		if (std::ranges::find(kUnsounded, warning.name) == kUnsounded.end())
			noise.warnings.push_back(warning.name);

	const auto *velocity = world.try_get<Physics::Velocity>(ship);
	Heard now{
	    ship, velocity != nullptr ? glm::dvec3{velocity->linear} : glm::dvec3{0.0}, noise.clamped,
	    physics.Touching(ship)};
	std::erase_if(
	    now.touching,
	    [&world](entt::entity other)
	    {
		    const auto *body = world.try_get<Physics::Body>(other);
		    return body == nullptr || body->sensor;
	    });
	noise.taken = ship != m_heard.ship;
	if (!noise.taken)
	{
		// The clamps take a ship from a little over its pad, to the pad's own speed.
		const double jolt = glm::distance(now.velocity, m_heard.velocity);
		if (now.clamped && !m_heard.clamped)
			noise.knock = jolt;
		for (const entt::entity other : now.touching)
		{
			if (std::ranges::binary_search(m_heard.touching, other))
				continue;

			// The last step's contacts say how fast they met. One of a step before it, in a frame of
			// several, is judged by what it did to the ship.
			const auto met = std::ranges::find_if(
			    physics.Contacts(),
			    [&](const Physics::ContactEvent &contact)
			    {
				    return contact.phase == Physics::ContactPhase::Began &&
				           ((contact.first == ship && contact.second == other) ||
				            (contact.first == other && contact.second == ship));
			    });
			noise.knock =
			    std::max(noise.knock, met != physics.Contacts().end() ? double{met->speed} : jolt);
		}
	}
	m_heard = std::move(now);
	return noise;
}


void ShipSounds::Update(
    entt::registry &scene, const glm::dvec3 &listener, const std::optional<ShipNoise> &noise,
    double seconds)
{
	if (noise)
		Follow(scene, *noise, seconds);
	else if (m_leaving && (*m_leaving -= seconds) <= 0.0)
	{
		for (entt::entity &each : m_loops)
			scene.destroy(std::exchange(each, entt::null));
		m_leaving.reset();
	}
	else if (m_loops.front() != entt::null && !m_leaving)
	{
		// Quiet before they go, since one taken away fades from where it last was as the camera leaves
		// it.
		for (const entt::entity each : m_loops)
			scene.get<Audio::DrivenSoundComponent>(each).volume = 0.0f;
		m_leaving = kLeaveSeconds;
		if (std::exchange(m_docksLand, false))
			m_closing = kClampCloseSeconds;
		m_settled = 0.0;
		m_still = true;
		m_warnings.clear();
		m_gearMoving = false;
		m_heard = {};
	}

	// Heard from when the jaws are on the hull.
	if (m_closing && (*m_closing -= seconds) <= 0.0)
	{
		m_closing.reset();
		Strike(scene, Blow::ClampsClose);
	}

	// The shell takes a blow's sound off as it ends.
	std::erase_if(
	    m_blows,
	    [&scene](entt::entity blow)
	    {
		    if (scene.all_of<Audio::SoundComponent>(blow))
			    return false;
		    scene.destroy(blow);
		    return true;
	    });
	for (const entt::entity each : m_loops)
		if (each != entt::null)
			Place(scene, each, listener);
	for (const entt::entity each : m_blows)
		Place(scene, each, listener);
}


void ShipSounds::Follow(entt::registry &scene, const ShipNoise &noise, double seconds)
{
	if (m_loops.front() == entt::null)
		Start(scene);
	if (std::exchange(m_leaving, std::nullopt))
		for (const entt::entity each : m_loops)
			scene.get<Audio::DrivenSoundComponent>(each).volume = 1.0f;
	if (noise.taken)
	{
		m_clamped = noise.clamped;
		m_gearMoving = noise.gearMoving;
		m_closing.reset();
		m_push = {};
	}
	const auto felt = static_cast<float>(1.0 - std::exp(-seconds / kPushSeconds));
	m_push.linear += (noise.thrust.linear - m_push.linear) * felt;
	m_push.angular += (noise.thrust.angular - m_push.angular) * felt;
	m_docksLand = noise.docksLand;

	const auto loop = [&](Loop which) -> Audio::DrivenSoundComponent &
	{ return scene.get<Audio::DrivenSoundComponent>(m_loops.at(static_cast<std::size_t>(which))); };
	const double main = std::max(double{-m_push.linear.z}, 0.0);
	const bool gentle = main > double{kIdleFiring} && main < kHardBurn;
	m_settled =
	    std::clamp(m_settled + (gentle ? seconds / kSettleSeconds : -seconds / kStirSeconds), 0.0, 1.0);
	loop(Loop::Drive).drive = static_cast<float>(LoudnessOf(Over(kIdleFiring, main)));
	loop(Loop::Drive).volume = static_cast<float>(glm::mix(1.0, kSettledVolume, m_settled));
	loop(Loop::Burn).drive = static_cast<float>(LoudnessOf(Over(kHardBurn, main)));

	// All but the main drive's way: aside, up or down, astern, and turning.
	const glm::vec3 aside = glm::abs(m_push.linear);
	const glm::vec3 turning = glm::abs(m_push.angular);
	const double jets = std::max({aside.x, aside.y, m_push.linear.z, turning.x, turning.y, turning.z});
	loop(Loop::Thrusters).drive = static_cast<float>(LoudnessOf(Over(kLeastJet, jets)));
	loop(Loop::Hum).drive = noise.powered ? 1.0f : 0.0f;
	if (m_still && jets >= kValveThrust)
	{
		Strike(scene, Blow::Valve, LoudnessOf(jets));
		m_still = false;
	}
	else if (jets <= kLeastJet)
		m_still = true;

	loop(Loop::Gear).drive = noise.gearMoving ? 1.0f : 0.0f;
	if (std::exchange(m_gearMoving, noise.gearMoving) && !noise.gearMoving)
		Strike(scene, Blow::GearHome);

	if (noise.clamped != std::exchange(m_clamped, noise.clamped))
	{
		if (noise.clamped)
			m_closing = kClampCloseSeconds;
		else if (!std::exchange(m_closing, std::nullopt))
			Strike(scene, Blow::ClampsOpen);
	}
	if (noise.knock > kLeastKnock)
		Strike(scene, Blow::Knock, LoudnessOf(noise.knock / kFullKnock));
	if (std::ranges::any_of(
	        noise.warnings, [this](const std::string &name)
	        { return std::ranges::find(m_warnings, name) == m_warnings.end(); }))
		Strike(scene, Blow::Warning);
	m_warnings = noise.warnings;
}


void ShipSounds::Start(entt::registry &scene)
{
	for (std::size_t index = 0; index < m_loops.size(); ++index)
	{
		m_loops[index] = MakeSource(scene);
		auto &sound = scene.emplace<Audio::DrivenSoundComponent>(m_loops[index]);
		sound.sound = kLoopSounds[index].sound;
		sound.muffle = MuffleOf(kLoopSounds[index].way);
	}
}


void ShipSounds::Strike(entt::registry &scene, Blow blow, double share)
{
	const Blows &heard = kBlowSounds.at(static_cast<std::size_t>(blow));
	const auto volume = static_cast<float>(double{heard.volume} * share);
	for (const entt::entity each : m_blows)
		if (const auto *sounding = scene.try_get<Audio::SoundComponent>(each);
		    sounding != nullptr && sounding->sound == heard.sound && sounding->volume >= volume)
			return;
	const entt::entity source = m_blows.emplace_back(MakeSource(scene));
	Audio::SoundComponent sound;
	sound.sound = heard.sound;
	sound.volume = volume;
	sound.loop = false;
	sound.doppler = 0.0f;
	sound.occlusion = 0.0f;
	sound.muffle = MuffleOf(heard.way);
	scene.emplace<Audio::SoundComponent>(source, std::move(sound));
}


void ShipSounds::Forget()
{
	*this = {};
}
} // namespace Manifest::Client
