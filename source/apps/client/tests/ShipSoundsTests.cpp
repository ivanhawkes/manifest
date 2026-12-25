#include "HelmView.h"
#include "ShipSounds.h"
#include "TestShell.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>
#include <entt/entt.hpp>
#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <jettison/audio/AudioSystem.h>
#include <jettison/audio/DrivenSounds.h>
#include <jettison/audio/EventSounds.h>
#include <jettison/audio/SoundSources.h>
#include <jettison/dock/Docks.h>
#include <jettison/host/Session.h>
#include <jettison/physics/Components.h>
#include <jettison/physics/Flight.h>
#include <jettison/physics/PhysicsWorld.h>
#include <jettison/scene/Components.h>
#include <jettison/sim/DefinitionRegistry.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/vfs/FileSystem.h>

#include <manifest/client/ClientModel.h>
#include <manifest/host/Start.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/State.h>

namespace Audio = Jettison::Audio;
namespace Physics = Jettison::Physics;
namespace Scene = Jettison::Scene;
namespace Sim = Jettison::Sim;
using Manifest::Client::ClientModel;
using Manifest::Client::HelmView;
using Manifest::Client::ShipNoise;
using Manifest::Client::ShipSounds;

namespace
{
constexpr int kSecond = 60;
constexpr double kFrame = 1.0 / kSecond;
constexpr std::size_t kFrameSamples = std::size_t{Audio::kMixChannels} * Audio::kMixRate / kSecond;

Jettison::Vfs::FileSystem Content()
{
	Jettison::Vfs::FileSystem files;
	files.AddMount({"base", MANIFEST_MOD_DIRECTORY});
	return files;
}


Sim::DefinitionRegistry SoundsOf(const Jettison::Vfs::FileSystem &files)
{
	Audio::RegisterTypes();
	Sim::DefinitionRegistry definitions{files};
	definitions.Load<Audio::EventSound>(
	    Audio::kEventSoundDirectory, Jettison::Serialise::FormatVersion{Audio::kEventSoundVersion});
	definitions.Load<Audio::DrivenSound>(
	    Audio::kDrivenSoundDirectory, Jettison::Serialise::FormatVersion{Audio::kDrivenSoundVersion});
	return definitions;
}


// The shell's audio.update with no device: what a scene plays, mixed a frame at a time and kept.
struct Ears
{
	Jettison::Vfs::FileSystem files{Content()};
	Audio::AudioSystem audio{files, {.output = Audio::Output::None}};
	Sim::DefinitionRegistry definitions{SoundsOf(files)};
	Audio::DrivenSounds driven{definitions};
	Audio::SoundSources sources;
	std::vector<float> heard;


