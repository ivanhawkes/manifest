#include <manifest/space/Cruise.h>

#include <jettison/ai/Courses.h>
#include <jettison/ai/Steering.h>
#include <jettison/core/Assert.h>
#include <jettison/physics/Flight.h>
#include <jettison/physics/PhysicsWorld.h>
#include <jettison/serialise/Archive.h>
#include <jettison/sim/Order.h>
#include <jettison/sim/SimWorld.h>
#include <jettison/sim/Snapshot.h>
#include <jettison/time/FixedStep.h>
#include <jettison/transit/Passage.h>
#include <jettison/transit/Path.h>
#include <jettison/transit/Portal.h>
#include <manifest/space/Lanes.h>
#include <manifest/space/Orbit.h>
#include <manifest/space/Routes.h>
#include <manifest/space/Types.h>

#include <glm/geometric.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>


namespace Manifest::Space
{
using Jettison::Ai::Course;
using Jettison::Ai::Destination;
using Jettison::Ai::Sphere;
using Jettison::Ai::Steered;
using Jettison::Ai::Waypoints;
using Jettison::Transit::Facing;

namespace
{
// The body and every body it orbits, out to the primary; none for no body (-1).
std::vector<std::size_t> Chain(const Space::StarSystem &system, int body)
{
	return body < 0 ? std::vector<std::size_t>{}
	                : Space::Ancestors(system, static_cast<std::size_t>(body));
}


bool Contains(const std::vector<std::size_t> &chain, std::size_t body)
{
	return std::ranges::find(chain, body) != chain.end();
}


bool Solid(Space::BodyKind kind)
{
	return kind == Space::BodyKind::Star || kind == Space::BodyKind::Planet ||
	       kind == Space::BodyKind::Moon;
}


// A body's velocity relative to the primary, in the system's axes: its orbit's and each it orbits'.
glm::dvec3 VelocityOf(const Space::StarSystem &system, int body, double time)
{
	glm::dvec3 velocity{0.0};
	for (const std::size_t at : Chain(system, body))
		velocity += Space::EvaluateState(system.bodies[at].orbit, time).velocity;
	return velocity;
}


static_assert(Jettison::Physics::Handling{}.reverse == CruiseTravel::kCrossingAcceleration);


// The acceleration of a drift (Transit::Drift): its cubic's, which runs evenly from one end's to the
// other's.
glm::dvec3 DriftAcceleration(const glm::dvec3 &start, const glm::dvec3 &end, double seconds, double at)
{
	const double share = at / seconds;
	return ((start * ((6.0 * share) - 4.0)) + (end * ((6.0 * share) - 2.0))) / seconds;
}


// A course's crossings at its ends of a drive's clearances: the thrusters from rest to rest over at
// most half the course each. None where the drive crosses nothing.
struct Crossing
{
	Jettison::Transit::MotionProfile thrusters;
	double departure{0.0};
	double arrival{0.0};
};


std::optional<Crossing> CrossingOf(double departure, double arrival, float acceleration, double metres)
{
	if ((!(departure > 0.0) && !(arrival > 0.0)) || !(acceleration > 0.0f) || !(metres > 0.0))
		return std::nullopt;
	return Crossing{
	    {acceleration, 0.0f, acceleration, {}},
	    std::min(std::max(departure, 0.0), metres / 2.0),
	    std::min(std::max(arrival, 0.0), metres / 2.0)};
}


std::optional<Crossing> CrossingOf(const CruiseDrive &drive, double metres)
{
	return drive.profile ? CrossingOf(
	                           drive.departureClearance, drive.arrivalClearance,
	                           drive.crossingAcceleration, metres)
	                     : std::nullopt;
}


double CrossedSeconds(
    const Jettison::Transit::MotionProfile &profile, const std::optional<Crossing> &crossing,
    double metres)
{
	if (!crossing)
		return Jettison::Transit::Seconds(profile, metres);
	return (Jettison::Transit::Seconds(crossing->thrusters, crossing->departure) +
	        Jettison::Transit::Seconds(crossing->thrusters, crossing->arrival)) +
	       Jettison::Transit::Seconds(profile, metres - (crossing->departure + crossing->arrival));
}


// Where a crossing cruise is that many of its profile's seconds after setting out: the metres covered,
// across the first crossing, along the drive's way, then across the last; and whether its drive
// thrusts there, and whether it is crossing.
struct Progress
{
	double covered{0.0};
	bool driving{false};
	bool thrusting{false};
};


Progress CrossedProgress(
    const Jettison::Transit::MotionProfile &profile, const Crossing &crossing, double metres,
    double seconds)
{
	const double across = Jettison::Transit::Seconds(crossing.thrusters, crossing.departure);
	const double driven = metres - (crossing.departure + crossing.arrival);
	const double driving = Jettison::Transit::Seconds(profile, driven);
	if (seconds < across)
		return {Jettison::Transit::Covered(crossing.thrusters, crossing.departure, seconds)};
	if (seconds < across + driving)
	{
		// The drive thrusts at each end of its way, boost first, and coasts between.
		const Jettison::Transit::ThrustSeconds thrust = Jettison::Transit::Thrust(profile, driven);
		const double each = thrust.boost + thrust.sustained;
		const double into = seconds - across;
		return {
		    crossing.departure + Jettison::Transit::Covered(profile, driven, into), true,
		    into < each || into > driving - each};
	}
	return {
	    crossing.departure + driven +
	    Jettison::Transit::Covered(crossing.thrusters, crossing.arrival, seconds - across - driving)};
}


// The way a course's first leg of any length runs, or its last's.
glm::dvec3 EndLeg(std::span<const glm::dvec3> course, bool last)
{
	for (std::size_t each = 1; each < course.size(); ++each)
	{
		const std::size_t to = last ? course.size() - each : each;
		const glm::dvec3 leg = course[to] - course[to - 1];
		if (glm::length(leg) > 0.0)
			return glm::normalize(leg);
	}
	return glm::dvec3{0.0, 0.0, -1.0};
}


// A turn of a course at one of its points, spread evenly over the curve the points stand for (Bend),
// half the shorter of the legs either side of it each way: between which metres of the course, and how
// its direction changes a metre.
struct Turn
{
	double from{0.0};
	double to{0.0};
	glm::dvec3 change{0.0};
};


// A course's turns, in order; none for a straight one.
std::vector<Turn> TurnsOf(std::span<const glm::dvec3> course)
{
	// Two bends that meet half-way along a leg leave points together there, but for their rounding.
	constexpr double kLeastLeg = 1.0;
	std::vector<Turn> turns;
	double covered = 0.0;
	double last = 0.0;
	glm::dvec3 before{0.0};
	for (std::size_t point = 1; point < course.size(); ++point)
	{
		const glm::dvec3 leg = course[point] - course[point - 1];
		const double metres = glm::length(leg);
		if (metres >= kLeastLeg)
		{
			const glm::dvec3 way = leg / metres;
			if (const double reach = std::min(last, metres) / 2.0; reach > 0.0)
				turns.push_back({covered - reach, covered + reach, (way - before) / (2.0 * reach)});
			before = way;
			last = metres;
		}
		covered += metres;
	}
	return turns;
}


// How a cruise covers its course (L37): eased along it, or as its profile does with its crossings,
// and on a profile off it by the drift (Transit::Drift) that carries what the profile's end speeds do
// not of the velocities it leaves and arrives with, relative to its carrier, so it joins its frames at
// each end moving as they do. A drive that crosses leaves and arrives at rest on its thrusters relative
// to the bodies it crosses by, so its drift carries each velocity whole; any other meets each
// velocity's speed along the course at its end (Transit::EndSpeeds) where its profile can
// (Transit::CheckEnds) and drifts the rest, or drifts it all where the profile cannot.
struct Motion
{
	double length{0.0};
	std::optional<Jettison::Transit::MotionProfile> profile;
	std::optional<Crossing> crossing;
	Jettison::Transit::EndSpeeds ends;
	glm::dvec3 leaving{0.0};
	glm::dvec3 arriving{0.0};

	// The profile's own time over the course, its crossings included; none eased.
	double seconds{0.0};


	static Motion Of(
	    const std::optional<Jettison::Transit::MotionProfile> &profile, double departureClearance,
	    double arrivalClearance, float crossingAcceleration, std::span<const glm::dvec3> course,
	    const glm::dvec3 &leaving, const glm::dvec3 &arriving)
	{
		Motion motion;
		motion.length = Jettison::Transit::Length(course);
		motion.profile = profile;
		if (!profile)
			return motion;
		motion.crossing =
		    CrossingOf(departureClearance, arrivalClearance, crossingAcceleration, motion.length);
		motion.leaving = leaving;
		motion.arriving = arriving;
		if (!motion.crossing && motion.length > 0.0)
		{
			const Jettison::Transit::Split out =
			    Jettison::Transit::SplitAlong(leaving, EndLeg(course, false));
			const Jettison::Transit::Split in =
			    Jettison::Transit::SplitAlong(arriving, EndLeg(course, true));
			const Jettison::Transit::EndSpeeds ends{out.along, in.along};
			if (!Jettison::Transit::CheckEnds(*profile, motion.length, ends))
			{
				motion.ends = ends;
				motion.leaving = out.across;
				motion.arriving = in.across;
			}
		}
		motion.seconds = motion.crossing
		                     ? CrossedSeconds(*profile, motion.crossing, motion.length)
		                     : Jettison::Transit::Seconds(*profile, motion.length, motion.ends);
		return motion;
	}


	// The share of the course covered at that share of the whole steps, slowed to them as
	// Transit::Underway's profile is.
	double Along(double share) const
	{
		if (!profile)
			return Jettison::Transit::Eased(share);
		if (!(length > 0.0))
			return 1.0;
		if (crossing)
			return CrossedProgress(*profile, *crossing, length, share * seconds).covered / length;
		return Jettison::Transit::Covered(*profile, length, share * seconds, ends) / length;
	}


	glm::dvec3 Drift(double share, double whole) const
	{
		return Jettison::Transit::Drift(leaving, arriving, whole, share * whole);
	}


	// Where it is along its course at that share of the whole time, on a profile.
	Progress ProgressAt(double share) const
	{
		const double into = share * seconds;
		if (crossing)
			return CrossedProgress(*profile, *crossing, length, into);
		const Jettison::Transit::EndThrust thrust = Jettison::Transit::Thrust(*profile, length, ends);
		return {
		    Jettison::Transit::Covered(*profile, length, into, ends), true,
		    into < thrust.start.boost + thrust.start.sustained ||
		        into > seconds - (thrust.end.boost + thrust.end.sustained)};
	}


	// What its drive thrusts to fly it so, in whole seconds (CruisePush), in even stretches of each
	// phase of its profile: along its course as the profile does, with what turns it round the course's
	// bends and the drift's push, which are all there is as it coasts. Its crossings are its
	// thrusters'.
	std::vector<CruisePush> Pushes(std::span<const glm::dvec3> course, double whole) const
	{
		// How many a phase is cut into: more on a course that bends, whose turns begin and end in one.
		constexpr int kStraightStretches = 16;
		constexpr int kBentStretches = 64;
		if (!(seconds > 0.0) || !(whole > 0.0))
			return {};
		const double across =
		    crossing ? Jettison::Transit::Seconds(crossing->thrusters, crossing->departure) : 0.0;
		const double into =
		    crossing ? Jettison::Transit::Seconds(crossing->thrusters, crossing->arrival) : 0.0;
		const double driven = crossing ? length - (crossing->departure + crossing->arrival) : length;
		if (!(driven > 0.0))
			return {};
		const Jettison::Transit::EndThrust thrust = Jettison::Transit::Thrust(*profile, driven, ends);
		const auto boost = double{profile->boostAcceleration};
		const auto sustained = double{profile->sustainedAcceleration};
		const double coast =
		    seconds - (across + into) -
		    (thrust.start.boost + thrust.start.sustained + thrust.end.sustained + thrust.end.boost);

		// The profile slowed to the whole seconds, as At is: a second of it takes the more, at the
		// less.
		const double slowed = seconds / whole;
		const std::vector<Turn> turns = TurnsOf(course);
		const int stretches = turns.empty() ? kStraightStretches : kBentStretches;
		std::vector<CruisePush> pushes;
		pushes.reserve(std::size_t{5} * static_cast<std::size_t>(stretches));
		double begun = across;
		double speed = ends.start;
		for (const auto &[acceleration, lasting] :
		     {std::pair{boost, thrust.start.boost}, std::pair{sustained, thrust.start.sustained},
		      std::pair{0.0, coast}, std::pair{-sustained, thrust.end.sustained},
		      std::pair{-boost, thrust.end.boost}})
		{
			if (!(lasting > 0.0))
				continue;
			const double held = sustained > 0.0 ? sustained : boost;
			const double most = acceleration == 0.0 ? held : std::fabs(acceleration);
			const double each = lasting / stretches;
			for (int stretch = 0; stretch < stretches; ++stretch)
			{
				const double in = (stretch + 0.5) * each;
				const double share = (begun + in) / seconds;
				glm::dvec3 leg = EndLeg(course, false);
				glm::dvec3 turned{0.0};
				if (!turns.empty())
				{
					const double along = Along(share);
					leg = Jettison::Transit::Along(course, along).second;
					const double metres = along * length;
					const auto turn = std::ranges::upper_bound(turns, metres, {}, &Turn::to);
					const double moving = speed + (acceleration * in);
					if (turn != turns.end() && turn->from <= metres)
						turned = turn->change * (moving * moving);
				}
				const double asked = glm::length(
				    (((leg * acceleration) + turned) * (slowed * slowed)) +
				    DriftAcceleration(leaving, arriving, whole, share * whole));
				pushes.push_back({std::min(asked, most), each / slowed * std::max(1.0, asked / most)});
			}
			begun += lasting;
			speed += acceleration * lasting;
		}
		return pushes;
	}