	void Frame(entt::registry &scene, const glm::dvec3 &at, const glm::dquat &turned)
	{
		audio.SetListener(at, turned, glm::dvec3{7'000.0, -300.0, 40.0});
		sources.Update(scene, audio);
		driven.Update(scene, audio, kFrame);
		audio.Update();
		heard.resize(heard.size() + kFrameSamples);
		audio.Mix(std::span{heard}.last(kFrameSamples));
	}
};


float Peak(std::span<const float> samples)
{
	float peak = 0.0f;
	for (const float sample : samples)
		peak = std::max(peak, std::abs(sample));
	return peak;
}


double Rms(std::span<const float> samples)
{
	double sum = 0.0;
	for (const float sample : samples)
		sum += double{sample} * double{sample};
	return std::sqrt(sum / static_cast<double>(samples.size()));
}


// What a small speaker has of it: its left through a second-order high-pass at 150 Hz.
std::vector<float> OnSmallSpeakers(std::span<const float> samples)
{
	const double w = 2.0 * std::numbers::pi * 150.0 / Audio::kMixRate;
	const double alpha = std::sin(w) / std::numbers::sqrt2;
	const double a0 = 1.0 + alpha;
	const double b = (1.0 + std::cos(w)) / 2.0 / a0;
	std::vector<float> out;
	double x1 = 0.0;
	double x2 = 0.0;
	double y1 = 0.0;
	double y2 = 0.0;
	for (std::size_t at = 0; at < samples.size(); at += Audio::kMixChannels)
	{
		const double x = double{samples[at]};
		const double y =
		    b * (x - 2.0 * x1 + x2) + 2.0 * std::cos(w) / a0 * y1 - (1.0 - alpha) / a0 * y2;
		x2 = std::exchange(x1, x);
		y2 = std::exchange(y1, y);
		out.push_back(static_cast<float>(y));
	}
	return out;
}


// A recording for a person to hear, in the directory MANIFEST_SOUNDS_TO_HEAR names, if any: the mix as
// it is, at 24 bits.
void Keep(std::string_view name, std::span<const float> samples)
{
	const char *pDirectory = std::getenv("MANIFEST_SOUNDS_TO_HEAR");
	if (pDirectory == nullptr)
		return;
	std::string bytes;
	const auto put = [&bytes](std::uint32_t value, int count)
	{
		for (int byte = 0; byte < count; ++byte)
			bytes.push_back(static_cast<char>((value >> (8 * byte)) & 0xffu));
	};
	constexpr std::uint32_t kSampleBytes = 3;
	const auto size = static_cast<std::uint32_t>(samples.size() * kSampleBytes);
	bytes += "RIFF";
	put(36 + size, 4);
	bytes += "WAVEfmt ";
	put(16, 4);
	put(1, 2);
	put(Audio::kMixChannels, 2);
	put(Audio::kMixRate, 4);
	put(Audio::kMixRate * Audio::kMixChannels * kSampleBytes, 4);
	put(Audio::kMixChannels * kSampleBytes, 2);
	put(8 * kSampleBytes, 2);
	bytes += "data";
	put(size, 4);
	for (const float sample : samples)
		put(static_cast<std::uint32_t>(std::lround(std::clamp(sample, -1.0f, 1.0f) * 8'388'607.0f)), 3);
	std::ofstream file{std::filesystem::path{pDirectory} / name, std::ios::binary};
	file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
	REQUIRE(file.good());
}


// A ship's noise played with no ship, the camera where it is told.
struct Seat
{
	entt::registry scene;
	ShipSounds sounds;
	Ears ears;
	glm::dvec3 at{1.0e9, -2.0e8, 3.0e7};
	glm::dquat turned{1.0, 0.0, 0.0, 0.0};


	// What is heard over the seconds of a noise.
	std::vector<float> Hear(const std::optional<ShipNoise> &noise, double seconds)
	{
		const std::size_t from = ears.heard.size();
		std::optional<ShipNoise> now = noise;
		for (int frame = 0; frame < std::lround(seconds * kSecond); ++frame)
		{
			sounds.Update(scene, at, now, kFrame);
			ears.Frame(scene, at, turned);

			// Met once.
			if (now)
				now->knock = 0.0;
		}
		return {ears.heard.begin() + static_cast<std::ptrdiff_t>(from), ears.heard.end()};
	}
};


ShipNoise Powered()
{
	ShipNoise noise;
	noise.powered = true;
	return noise;
}


ShipNoise Burning(float share)
{
	ShipNoise noise = Powered();
	noise.thrust.linear.z = -share;
	return noise;
}


// The starter flown from its pad, heard by whoever is at the camera.
struct Flight
{
	explicit Flight(bool seated = true) : cockpit{seated}
	{
		Step();
		ada.Provision("Ada", "Ada Co", "Kestrel");
		bea.Provision("Bea", "Bea Co", "Wren");
		Step();
		home = ada.View().ships.front().dockedAt;
		ada.Helm(true);
		Step();
		REQUIRE(ada.AtHelm());
	}


	// A step of the world, with nothing shown or heard.
	void Step()
	{
		world.Step();
		ada.Refresh();
		bea.Refresh();
	}


	void Frame()
	{
		Step();
		view.Update(shell, ada);
		(void)shell.Frame(static_cast<float>(kFrame));
		entt::registry &scene = shell.scene.Registry();
		const entt::registry &registry = world.Registry();
		view.Animate(scene, registry, kFrame);
		const entt::entity ship = view.Flown();
		glm::dvec3 at{0.0};
		glm::dquat turned{1.0, 0.0, 0.0, 0.0};
		if (const auto *stands = registry.try_get<Sim::Transform>(ada.ShipEntity()))
		{
			// In the seat; or off its quarter and turned to it.
			at = stands->position + stands->orientation * (cockpit ? glm::dvec3{0.0, 0.6, -3.0}
			                                                       : glm::dvec3{31.0, 12.0, 60.0});
			turned = stands->orientation *
			         (cockpit ? turned : glm::angleAxis(0.5, glm::dvec3{0.0, 1.0, 0.0}));
		}
		sounds.Update(
		    scene, at,
		    registry.valid(ship)
		        ? std::optional{sounds.Listen(registry, ada.Fleet()->Physics(), ship, ada.Readout())}
		        : std::nullopt,
		    kFrame);
		ears.Frame(scene, at, turned);
	}


	static void Fly(ClientModel &model, const glm::vec3 &linear, bool assist)
	{
		Physics::FlightControls controls;
		controls.linear = linear;
		controls.assist = assist;
		(void)model.Pilot(controls);
	}


	// The controls held for the seconds: what was heard meanwhile.
	std::vector<float> Fly(const glm::vec3 &linear, double seconds, bool assist = true)
	{
		const std::size_t from = ears.heard.size();
		for (int frame = 0; frame < std::lround(seconds * kSecond); ++frame)
		{
			Fly(ada, linear, assist);
			if (bea.AtHelm())
				Fly(bea, glm::vec3{0.0f}, true);
			Frame();
		}
		return Since(from);
	}


	// Flown by its assist until then, for the seconds at most.
	bool Until(const std::function<bool()> &done, double seconds)
	{
		for (int frame = 0; frame < std::lround(seconds * kSecond) && !done(); ++frame)
		{
			// A helm whose pilot says nothing for a second lapses.
			for (ClientModel *pModel : {&ada, &bea})
				if (pModel->AtHelm())
					Fly(*pModel, glm::vec3{0.0f}, true);
			Frame();
		}
		return done();
	}


	std::vector<float> Since(std::size_t from) const
	{
		return {ears.heard.begin() + static_cast<std::ptrdiff_t>(from), ears.heard.end()};
	}


	bool Held(const ClientModel &model) const
	{
		return world.Registry().all_of<Jettison::Dock::Docking>(model.ShipEntity());
	}


	void Undock()
	{
		ada.Undock();
		REQUIRE(Until([this] { return !Held(ada); }, 20.0));
	}


	std::unique_ptr<Jettison::Host::Session> session =
	    Manifest::Host::Start({MANIFEST_MOD_DIRECTORY, {}, "trading"});
	Sim::SimWorld &world = session->World();
	ClientModel ada{world, Manifest::Host::HostedServices(*session)};
	ClientModel bea{world, Manifest::Host::HostedServices(*session)};
	Manifest::Test::TestShell shell{world};
	HelmView view;
	ShipSounds sounds;
	Ears ears;
	bool cockpit;
	std::string home;
};


// Every sound the scene has.
std::size_t Sounding(const entt::registry &scene)
{
	return scene.view<const Audio::DrivenSoundComponent>().size() +
	       scene.view<const Audio::SoundComponent>().size();
}
} // namespace


TEST_CASE("Every sound the game has names its way to the pilot, and none is an event's of the world")
{
	const Jettison::Vfs::FileSystem files = Content();
	const Sim::DefinitionRegistry definitions = SoundsOf(files);
	const auto check = [&files](const std::string &sound)
	{
		CAPTURE(sound);
		const std::string name = std::filesystem::path{sound}.filename();
		CHECK((name.starts_with("hull-") || name.starts_with("cabin-")));
		CHECK(files.Exists(sound));
	};
	for (const std::string &name : definitions.Names<Audio::EventSound>())
	{
		CAPTURE(name);
		const Audio::EventSound &sound = *definitions.Find<Audio::EventSound>(name);
		CHECK(sound.event.empty());
		CHECK(sound.sequence.empty());
		CHECK(sound.clip.starts_with("cabin."));
		CHECK(sound.bus == Audio::Bus::Effects);
		check(sound.sound);
	}
	const std::vector<std::string> driven = definitions.Names<Audio::DrivenSound>();
	CHECK(driven.size() == 5);
	for (const std::string &name : driven)
	{
		CAPTURE(name);
		const Audio::DrivenSound &sound = *definitions.Find<Audio::DrivenSound>(name);
		CHECK(sound.bus == Audio::Bus::Effects);
		CHECK(sound.doppler == 0.0f);
		CHECK(sound.occlusion == 0.0f);
		for (const Audio::DrivenLayer &layer : sound.layers)
			check(layer.sound);
	}
}


TEST_CASE(
    "The drive is heard as it burns, harder for harder, on small speakers too, and leaves a stillness")
{
	Seat seat;
	CHECK(Peak(seat.Hear(std::nullopt, 0.5)) == 0.0f);
	CHECK(Peak(seat.Hear(ShipNoise{}, 0.5)) == 0.0f);

	// The hum, still under everything.
	(void)seat.Hear(Powered(), 2.0);
	const std::vector<float> hum = seat.Hear(Powered(), 2.0);
	CHECK(Rms(hum) > 0.0005);
	CHECK(Rms(hum) < 0.02);
	(void)seat.Hear(Burning(0.3f), 2.0);
	const std::vector<float> gentle = seat.Hear(Burning(0.3f), 3.0);
	(void)seat.Hear(Burning(1.0f), 2.0);
	const std::vector<float> hard = seat.Hear(Burning(1.0f), 3.0);
	CHECK(Rms(gentle) > 4.0 * Rms(hum));
	CHECK(Rms(hard) > 1.8 * Rms(gentle));
	const double humSmall = Rms(OnSmallSpeakers(hum));
	const double gentleSmall = Rms(OnSmallSpeakers(gentle));
	CHECK(gentleSmall > 1.5 * humSmall);
	CHECK(Rms(OnSmallSpeakers(hard)) > 1.5 * gentleSmall);

	// Cut, it is gone in about a second; and with the power, so is all of it, but for a filter's last
	// bits.
	(void)seat.Hear(Powered(), 2.0);
	CHECK(Rms(seat.Hear(Powered(), 2.0)) == doctest::Approx(Rms(hum)).epsilon(0.1));
	(void)seat.Hear(ShipNoise{}, 2.0);
	CHECK(Peak(seat.Hear(ShipNoise{}, 1.0)) < 1.0e-9f);

	// A gentle burn kept up settles, and a hard one after it has all its weight again.
	(void)seat.Hear(Burning(0.3f), 45.0);
	CHECK(Rms(seat.Hear(Burning(0.3f), 5.0)) < 0.65 * Rms(gentle));
	(void)seat.Hear(Burning(1.0f), 5.0);
	CHECK(Rms(seat.Hear(Burning(1.0f), 5.0)) == doctest::Approx(Rms(hard)).epsilon(0.15));

	// The ship left, there is nothing of it, and no entity.
	(void)seat.Hear(std::nullopt, 0.5);
	CHECK(Peak(seat.Hear(std::nullopt, 0.5)) == 0.0f);
	CHECK(Sounding(seat.scene) == 0);
	CHECK(seat.ears.audio.Problems() == 0);
}


TEST_CASE("Thrusters, clamps, knocks and warnings are heard as they come, and never clip all at once")
{
	Seat seat;
	(void)seat.Hear(Powered(), 3.0);
	const double hum = Rms(seat.Hear(Powered(), 1.0));

	// A thruster is there and gone in tenths of a second, whichever way it fires.
	for (const Physics::Thrust &thrust :
	     {Physics::Thrust{{0.5f, 0.0f, 0.0f}, {}}, Physics::Thrust{{0.0f, -0.5f, 0.0f}, {}},
	      Physics::Thrust{{0.0f, 0.0f, 0.5f}, {}}, Physics::Thrust{{}, {0.0f, 0.5f, 0.0f}}})
	{
		ShipNoise firing = Powered();
		firing.thrust = thrust;
		(void)seat.Hear(firing, 0.2);
		CHECK(Rms(seat.Hear(firing, 0.5)) > 2.0 * hum);
		(void)seat.Hear(Powered(), 0.5);
		CHECK(Rms(seat.Hear(Powered(), 0.5)) < 1.2 * hum);
	}

	// One that pushes one way and the other by turns, as the docks steer, comes to nothing.
	for (int step = 0; step < 2 * kSecond; ++step)
	{
		ShipNoise steered = Powered();
		steered.thrust.angular.y = step % 2 == 0 ? 1.0f : -1.0f;
		(void)seat.Hear(steered, kFrame);
	}
	CHECK(Rms(std::span{seat.ears.heard}.last(kSecond * kFrameSamples)) < 1.2 * hum);

	// Harder is louder.
	double last = 0.0;
	for (const double speed : {0.3, 1.0, 3.0, 8.0})
	{
		CAPTURE(speed);
		ShipNoise met = Powered();
		met.knock = speed;
		const double loud = Rms(seat.Hear(met, 0.5));
		(void)seat.Hear(Powered(), 1.5);
		CHECK(loud > 1.2 * last);
		CHECK(loud > 1.5 * hum);
		last = loud;
	}

	// The clamps are heard as their jaws are home, and as they let go; a warning once, till another.
	ShipNoise held = Powered();
	held.clamped = true;
	CHECK(Rms(seat.Hear(held, 2.4)) < 1.2 * hum);
	CHECK(Rms(seat.Hear(held, 0.6)) > 3.0 * hum);
	(void)seat.Hear(held, 1.0);
	CHECK(Rms(seat.Hear(Powered(), 0.6)) > 3.0 * hum);
	(void)seat.Hear(Powered(), 1.0);

	// The landing gear is heard while it moves, and as it is home.
	ShipNoise lowering = Powered();
	lowering.gearMoving = true;
	(void)seat.Hear(lowering, 0.5);
	const double moving = Rms(seat.Hear(lowering, 1.0));
	CHECK(moving > 1.5 * hum);
	CHECK(Rms(seat.Hear(Powered(), 0.3)) > moving);
	(void)seat.Hear(Powered(), 1.5);
	CHECK(Rms(seat.Hear(Powered(), 1.0)) < 1.2 * hum);
	ShipNoise warned = Powered();
	warned.warnings = {"mass"};
	CHECK(Rms(seat.Hear(warned, 0.5)) > 2.0 * hum);
	(void)seat.Hear(warned, 1.0);
	CHECK(Rms(seat.Hear(warned, 1.0)) < 1.2 * hum);
	warned.warnings = {"mass", "oxygen"};
	CHECK(Rms(seat.Hear(warned, 0.5)) > 2.0 * hum);
	(void)seat.Hear(Powered(), 1.0);

	// The docks set it down, and its pilot has no helm by then.
	ShipNoise flownIn = Powered();
	flownIn.docksLand = true;
	(void)seat.Hear(flownIn, 1.0);
	CHECK(Rms(seat.Hear(std::nullopt, 2.4)) < hum);
	CHECK(Rms(seat.Hear(std::nullopt, 0.6)) > 3.0 * hum);
	(void)seat.Hear(std::nullopt, 1.5);
	CHECK(Sounding(seat.scene) == 0);

	// Everything at once, met at full burn with a pad's jaws closing, whatever the loops have got to.
	for (int time = 0; time < 12; ++time)
	{
		ShipNoise all = Burning(1.0f);
		all.thrust = {{1.0f, 1.0f, -1.0f}, {1.0f, 1.0f, 1.0f}};
		(void)seat.Hear(all, 2.0 + 0.37 * time);
		all.clamped = true;
		(void)seat.Hear(all, 2.5 - kFrame);
		all.knock = 20.0;
		all.warnings = {"hard"};
		const float peak = Peak(seat.Hear(all, 2.0));
		CHECK(peak > 0.3f);
		CHECK(peak < 0.95f);
		(void)seat.Hear(Powered(), 3.0);
	}
	CHECK(seat.ears.audio.Problems() == 0);
}


TEST_CASE(
    "A flight from berth to berth is heard through the hull alone, and from outside as in the seat")
{
	const auto fly = [](Flight &flight)
	{
		(void)flight.Until([] { return false; }, 4.0);
		flight.Undock();
		(void)flight.Fly({0.1f, 0.05f, -0.2f}, 6.0);
		(void)flight.Fly({0.0f, 0.0f, 0.0f}, 5.0);
		flight.ada.AutoDock();
		const auto docked = [&flight] { return !flight.ada.View().ships.front().dockedAt.empty(); };
		(void)flight.Until([&flight] { return flight.Held(flight.ada); }, 5.0);
		REQUIRE(flight.Until(docked, 300.0));
		(void)flight.Until([] { return false; }, 5.0);
	};
	Flight seated;
	fly(seated);
	Keep("1-berth-to-berth.wav", seated.ears.heard);
	Keep("4-clamps-close.wav", std::span{seated.ears.heard}.last(6 * kSecond * kFrameSamples));
	CHECK(Peak(seated.ears.heard) > 0.05f);
	CHECK(Peak(seated.ears.heard) < 0.95f);
	CHECK(seated.ears.audio.Problems() == 0);

	// Both sides alike, and each sound where the listener is.
	std::size_t apart = 0;
	for (std::size_t at = 0; at < seated.ears.heard.size(); at += 2)
		apart += seated.ears.heard[at] != seated.ears.heard[at + 1];
	CHECK(apart == 0);
	Flight outside{false};
	fly(outside);
	CHECK((outside.ears.heard == seated.ears.heard));
}


TEST_CASE(
    "A gentle burn and a hard one of the ship flown, and another ship passing at full burn, silent")
{
	// Ada holds her ship still over the station. Bea, off her own pad, stays there; or is put 400 m
	// behind Ada and 30 m to a side, and burns past her.
	const auto fly = [](Flight &flight, bool passes)
	{
		flight.bea.Helm(true);
		flight.Step();
		flight.bea.Undock();
		flight.Undock();
		(void)flight.Fly({0.0f, 0.4f, 0.0f}, 5.0);
		(void)flight.Fly({0.0f, 0.0f, 0.0f}, 10.0);
		entt::registry &registry = flight.world.Registry();
		const entt::entity other = flight.bea.ShipEntity();
		REQUIRE_FALSE(flight.Held(flight.bea));
		const Sim::Transform &own = registry.get<Sim::Transform>(flight.ada.ShipEntity());
		if (passes)
		{
			registry.get<Sim::Transform>(other) = {
			    own.position + own.orientation * glm::dvec3{30.0, 0.0, 400.0}, own.orientation};
			registry.get<Physics::Velocity>(other) =
			    registry.get<Physics::Velocity>(flight.ada.ShipEntity());
		}
		double nearest = 1.0e9;
		double fired = 0.0;
		const std::size_t from = flight.ears.heard.size();
		for (int frame = 0; frame < 10 * kSecond; ++frame)
		{
			Flight::Fly(flight.bea, {0.0f, 0.0f, passes ? -1.0f : 0.0f}, !passes);
			Flight::Fly(flight.ada, glm::vec3{0.0f}, true);
			flight.Frame();
			nearest = std::min(
			    nearest, glm::distance(registry.get<Sim::Transform>(other).position, own.position));
			fired = std::max(fired, double{-Manifest::Travel::Fired(registry, other).linear.z});
		}
		std::vector<float> heard = flight.Since(from);
		if (passes)
		{
			CHECK(nearest < 40.0);
			CHECK(fired == 1.0);
			Keep("6-another-ship-passing.wav", heard);
		}
		return heard;
	};
	Flight passed;
	const std::vector<float> with = fly(passed, true);
	Flight alone;
	const std::vector<float> without = fly(alone, false);
	CHECK((with == without));

	// Only the ship flown sounds in the scene, though the other is in it.
	CHECK(Sounding(passed.shell.scene.Registry()) == 5);

	// Off the assist, a burn is what the throttle says.
	const std::size_t from = alone.ears.heard.size();
	(void)alone.Fly({0.0f, 0.0f, 0.0f}, 2.0);
	const double still = Rms(alone.Fly({0.0f, 0.0f, 0.0f}, 2.0, false));
	(void)alone.Fly({0.0f, 0.0f, -0.25f}, 2.0, false);
	const double gentle = Rms(alone.Fly({0.0f, 0.0f, -0.25f}, 10.0, false));
	(void)alone.Fly({0.0f, 0.0f, -1.0f}, 2.0, false);
	const double hard = Rms(alone.Fly({0.0f, 0.0f, -1.0f}, 6.0, false));
	(void)alone.Fly({0.0f, 0.0f, 0.0f}, 4.0, false);
	CHECK(gentle > 3.0 * still);
	CHECK(hard > 1.8 * gentle);
	Keep("2-gentle-burn-then-hard.wav", alone.Since(from));
}


TEST_CASE("The clamps are heard to let go, and a landing the louder the harder it is")
{
	Flight flight;
	(void)flight.Until([] { return false; }, 3.0);
	const std::size_t from = flight.ears.heard.size();
	flight.Undock();
	Keep("3-clamps-let-go.wav", flight.Since(from));

	// Dropped on the deck from a little over it, at each speed.
	entt::registry &registry = flight.world.Registry();
	const entt::entity ship = flight.ada.ShipEntity();
	double last = 0.0;
	const std::size_t landings = flight.ears.heard.size();
	for (const float speed : {0.4f, 1.5f, 4.0f, 8.0f})
	{
		CAPTURE(speed);
		REQUIRE(flight.ada.Readout().over);
		constexpr double kOver = 1.5;
		auto &at = registry.get<Sim::Transform>(ship);
		const glm::dvec3 up = at.orientation * glm::dvec3{0.0, 1.0, 0.0};
		at.position -= up * (flight.ada.Readout().above - kOver);
		auto &moving = registry.get<Physics::Velocity>(ship);
		moving.linear =
		    registry.get<Physics::Velocity>(flight.ada.StationEntity()).linear - glm::vec3{up} * speed;
		moving.angular = glm::vec3{0.0f};
		const std::vector<float> heard =
		    flight.Fly({0.0f, 0.0f, 0.0f}, kOver / double{speed} + 1.5, false);
		const float loud = Peak(heard);
		CHECK(double{loud} > 1.2 * last);
		last = double{loud};
		(void)flight.Fly({0.0f, 0.1f, 0.0f}, 3.0);
	}
	Keep("5-landings-soft-to-hard.wav", flight.Since(landings));
}