	// Where it is relative to the carrier at that share of the whole time, in seconds, along that
	// course, and the way the leg it is on runs.
	std::pair<glm::dvec3, glm::dvec3> At(
	    std::span<const glm::dvec3> course, double share, double whole) const
	{
		const auto [at, leg] = Jettison::Transit::Along(course, Along(share));
		return {at + Drift(share, whole), leg};
	}
};


Motion MotionOf(const Cruising &cruising)
{
	return Motion::Of(
	    cruising.profile, cruising.departureClearance, cruising.arrivalClearance,
	    cruising.crossingAcceleration, cruising.course, cruising.departureVelocity,
	    cruising.arrivalVelocity);
}


// Where a cruising ship is as the step ending at that count ends, about its carrier's place then
// (origin), as its motion covers its course: with its end at that place instead, for a cruise to a
// ship, aimed again at where the ship is.
Jettison::Sim::Transform Underway(
    const Cruising &cruising, const glm::dvec3 &origin, std::uint64_t ending, double fixedStep,
    const std::optional<glm::dvec3> &end = std::nullopt)
{
	const std::uint64_t steps = cruising.arrivalStep - cruising.departureStep;
	const double share =
	    static_cast<double>(ending - cruising.departureStep) / static_cast<double>(steps);
	std::vector<glm::dvec3> aimed;
	std::span<const glm::dvec3> course = cruising.course;
	if (end)
	{
		aimed = cruising.course;
		aimed.back() = *end;
		course = aimed;
	}
	const auto [at, leg] = MotionOf(cruising).At(course, share, static_cast<double>(steps) * fixedStep);
	return {origin + at, Facing(leg)};
}


// A course's end aimed at a ship it cruises to, relative to the carrier: CruiseTravel::kShipStandoff
// off it back along the course's last leg.
glm::dvec3 Aimed(const Cruising &cruising, const glm::dvec3 &ship)
{
	return ship - (EndLeg(cruising.course, true) * CruiseTravel::kShipStandoff);
}


// A course's turns at its waypoints bent round (CruiseTravel::kBendPoints): each corner a quadratic
// Bézier from half-way along the leg into it, pulled by the corner, to half-way along the leg out, so
// two turns never overlap; cut nearer the corner by halves where a point or a chord between two would
// come within an obstacle's radius and the clearance that neither end lies within (Waypoints judges
// the legs at an end within one by the radius alone), and left a corner after kBendCuts.
Course Bend(
    Course course, std::span<const Sphere> obstacles, const glm::dvec3 &start, const glm::dvec3 &end)
{
	if (course.points.size() < 3)
		return course;
	const auto clear = [&](const glm::dvec3 &point)
	{
		for (const Sphere &obstacle : obstacles)
		{
			const double reach = obstacle.radius + CruiseTravel::kCourseClearance;
			if (glm::distance(start, obstacle.centre) >= reach &&
			    glm::distance(end, obstacle.centre) >= reach &&
			    glm::distance(point, obstacle.centre) < reach)
				return false;
		}
		return true;
	};
	std::vector<glm::dvec3> bent{course.points.front()};
	for (std::size_t at = 1; at + 1 < course.points.size(); ++at)
	{
		const glm::dvec3 &corner = course.points[at];
		const glm::dvec3 into = corner - course.points[at - 1];
		const glm::dvec3 out = course.points[at + 1] - corner;
		std::vector<glm::dvec3> curve;
		double cut = 1.0 / 2.0;
		for (int round = 0; round < CruiseTravel::kBendCuts && curve.empty(); ++round, cut /= 2.0)
		{
			const glm::dvec3 from = corner - (into * cut);
			const glm::dvec3 to = corner + (out * cut);
			bool kept = true;
			for (int point = 0; point < CruiseTravel::kBendPoints && kept; ++point)
			{
				const double t =
				    static_cast<double>(point) / static_cast<double>(CruiseTravel::kBendPoints - 1);
				const double rest = 1.0 - t;
				const glm::dvec3 place =
				    (rest * rest * from) + (2.0 * rest * t * corner) + (t * t * to);
				kept = clear(place) && (curve.empty() || clear((place + curve.back()) / 2.0));
				curve.push_back(place);
			}
			if (!kept)
				curve.clear();
		}
		if (curve.empty())
			bent.push_back(corner);
		else
			bent.insert(bent.end(), curve.begin(), curve.end());
	}
	bent.push_back(course.points.back());
	course.length = Jettison::Transit::Length(bent);
	course.points = std::move(bent);
	return course;
}


// The share of a cruise's time its sample (of CruiseTravel::kPassSamples) is taken at: closer together
// towards each end, where a ship crossing slowly beside the body it leaves or reaches moves across it
// most, a few minutes apart in a week's cruise, and further apart mid-course.
double PassShare(std::size_t sample)
{
	return (1.0 - std::cos(
	                  std::numbers::pi * static_cast<double>(sample) /
	                  static_cast<double>(CruiseTravel::kPassSamples))) /
	       2.0;
}


// A sphere about a body, by its index in the system.
struct Kept
{
	std::size_t body{0};
	double radius{0.0};
};


// What a course is planned and flown against: the system, the drive, the carrier and the two ends'
// chains, the target, and the velocities its ends carry.
struct Planner
{
	const Space::StarSystem &system;
	CruiseDrive drive;
	int carrier{-1};
	std::vector<std::size_t> departure;
	std::vector<std::size_t> arrival;

	// The body cruised to, or none for a ship; the body whose frame it arrives in (none for the
	// system's own), whose velocity it arrives with; and for a ship, its place relative to that
	// frame's body and its velocity relative to it, as the cruise sets out, which it is taken to hold.
	int target{-1};
	int frame{-1};
	glm::dvec3 offset{0.0};
	glm::dvec3 velocity{0.0};
	double standoff{0.0};
	double t0{0.0};

	// The velocity the ship leaves with, relative to the carrier.
	glm::dvec3 leaving{0.0};

	// The keepouts between its ends its course goes round, as it does the bodies (SettleCruise).
	std::vector<Kept> round{};

	// Round the carrier and the bodies of its two ends' chains below it alone (EstimateCruise).
	bool chainsAlone{false};


	glm::dvec3 Where(std::size_t body, double time) const
	{
		return Space::EvaluateBody(system, body, time);
	}


	glm::dvec3 CarrierAt(double time) const
	{
		return carrier < 0 ? glm::dvec3{0.0} : Where(static_cast<std::size_t>(carrier), time);
	}


	glm::dvec3 Relative(std::size_t body, double time) const
	{
		if (std::cmp_equal(body, carrier))
			return glm::dvec3{0.0};
		return Where(body, time) - CarrierAt(time);
	}


	glm::dvec3 VelocityRelative(int body, double time) const
	{
		const glm::dvec3 carried = carrier < 0 ? glm::dvec3{0.0} : VelocityOf(system, carrier, time);
		return (body < 0 ? glm::dvec3{0.0} : VelocityOf(system, body, time)) - carried;
	}


	glm::dvec3 TargetAt(double time) const
	{
		if (target >= 0)
			return Relative(static_cast<std::size_t>(target), time);
		const glm::dvec3 base =
		    frame < 0 ? -CarrierAt(time) : Relative(static_cast<std::size_t>(frame), time);
		return base + offset + (velocity * (time - t0));
	}


	glm::dvec3 Arriving(double time) const
	{
		return VelocityRelative(frame, time) + (target >= 0 ? glm::dvec3{0.0} : velocity);
	}


	Motion MotionOver(std::span<const glm::dvec3> course, double t1) const
	{
		return Motion::Of(
		    drive.profile, drive.departureClearance, drive.arrivalClearance, drive.crossingAcceleration,
		    course, leaving, Arriving(t1));
	}


	// The time the drive takes over a course to arrive at t1.
	double Seconds(const Course &course, double t1) const
	{
		return drive.profile ? MotionOver(course.points, t1).seconds
		                     : CruiseSeconds(drive, course.length);
	}


	// A body where it is in the course's frame as the ship passes nearest it, sampled through the
	// cruise: its place relative to the carrier less the drift then, widened by how far that moves to
	// the samples either side. A body the ship sets out beside, or arrives beside, and passes nearest
	// there, is where it is then, as the ship leaves it or reaches it, and is not widened. A body with
	// a keepout to go round is its sphere's size.
	Sphere Passing(
	    std::size_t body, std::span<const glm::dvec3> ship, std::span<const glm::dvec3> drift,
	    double t1, std::optional<std::size_t> beside) const
	{
		const double whole = t1 - t0;
		std::vector<glm::dvec3> places;
		places.reserve(ship.size());
		std::size_t nearest = 0;
		double least = std::numeric_limits<double>::infinity();
		for (std::size_t sample = 0; sample < ship.size(); ++sample)
		{
			const double time = sample + 1 == ship.size() ? t1 : t0 + (PassShare(sample) * whole);
			places.push_back(Relative(body, time) - drift[sample]);
			if (const double apart = glm::distance(places.back() + drift[sample], ship[sample]);
			    apart < least)
			{
				least = apart;
				nearest = sample;
			}
		}
		const auto kept = std::ranges::find(round, body, &Kept::body);
		const double radius = kept == round.end() ? system.bodies[body].radius : kept->radius;
		if (beside == nearest)
			return {places[nearest], radius};
		double widened = 0.0;
		if (nearest > 0)
			widened = glm::distance(places[nearest - 1], places[nearest]);
		if (nearest + 1 < places.size())
			widened = std::max(widened, glm::distance(places[nearest + 1], places[nearest]));
		return {places[nearest], radius + widened};
	}


	// Where a cruise from the start arriving at t1 ends: the target's standoff on the side of
	// `towards`, all relative to the carrier.
	glm::dvec3 EndAt(const glm::dvec3 &start, const glm::dvec3 &towards, double t1) const
	{
		const glm::dvec3 at = TargetAt(t1);
		glm::dvec3 away = towards - at;
		if (glm::length(away) == 0.0)
			away = start - at;
		if (glm::length(away) == 0.0)
			away = glm::dvec3{0.0, 0.0, 1.0};
		return at + (glm::normalize(away) * standoff);
	}


	// The course from the start to where the cruise ends (EndAt), its bodies placed as the course last
	// plotted (none, a straight line) would pass them.
	std::optional<Course> Plot(
	    const glm::dvec3 &start, const glm::dvec3 &towards, double t1, const Course *flown) const
	{
		const glm::dvec3 end = EndAt(start, towards, t1);

		// Where the ship is through the cruise, and how far the drift has it off its course.
		const std::vector<glm::dvec3> straight{start, end};
		const std::span<const glm::dvec3> way =
		    flown ? std::span<const glm::dvec3>{flown->points} : std::span<const glm::dvec3>{straight};
		const Motion motion = MotionOver(way, t1);
		const double whole = t1 - t0;
		std::vector<glm::dvec3> ship;
		std::vector<glm::dvec3> drift;
		for (std::size_t sample = 0; sample <= CruiseTravel::kPassSamples; ++sample)
		{
			const double share = PassShare(sample);
			ship.push_back(motion.At(way, share, whole).first);
			drift.push_back(motion.Drift(share, whole));
		}

		std::vector<Sphere> obstacles;
		for (std::size_t body = 0; body < system.bodies.size(); ++body)
		{
			if (!Solid(system.bodies[body].kind))
				continue;
			const bool left = Contains(departure, body);
			const bool reached = Contains(arrival, body);
			if (chainsAlone && left == reached && !std::cmp_equal(body, carrier))
				continue;
			std::optional<std::size_t> beside;
			if (left && !reached)
				beside = 0;
			else if (reached && !left)
				beside = ship.size() - 1;
			obstacles.push_back(Passing(body, ship, drift, t1, beside));
		}
		std::optional<Course> course =
		    Waypoints{obstacles, CruiseTravel::kCourseClearance}.PlotCourse(start, end);
		if (!course)
			return std::nullopt;
		return Bend(*std::move(course), obstacles, start, end);
	}
};


// A course solved for a drive, and its whole steps.
struct Solved
{
	Course course;
	std::uint64_t steps{0};
};


// The course and its time from where the ship is, relative to the carrier, as a Cruise solves them.
std::optional<Solved> Solve(
    const Planner &planner, const glm::dvec3 &start, double step, double seconds)
{
	// The time from the course, and the course from the time: the power law's time rises as the
	// fourth root of the distance, so each round changes it by a quarter of the last's share, and the
	// rounds settle well within kSolveIterations.
	const auto arrives = [&](std::uint64_t count)
	{ return planner.t0 + (static_cast<double>(count) * step); };
	glm::dvec3 towards = start;
	std::optional<Course> course;
	std::uint64_t steps = 0;
	for (int round = 0; round <= CruiseTravel::kSolveIterations; ++round)
	{
		const std::optional<std::uint64_t> whole =
		    Jettison::Time::StepsFor(seconds, step, Jettison::Time::StepRounding::Up, 1);
		if (!whole)
			return std::nullopt;
		steps = *whole;
		std::optional<Course> plotted =
		    planner.Plot(start, towards, arrives(steps), course ? &*course : nullptr);
		if (!plotted)
			return std::nullopt;
		course = std::move(plotted);
		towards = course->points[course->points.size() - 2];
		if (round < CruiseTravel::kSolveIterations)
			seconds = planner.Seconds(*course, arrives(steps));
	}

	// A profile's time rises as no more than the square root of the distance, and a slow ship
	// chasing a station round its planet may not settle, where the steps found would accelerate it
	// past its boost: so the fewest steps in which it covers the course they give, up from the
	// solve's by doubling, and down from there by a step, then twice as many each time, and then by
	// halving once they are too few: the solve is seldom far off, and each try plots a course.
	if (planner.drive.profile)
	{
		// Each count's course placed by where the solve's course passes the bodies, so whether it
		// covers it depends on the count alone, whatever the search has tried.
		const Course solved = *course;
		const auto covers = [&](const Course &plotted, std::uint64_t count)
		{ return planner.Seconds(plotted, arrives(count)) <= static_cast<double>(count) * step; };
		const auto plot = [&](std::uint64_t count)
		{ return planner.Plot(start, towards, arrives(count), &solved); };
		std::uint64_t under = 0;
		for (int round = 0; !covers(*course, steps); ++round)
		{
			std::optional<Course> plotted = plot(steps * 2);
			if (round == CruiseTravel::kProfileDoublings || !plotted)
				return std::nullopt;
			course = std::move(plotted);
			under = steps;
			steps *= 2;
		}
		std::uint64_t down = 1;
		while (steps - under > 1)
		{
			const std::uint64_t half = (steps - under) / 2;
			const std::uint64_t fewer = steps - (down == 0 ? half : std::min(down, half));
			if (std::optional<Course> plotted = plot(fewer); plotted && covers(*plotted, fewer))
			{
				steps = fewer;
				course = std::move(plotted);
				down *= 2;
			}
			else
			{
				under = fewer;
				down = 0;
			}
		}
	}
	return Solved{*std::move(course), steps};
}


// What a cruise's check found: whether its drive thrust within a keepout, the clearances that reach
// past those about its ends, and each it is to go round, by how far within it the drive thrust.
struct Checked
{
	bool inside{false};
	double departure{0.0};
	double arrival{0.0};
	std::vector<Kept> round;
};


// The solved cruise sampled as flown (SettleCruise).
Checked Check(const Planner &planner, const Solved &solved, const std::vector<Kept> &kept, double step)
{
	const double length = solved.course.length;
	const double whole = static_cast<double>(solved.steps) * step;
	const Motion motion = planner.MotionOver(solved.course.points, planner.t0 + whole);
	const double departure = motion.crossing ? motion.crossing->departure : 0.0;
	const double arrival = motion.crossing ? motion.crossing->arrival : 0.0;
	const double driven = length - (departure + arrival);
	Checked checked{false, departure, arrival, {}};

	// Whether a keepout is a planet's or a moon's that neither end lies in, which no crossing clears.
	const auto between = [&](const Kept &keepout)
	{
		const auto holds = [&](const glm::dvec3 &end, double time)
		{ return glm::distance(end, planner.Relative(keepout.body, time)) < keepout.radius; };
		return Solid(planner.system.bodies[keepout.body].kind) &&
		       !holds(solved.course.points.front(), planner.t0) &&
		       !holds(solved.course.points.back(), planner.t0 + whole);
	};

	// Each keepout's place relative to the ship at the last sample.
	std::vector<std::optional<glm::dvec3>> lastKept(kept.size());
	const auto widened = [](std::optional<glm::dvec3> &last, const glm::dvec3 &now)
	{
		const double moved = last ? glm::length(now - *last) : 0.0;
		last = now;
		return moved;
	};

	// The next sample comes no later than its interval, nor than half the time the ship, at the speed
	// it last moved relative to each keepout's body, takes to close the margin it has from it, so a
	// fast ship near one is sampled finely and the widening stays within the margin; never sooner
	// than a step.
	double interval = 0.0;
	for (double elapsed = 0.0;;)
	{
		const double time = planner.t0 + elapsed;
		const double share = elapsed / whole;
		const Progress progress = motion.ProgressAt(share);
		const glm::dvec3 ship =
		    planner.CarrierAt(time) + motion.At(solved.course.points, share, whole).first;
		const bool close = progress.thrusting || !progress.driving;
		double next = close ? CruiseTravel::kThrustSampleSeconds : CruiseTravel::kCoastSampleSeconds;
		for (std::size_t each = 0; each < kept.size(); ++each)
		{
			const glm::dvec3 relative = ship - planner.Where(kept[each].body, time);
			const double moved = widened(lastKept[each], relative);
			const double distance = glm::length(relative);
			if (const double margin = distance - kept[each].radius;
			    interval > 0.0 && moved > 0.0 && margin > 0.0)
				next = std::min(next, margin * interval / (2.0 * moved));
			const double deficit = kept[each].radius + moved - distance;
			if (!progress.thrusting || deficit <= 0.0)
				continue;

			// Round it, or past it along the course from its end of the drive's metres.
			checked.inside = true;
			if (between(kept[each]))
			{
				const auto found = std::ranges::find(checked.round, kept[each].body, &Kept::body);
				if (found == checked.round.end())
					checked.round.push_back({kept[each].body, deficit});
				else
					found->radius = std::max(found->radius, deficit);
			}
			else if (progress.covered - departure < driven / 2.0)
				checked.departure = std::max(checked.departure, progress.covered + deficit);
			else
				checked.arrival = std::max(checked.arrival, length - progress.covered + deficit);
		}

		if (elapsed >= whole)
			break;
		interval = std::min(whole - elapsed, std::max(next, step));
		elapsed += interval;
	}
	return checked;
}


// The planner of a cruise setting out at that time, its places the system's; none for a target or a
// target ship's frame that is no body of it.
std::optional<Planner> PlannerOf(
    const StarSystem &system, const CruiseDrive &drive, std::string_view frame,
    const glm::dvec3 &velocity, const CruiseTarget &target, double now)
{
	const bool toBody = !target.body.empty();
	const int targetIndex = toBody ? system.Find(target.body) : -1;
	const int targetFrame =
	    toBody ? (targetIndex < 0 ? -1
	                              : static_cast<int>(Space::ArrivalFrame(
	                                    system, static_cast<std::size_t>(targetIndex))))
	           : (target.frame.empty() ? -1 : system.Find(target.frame));
	if ((toBody && targetIndex < 0) || (!toBody && !target.frame.empty() && targetFrame < 0))
		return std::nullopt;

	// The carrier: the nearest body both the frame left and the target (a ship's frame) orbit.
	const int frameIndex = frame.empty() ? -1 : system.Find(frame);
	Planner planner{
	    system,
	    drive,
	    -1,
	    Chain(system, frameIndex),
	    Chain(system, toBody ? targetIndex : targetFrame),
	    targetIndex,
	    targetFrame};
	for (const std::size_t orbited : planner.departure)
		if (Contains(planner.arrival, orbited))
		{
			planner.carrier = static_cast<int>(orbited);
			break;
		}
	planner.t0 = now;
	if (toBody)
		planner.standoff =
		    CruiseTravel::ArrivalDistance(system.bodies[static_cast<std::size_t>(targetIndex)]);
	else
	{
		planner.standoff = CruiseTravel::kShipStandoff;
		planner.offset = target.place -
		                 (targetFrame < 0 ? glm::dvec3{0.0}
		                                  : planner.Where(static_cast<std::size_t>(targetFrame), now));
		planner.velocity = target.velocity;
	}
	planner.leaving = planner.VelocityRelative(frameIndex, now) + velocity;
	return planner;
}


std::atomic<std::uint64_t> g_estimated{0};
} // namespace


std::optional<CruiseEstimate> EstimateCruise(
    const StarSystem &system, const CruiseDrive &drive, const glm::dvec3 &from, std::string_view frame,
    std::string_view target, double now)
{
	g_estimated.fetch_add(1, std::memory_order_relaxed);
	std::optional<Planner> planner =
	    drive.profile
	        ? PlannerOf(
	              system, drive, frame, glm::dvec3{0.0},
	              CruiseTarget{std::string{target}, glm::dvec3{0.0}, {}, glm::dvec3{0.0}}, now)
	        : std::nullopt;
	if (!planner)
		return std::nullopt;
	const glm::dvec3 start = from - planner->CarrierAt(now);


	// The two ends' chains alone in the way, and no keepout checked.
	planner->chainsAlone = true;
	constexpr double kEstimateStep = 1.0;
	const std::optional<Solved> solved = Solve(
	    *planner, start, kEstimateStep,
	    CruiseSeconds(planner->drive, glm::distance(start, planner->TargetAt(now))));
	if (!solved)
		return std::nullopt;
	const double seconds = static_cast<double>(solved->steps) * kEstimateStep;
	return CruiseEstimate{
	    seconds, planner->MotionOver(solved->course.points, now + seconds)
	                 .Pushes(solved->course.points, seconds)};
}


std::uint64_t CruisesEstimated()
{
	return g_estimated.load(std::memory_order_relaxed);
}


Settlement SettleCruise(
    const StarSystem &system, const CruiseDrive &drive, const glm::dvec3 &from, std::string_view frame,
    const glm::dvec3 &velocity, const CruiseTarget &target, double now, double fixedStep, int rounds)
{
	std::optional<Planner> planned = PlannerOf(system, drive, frame, velocity, target, now);
	if (!planned)
		return {std::nullopt, Reason::NoSuchBody};
	Planner &planner = *planned;
	std::vector<Kept> keeps;
	for (const Keepout &keepout : drive.keepouts)
	{
		const int body = system.Find(keepout.body);
		if (body < 0)
			return {std::nullopt, Reason::NoSuchBody};
		keeps.push_back({static_cast<std::size_t>(body), keepout.radius});
	}
	const glm::dvec3 start = from - planner.CarrierAt(now);
	const double distance = glm::distance(
	    from, planner.target < 0 ? target.place
	                             : planner.Where(static_cast<std::size_t>(planner.target), now));
	const auto name = [&](int body)
	{ return body < 0 ? std::string{} : system.bodies[static_cast<std::size_t>(body)].name; };
	const auto settled = [&](Solved solved)
	{
		const double whole = static_cast<double>(solved.steps) * fixedStep;
		std::vector<CruisePush> pushes =
		    planner.MotionOver(solved.course.points, now + whole).Pushes(solved.course.points, whole);
		return Settlement{SettledCruise{
		    std::move(solved.course.points), solved.steps, name(planner.carrier),
		    planner.drive.departureClearance, planner.drive.arrivalClearance, solved.course.length,
		    planner.leaving, planner.Arriving(now + whole), std::move(pushes)}};
	};

	const bool checks = Crosses(drive) || (drive.profile && !keeps.empty());
	for (int round = 0;; ++round)
	{
		std::optional<Solved> solved =
		    Solve(planner, start, fixedStep, CruiseSeconds(planner.drive, distance));
		if (!solved)
			return {std::nullopt, planner.round.empty() ? Reason::NoCourse : Reason::InsideRadius};
		if (!checks)
			return settled(*std::move(solved));
		const Checked checked = Check(planner, *solved, keeps, fixedStep);
		if (!checked.inside)
			return settled(*std::move(solved));
		if (round == rounds)
			return {std::nullopt, Reason::InsideRadius};
		planner.drive.departureClearance =
		    std::max(planner.drive.departureClearance, checked.departure);
		planner.drive.arrivalClearance = std::max(planner.drive.arrivalClearance, checked.arrival);

		// Gone round at its own size first, then grown by as far within it as the drive still thrust.
		for (const Kept &within : checked.round)
			if (const auto found = std::ranges::find(planner.round, within.body, &Kept::body);
			    found != planner.round.end())
				found->radius += within.radius;
			else
				planner.round.push_back(*std::ranges::find(keeps, within.body, &Kept::body));
	}
}


double CruiseSeconds(const CruiseDrive &drive, double metres)
{
	if (metres <= 0.0)
		return 0.0;
	if (drive.profile)
		return CrossedSeconds(*drive.profile, CrossingOf(drive, metres), metres);
	return double{drive.seconds} * std::pow(metres / drive.reference, double{drive.exponent});
}


std::optional<Reason> TravellerRefusal(
    const entt::registry &registry, entt::entity traveller, const Jettison::Sim::Controller &sender)
{
	if (!registry.valid(traveller))
		return Reason::NoSuchEntity;
	if (!Jettison::Sim::MayCommand(registry, traveller, sender))
		return Reason::NotController;
	const auto *inSystem = registry.try_get<Jettison::Sim::InFrame>(traveller);
	if (!inSystem || inSystem->frame == Jettison::Sim::kNoFrame)
		return registry.all_of<OnLane>(traveller) ? Reason::OnLane : Reason::InNoSystem;
	if (registry.all_of<Cruising>(traveller))
		return Reason::AlreadyCruising;
	return std::nullopt;
}


bool Crosses(const CruiseDrive &drive)
{
	return drive.profile && drive.crossingAcceleration > 0.0f &&
	       (drive.departureClearance > 0.0 || drive.arrivalClearance > 0.0);
}


void CheckCruiseDrive(std::string_view name, const CruiseDrive &drive)
{
	if (!(drive.seconds > 0.0f) || !std::isfinite(drive.seconds) || !(drive.reference > 0.0) ||
	    !std::isfinite(drive.reference) || !(drive.exponent > 0.0f) || !(drive.exponent <= 1.0f))
		throw Jettison::Serialise::FormatError{std::format(
		    "Cruise drive '{}' has seconds or a reference that is not positive, or an exponent that "
		    "is not above 0 and at most 1",
		    name)};
	if (drive.profile)
		Jettison::Transit::CheckProfile(std::format("Cruise drive '{}'", name), *drive.profile);
	const bool crosses = drive.crossingAcceleration > 0.0f && std::isfinite(drive.crossingAcceleration);
	for (const double clearance : {drive.departureClearance, drive.arrivalClearance})
		if (!std::isfinite(clearance) || clearance < 0.0 || (clearance > 0.0 && !crosses))
			throw Jettison::Serialise::FormatError{std::format(
			    "Cruise drive '{}' has a clearance that is not finite and at least 0, or one with no "
			    "crossing acceleration above 0",
			    name)};
	for (const Keepout &keepout : drive.keepouts)
		if (!std::isfinite(keepout.radius) || !(keepout.radius > 0.0))
			throw Jettison::Serialise::FormatError{std::format(
			    "Cruise drive '{}' has a keepout about '{}' whose radius is not finite and above 0",
			    name, keepout.body)};
}


double CruiseTravel::ArrivalDistance(const Space::Body &body)
{
	return std::max(
	    (body.radius * kArrivalRadiusShare) + kArrivalStandoff,
	    std::sqrt(body.gravitationalParameter / kArrivalGravity));
}


std::optional<Destination> ClearOf(
    const Jettison::Sim::SimWorld &world, const Jettison::Physics::PhysicsWorld &physics,
    const Space::StarSystem &system, entt::entity ship, entt::entity station, std::string_view body)
{
	const entt::registry &registry = world.Registry();
	const auto *inSystem = registry.try_get<Jettison::Sim::InFrame>(ship);
	const auto *frame = registry.try_get<Jettison::Physics::LocalFrame>(ship);
	const auto *transform = registry.try_get<Jettison::Sim::Transform>(ship);
	const auto *rails = registry.try_get<Jettison::Physics::OnRails>(station);
	const auto *stationBody = registry.try_get<Jettison::Physics::Body>(station);
	if (!inSystem || inSystem->frame != Jettison::Sim::FrameId(system.name) || !frame || !transform ||
	    !rails || !stationBody)
		return std::nullopt;
	const int left = system.Find(rails->body);
	const int target = system.Find(body);
	if (left < 0 || target < 0)
		return std::nullopt;

	// Where the bodies are as the ship's Transform has it, a step on from Now after physics.
	const double now = physics.PlacedAt().value_or(world.Clock().Now());
	const std::vector<glm::dvec3> bodies = Space::EvaluateSystem(system, now);
	const Space::Body &leaving = system.bodies[static_cast<std::size_t>(left)];
	const glm::dvec3 centre = bodies[static_cast<std::size_t>(left)];
	const glm::dvec3 at = transform->position;
	if (!WithinReach(system, bodies, static_cast<std::size_t>(left), at))
		return std::nullopt;

	// A point just beyond its reach, on the side of the body to cruise to.
	const glm::dvec3 way = bodies[static_cast<std::size_t>(target)] - centre;
	const glm::dvec3 out = glm::length(way) > 1.0 ? glm::normalize(way) : glm::dvec3{0.0, 0.0, 1.0};
	const glm::dvec3 clear =
	    centre + out * (leaving.radius + CruiseTravel::kStationReach + kReachMargin);
	const glm::dvec3 origin = physics.FrameOrigin(inSystem->frame, frame->body, now);
	Destination flight;
	flight.offset = clear - origin;
	const Sphere sphere{
	    registry.get<Jettison::Sim::Transform>(station).position,
	    physics.ShapeRadius(stationBody->shape)};
	const Waypoints waypoints{{sphere}, kReachClearance};
	if (const std::optional<Course> course = waypoints.PlotCourse(at, clear))
		for (std::size_t point = 1; point + 1 < course->points.size(); ++point)
			flight.waypoints.push_back(course->points[point] - origin);
	return flight;
}


bool WithinReach(
    const Space::StarSystem &system, std::span<const glm::dvec3> bodies, std::size_t station,
    const glm::dvec3 &place)
{
	return glm::distance(place, bodies[station]) <
	       system.bodies[station].radius + CruiseTravel::kStationReach;
}


CruiseTravel &CruiseTravel::Attach(
    Jettison::Sim::SimWorld &world, const Jettison::Physics::PhysicsWorld &physics)
{
	RegisterTypes();

	// Shared by the commands and the system, which the world keeps for as long as it lives.
	std::shared_ptr<CruiseTravel> cruises{new CruiseTravel{physics}};
	world.RegisterComponent<CruiseDrive>();
	world.RegisterComponent<Cruising>();
	world.RegisterComponent<CameOut>();
	world.ShowInSnapshots<Cruising>();
	world.RegisterCommand<Cruise>([cruises](Jettison::Sim::SimWorld &target, const Cruise &command)
	                              { cruises->Start(target, command); });
	world.RegisterCommand<BreakOffCruise>(
	    [cruises](Jettison::Sim::SimWorld &target, const BreakOffCruise &command)
	    { cruises->BreakOff(target, command); });
	world.RegisterSystem(
	    {std::string{kSystemName},
	     Jettison::Ecs::TickPhase::Simulation,
	     Jettison::Ecs::Access::Of<
	         CruiseDrive, Jettison::Sim::InFrame, Jettison::Physics::OnRails, Jettison::Ai::Steered,
	         Jettison::Sim::Helm, Jettison::Physics::RunTimeFrame, GateSites, GeneratedSystem>()
	         .Writing<
	             Cruising, CameOut, Jettison::Sim::Transform, Jettison::Physics::Body,
	             Jettison::Physics::LocalFrame, Jettison::Physics::Velocity,
	             Jettison::Physics::FlightControls, Destination, Jettison::Sim::EventQueue>(),
	     {std::string{LaneTravel::kSystemName}},
	     [cruises, &world](entt::registry & /*registry*/, double /*fixedStep*/)
	     { cruises->Place(world); }},
	    // Until the step that places an arrival, each ship cruising to a body is where its course has
	    // it; one cruising to a ship is aimed where the ship is each step.
	    {.next =
	         [](const Jettison::Sim::SimWorld &target)
	     {
		     std::uint64_t next = std::numeric_limits<std::uint64_t>::max();
		     for (const auto [ship, cruising] : target.Registry().view<const Cruising>().each())
			     next = cruising.targetShip == entt::null
			                ? std::min(next, Jettison::Transit::StepBefore(cruising.arrivalStep))
			                : std::min(next, target.Clock().Step());
		     return next;
	     },
	     .skip =
	         [cruises](Jettison::Sim::SimWorld &target, std::uint64_t /*passed*/, double /*lastBegan*/)
	     { cruises->Skip(target); }});
	return *cruises;
}


void CruiseTravel::DefineStarSystem(Space::StarSystem system)
{
	m_systems.Define(std::move(system));
}


const Space::StarSystem *CruiseTravel::SystemIn(
    std::uint64_t frame, const entt::registry &registry) const
{
	return m_systems.Find(frame, registry);
}


void CruiseTravel::Start(Jettison::Sim::SimWorld &world, const Cruise &command) const
{
	Preparation prepared = Prepare(world, command);
	if (prepared.departure)
		Launch(world, command, *std::move(prepared.departure));
	else
		world.Events().Emit(CruiseRefused{command.ship, command.body, std::move(prepared.refusal)});
}


Preparation CruiseTravel::Prepare(const Jettison::Sim::SimWorld &world, const Cruise &command) const
{
	const entt::registry &registry = world.Registry();
	const auto refuse = [](Reason reason, std::vector<Jettison::Sim::ReasonArgument> arguments = {})
	{ return Preparation{std::nullopt, Jettison::Sim::MakeReason(reason, std::move(arguments))}; };
	const entt::entity ship = command.ship;
	if (const std::optional<Reason> reason = TravellerRefusal(registry, ship, command.sender))
		return refuse(*reason);
	const auto *inSystem = registry.try_get<const Jettison::Sim::InFrame>(ship);
	const auto *body = registry.try_get<const Jettison::Physics::Body>(ship);
	const auto *drive = registry.try_get<const CruiseDrive>(ship);
	const auto *transform = registry.try_get<const Jettison::Sim::Transform>(ship);
	if (!body || body->kind != Jettison::Physics::BodyKind::Dynamic || !drive || !transform ||
	    registry.all_of<Jettison::Physics::OnRails>(ship))
		return refuse(Reason::CannotCruise);
	const Space::StarSystem *pSystem = m_systems.Find(inSystem->frame, registry);
	if (!pSystem)
		return refuse(Reason::SystemUndefined);
	const Space::StarSystem &system = *pSystem;

	// What it cruises to: a body of its system, or a ship placed in it.
	CruiseTarget aim;
	const entt::entity targetShip = command.targetShip;
	int targetIndex = -1;
	if (targetShip != entt::null)
	{
		const auto *targetIn = registry.valid(targetShip)
		                           ? registry.try_get<const Jettison::Sim::InFrame>(targetShip)
		                           : nullptr;
		const auto *targetPlace =
		    targetIn ? registry.try_get<const Jettison::Sim::Transform>(targetShip) : nullptr;
		if (targetShip == ship || !targetPlace || targetIn->frame != inSystem->frame)
			return refuse(Reason::NoSuchTarget);
		aim.place = targetPlace->position;
		if (const auto *targetFrame = registry.try_get<const Jettison::Physics::LocalFrame>(targetShip))
			aim.frame = targetFrame->body;
		if (const auto *moving = registry.try_get<const Jettison::Physics::Velocity>(targetShip))
			aim.velocity = glm::dvec3{moving->linear};
	}
	else
	{
		targetIndex = system.Find(command.body);
		if (targetIndex < 0)
			return refuse(
			    Reason::NoSuchBody, {Jettison::Sim::ReasonArgument::Identifier(system.name),
			                         Jettison::Sim::ReasonArgument::Identifier(command.body)});
		aim.body = command.body;
	}

	// The step the ship's Transform and Velocity belong to: a step on from the clock's for a cruise
	// prepared after physics, as a station's frame moves hundreds of metres a step with its planet.
	const double now = world.Clock().Now();
	const std::uint64_t departure =
	    world.Clock().Step() + (m_physics.PlacedAt().value_or(now) > now ? 1 : 0);
	const double t0 = world.Clock().TimeAt(departure);
	const glm::dvec3 from = transform->position;
	const std::vector<glm::dvec3> placedBodies = Space::EvaluateSystem(system, t0);
	for (std::size_t station = 0; station < system.bodies.size(); ++station)
		if (system.bodies[station].kind == Space::BodyKind::Station &&
		    WithinReach(system, placedBodies, station, from))
			return refuse(
			    Reason::NearStation,
			    {Jettison::Sim::ReasonArgument::Identifier(system.bodies[station].name)});
	if (targetIndex >= 0 &&
	    glm::distance(from, placedBodies[static_cast<std::size_t>(targetIndex)]) <
	        ArrivalDistance(system.bodies[static_cast<std::size_t>(targetIndex)]) + kStationReach)
		return refuse(Reason::AlreadyThere, {Jettison::Sim::ReasonArgument::Identifier(command.body)});
	if (targetIndex < 0 && glm::distance(from, aim.place) < kShipStandoff + kStationReach)
		return refuse(Reason::AlreadyThere);

	const auto *frame = registry.try_get<const Jettison::Physics::LocalFrame>(ship);
	const auto *moving = registry.try_get<const Jettison::Physics::Velocity>(ship);
	Settlement settlement = SettleCruise(
	    system, *drive, from, frame ? std::string_view{frame->body} : std::string_view{},
	    moving ? glm::dvec3{moving->linear} : glm::dvec3{0.0}, aim, t0, world.FixedStep());
	if (!settlement.cruise)
		return refuse(settlement.refusal, {Jettison::Sim::ReasonArgument::Identifier(command.body)});
	return Preparation{
	    Departure{
	        *std::move(settlement.cruise),
	        targetIndex >= 0
	            ? system.bodies[Space::ArrivalFrame(system, static_cast<std::size_t>(targetIndex))].name
	            : aim.frame,
	        departure},
	    {}};
}


void CruiseTravel::Launch(
    Jettison::Sim::SimWorld &world, const Cruise &command, Departure departure) const
{
	entt::registry &registry = world.Registry();
	const entt::entity ship = command.ship;
	const CruiseDrive &drive = registry.get<const CruiseDrive>(ship);
	SettledCruise &settled = departure.settled;

	Cruising cruising;
	cruising.target = command.targetShip == entt::null ? command.body : std::string{};
	cruising.frame = std::move(departure.frame);
	cruising.targetShip = command.targetShip;
	cruising.carrier = std::move(settled.carrier);
	cruising.course = std::move(settled.course);
	cruising.departureStep = departure.step;
	cruising.arrivalStep = departure.step + settled.steps;
	cruising.body = Jettison::Transit::TakeOut(registry, ship);
	cruising.profile = drive.profile;
	cruising.departureClearance = settled.departureClearance;
	cruising.arrivalClearance = settled.arrivalClearance;
	cruising.crossingAcceleration = drive.crossingAcceleration;
	cruising.departureVelocity = settled.departureVelocity;
	cruising.arrivalVelocity = settled.arrivalVelocity;
	registry.remove<CameOut>(ship);

	world.Events().Emit(
	    CruiseStarted{
	        ship, cruising.target, static_cast<double>(settled.steps) * world.FixedStep(),
	        settled.length, cruising.arrivalStep});
	registry.emplace_or_replace<Cruising>(ship, std::move(cruising));
}


void CruiseTravel::BreakOff(Jettison::Sim::SimWorld &world, const BreakOffCruise &command) const
{
	entt::registry &registry = world.Registry();
	const auto refuse = [&](Reason reason)
	{
		world.Events().Emit(
		    CruiseRefused{command.ship, std::string{}, Jettison::Sim::MakeReason(reason, {})});
	};
	if (!registry.valid(command.ship))
		return refuse(Reason::NoSuchEntity);
	if (!Jettison::Sim::MayCommand(registry, command.ship, command.sender))
		return refuse(Reason::NotController);
	const auto *inSystem = registry.try_get<Jettison::Sim::InFrame>(command.ship);
	const Space::StarSystem *pSystem = inSystem ? m_systems.Find(inSystem->frame, registry) : nullptr;
	if (!registry.all_of<Cruising>(command.ship) || !pSystem)
		return refuse(Reason::NotCruising);
	Leave(world, command.ship, *pSystem);
}


void CruiseTravel::Leave(
    Jettison::Sim::SimWorld &world, entt::entity ship, const Space::StarSystem &system) const
{
	entt::registry &registry = world.Registry();
	const Cruising cruising = registry.get<const Cruising>(ship);

	// Moving as its cruise had it over the last step, relative to its carrier, whose frame it comes
	// out in; still in the step it set out in, as it left.
	const int carrier = system.Find(cruising.carrier);
	const double step = world.FixedStep();
	const std::uint64_t ending = world.Clock().Step();
	const auto relative = [&](std::uint64_t at, double time)
	{
		const glm::dvec3 origin =
		    carrier < 0 ? glm::dvec3{0.0}
		                : Space::EvaluateBody(system, static_cast<std::size_t>(carrier), time);
		return Underway(cruising, origin, at, step).position - origin;
	};
	glm::dvec3 velocity = cruising.departureVelocity;
	if (ending > cruising.departureStep)
		velocity =
		    (relative(ending, world.Clock().Now()) - relative(ending - 1, world.Clock().Now() - step)) /
		    step;
	Jettison::Transit::BringOut(
	    registry, ship, registry.get<const Jettison::Sim::Transform>(ship), cruising.body,
	    cruising.carrier);
	registry.get<Jettison::Physics::Velocity>(ship).linear = glm::vec3{velocity};
	registry.remove<Cruising>(ship);
	world.Events().Emit(CruiseBrokenOff{ship, cruising.target});
}


glm::dvec3 CruiseTravel::FrameOrigin(std::uint64_t system, const std::string &frame, double time) const
{
	return frame.empty() ? glm::dvec3{0.0} : m_physics.FrameOrigin(system, frame, time);
}


std::vector<entt::entity> CruiseTravel::Waiting(
    const Jettison::Sim::SimWorld &world, double endsAt) const
{
	const entt::registry &registry = world.Registry();
	std::vector<entt::entity> waiting;
	for (const auto [ship, cameOut, transform, inFrame, body] :
	     registry
	         .view<
	             const CameOut, const Jettison::Sim::Transform, const Jettison::Sim::InFrame,
	             const Jettison::Physics::Body>()
	         .each())
	{
		if (registry.any_of<Destination, Jettison::Physics::OnRails, Cruising, Jettison::Sim::Helm>(
		        ship) ||
		    !m_systems.Find(inFrame.frame, registry))
			continue;
		const auto *frame = registry.try_get<Jettison::Physics::LocalFrame>(ship);
		const std::string local = frame ? frame->body : std::string{};
		if (local == cameOut.frame && !body.sensor &&
		    glm::distance(
		        transform.position - FrameOrigin(inFrame.frame, local, endsAt), cameOut.offset) <=
		        kStillThere)
			waiting.push_back(ship);
	}
	Jettison::Sim::SortByEntity(waiting);
	return waiting;
}


void CruiseTravel::Skip(Jettison::Sim::SimWorld &world) const
{
	entt::registry &registry = world.Registry();

	// As the last step passed over placed them: it ended at the clock's count and time.
	const std::uint64_t ending = world.Clock().Step();
	const double endsAt = world.Clock().Now();
	for (const auto [ship, cruising, inFrame] :
	     registry.view<const Cruising, const Jettison::Sim::InFrame>().each())
	{
		const Space::StarSystem *pSystem = m_systems.Find(inFrame.frame, registry);
		JETTISON_VERIFY(pSystem != nullptr);
		const Space::StarSystem &starSystem = *pSystem;
		const int carrier = starSystem.Find(cruising.carrier);
		const glm::dvec3 origin =
		    carrier < 0 ? glm::dvec3{0.0}
		                : Space::EvaluateBody(starSystem, static_cast<std::size_t>(carrier), endsAt);
		registry.emplace_or_replace<Jettison::Sim::Transform>(
		    ship, Underway(cruising, origin, ending, world.FixedStep()));
	}
}


void CruiseTravel::Place(Jettison::Sim::SimWorld &world) const
{
	entt::registry &registry = world.Registry();
	const std::vector<entt::entity> ships = Jettison::Sim::InEntityOrder<Cruising>(registry);
	if (ships.empty())
		return;

	// The step being run ends at the next count, and at this time.
	const std::uint64_t ending = world.Clock().Step() + 1;
	const double endsAt = world.Clock().TimeAt(world.Clock().Step() + 1);

	// What each arrival comes out clear of, gathered at the first: what is already in the systems
	// the ships cruise in, and each arrival once it is placed; and the ships waiting where they came
	// out, which an arrival there moves off.
	std::optional<std::vector<Jettison::Transit::Occupant>> occupants;
	std::optional<std::vector<entt::entity>> waiting;
	for (const entt::entity ship : ships)
	{
		const Cruising &cruising = registry.get<const Cruising>(ship);
		const std::uint64_t system = registry.get<const Jettison::Sim::InFrame>(ship).frame;
		const Space::StarSystem *pSystem = m_systems.Find(system, registry);
		const int carrier = pSystem ? pSystem->Find(cruising.carrier) : -1;
		const int target = pSystem ? pSystem->Find(cruising.target) : -1;
		const bool toShip = cruising.targetShip != entt::null;
		if (!pSystem || (!toShip && target < 0) || (carrier < 0 && !cruising.carrier.empty()))
			throw std::invalid_argument{std::format(
			    "Ai: entity {:#x} cruises to '{}' by '{}' in a system {}", entt::to_integral(ship),
			    cruising.target, cruising.carrier, pSystem ? "without those bodies" : "not defined")};
		const Space::StarSystem &starSystem = *pSystem;
		const glm::dvec3 origin =
		    carrier < 0 ? glm::dvec3{0.0}
		                : Space::EvaluateBody(starSystem, static_cast<std::size_t>(carrier), endsAt);

		// A ship cruised to is followed while it is placed in the system; once it is not, the cruise
		// is broken off where it is.
		std::optional<glm::dvec3> aimed;
		const Jettison::Sim::Transform *quarry = nullptr;
		if (toShip)
		{
			const entt::entity followed = cruising.targetShip;
			const auto *inFrame =
			    registry.valid(followed) ? registry.try_get<Jettison::Sim::InFrame>(followed) : nullptr;
			quarry = inFrame && inFrame->frame == system
			             ? registry.try_get<Jettison::Sim::Transform>(followed)
			             : nullptr;
			if (!quarry)
			{
				Leave(world, ship, starSystem);
				continue;
			}
			aimed = Aimed(cruising, quarry->position - origin);
		}

		if (ending < cruising.arrivalStep)
		{
			registry.emplace_or_replace<Jettison::Sim::Transform>(
			    ship, Underway(cruising, origin, ending, world.FixedStep(), aimed));
			continue;
		}

		if (!occupants)
		{
			std::vector<std::uint64_t> inSystems;
			inSystems.reserve(ships.size());
			for (const entt::entity other : ships)
				inSystems.push_back(registry.get<const Jettison::Sim::InFrame>(other).frame);
			occupants = Jettison::Transit::Occupants(registry, m_physics, inSystems);
			waiting = Waiting(world, endsAt);
		}
		const glm::dvec3 end = origin + (aimed ? *aimed : cruising.course.back());
		const glm::dvec3 ahead =
		    (quarry ? quarry->position
		            : Space::EvaluateBody(starSystem, static_cast<std::size_t>(target), endsAt)) -
		    end;
		Jettison::Sim::Transform place{
		    end, Facing(glm::length(ahead) > 0.0 ? glm::normalize(ahead) : glm::dvec3{0.0, 0.0, -1.0})};
		const double radius = m_physics.ShapeRadius(cruising.body.shape);
		place.position = Jettison::Transit::ClearPlace(
		    *occupants, system, place, radius, LaneTravel::kArrivalClearance);
		occupants->push_back({system, place.position, radius});

		// Moving off: a ship waiting where it came out, in this one's place, is flown further from it.
		for (const entt::entity other : *waiting)
		{
			if (!registry.all_of<CameOut>(other) ||
			    registry.get<const Jettison::Sim::InFrame>(other).frame != system)
				continue;
			const glm::dvec3 at = registry.get<const Jettison::Sim::Transform>(other).position;
			const double reach =
			    radius +
			    m_physics.ShapeRadius(registry.get<const Jettison::Physics::Body>(other).shape) +
			    LaneTravel::kArrivalClearance;
			if (glm::distance(at, end) >= reach)
				continue;
			const glm::dvec3 away = at - place.position;
			const glm::dvec3 off = glm::length(away) > 0.0
			                           ? glm::normalize(away)
			                           : place.orientation * glm::dvec3{1.0, 0.0, 0.0};
			const auto *otherFrame = registry.try_get<Jettison::Physics::LocalFrame>(other);
			Destination clear;
			clear.offset = at + (off * kMoveOffDistance) -
			               FrameOrigin(system, otherFrame ? otherFrame->body : std::string{}, endsAt);
			registry.emplace_or_replace<Destination>(other, std::move(clear));
			registry.remove<CameOut>(other);
		}

		// In the frame it was cruised to, or a ship's frame now, moving as that ship does in it.
		std::string frame = cruising.frame;
		glm::vec3 velocity{0.0f};
		if (quarry)
		{
			const auto *quarryFrame =
			    registry.try_get<Jettison::Physics::LocalFrame>(cruising.targetShip);
			frame = quarryFrame ? quarryFrame->body : std::string{};
			if (const auto *moving = registry.try_get<Jettison::Physics::Velocity>(cruising.targetShip))
				velocity = moving->linear;
		}
		Jettison::Transit::BringOut(registry, ship, place, cruising.body, frame);
		registry.get<Jettison::Physics::Velocity>(ship).linear = velocity;
		registry.emplace_or_replace<CameOut>(
		    ship, CameOut{frame, place.position - FrameOrigin(system, frame, endsAt)});
		const std::string body = cruising.target;
		registry.remove<Cruising>(ship);
		world.Events().Emit(CruiseEnded{ship, body});
	}
}
} // namespace Manifest::Space
