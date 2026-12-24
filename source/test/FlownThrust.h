#pragma once

#include <jettison/transit/Path.h>
#include <jettison/transit/Profile.h>
#include <manifest/space/Cruise.h>

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace Manifest::Test
{
// What a cruise's drive thrusts, measured from where its ship is and nothing of how it is priced: the
// second differences of its places at a thousand even times between its two crossings. The jump in its
// velocity at each point of a bend is spread over the curve the points stand for, half the shorter leg
// beside it each way. `place` gives where the ship is as the step ending at a count ends, relative to
// the cruise's carrier, and is asked in order.
template <typename Place>
std::vector<Space::CruisePush> FlownThrust(
    const Space::Cruising &cruising, double fixedStep, const Place &place)
{
	const std::vector<glm::dvec3> &course = cruising.course;
	const Jettison::Transit::MotionProfile thrusters{
	    cruising.crossingAcceleration, 0.0f, cruising.crossingAcceleration, {}};
	const auto crossed = [&](double clearance)
	{
		return clearance > 0.0
		           ? static_cast<std::uint64_t>(
		                 Jettison::Transit::Seconds(
		                     thrusters, std::min(clearance, Jettison::Transit::Length(course) / 2.0)) /
		                 fixedStep)
		           : 0;
	};
	constexpr std::size_t kStretches = 1000;
	const std::uint64_t from = cruising.departureStep + 1 + crossed(cruising.departureClearance);
	const std::uint64_t to = cruising.arrivalStep - 1 - crossed(cruising.arrivalClearance);
	const std::uint64_t each = (to - from) / kStretches;
	const double seconds = static_cast<double>(each) * fixedStep;
	const double whole = static_cast<double>(cruising.arrivalStep - cruising.departureStep) * fixedStep;

	// Where it is, and how far along its course, its drift taken off.
	std::vector<glm::dvec3> places;
	std::vector<double> covered;
	for (std::size_t at = 0; at <= kStretches; ++at)
	{
		const std::uint64_t step = from + (at * each);
		places.push_back(place(step));
		const glm::dvec3 onCourse =
		    places.back() - Jettison::Transit::Drift(
		                        cruising.departureVelocity, cruising.arrivalVelocity, whole,
		                        static_cast<double>(step - cruising.departureStep) * fixedStep);
		double nearest = std::numeric_limits<double>::infinity();
		double before = 0.0;
		covered.push_back(0.0);
		for (std::size_t point = 1; point < course.size(); ++point)
		{
			const glm::dvec3 leg = course[point] - course[point - 1];
			const double metres = glm::length(leg);
			if (!(metres > 0.0))
				continue;
			const double along =
			    std::clamp(glm::dot(onCourse - course[point - 1], leg) / metres, 0.0, metres);
			const double off = glm::distance(onCourse, course[point - 1] + (leg * (along / metres)));
			if (off < nearest)
			{
				nearest = off;
				covered.back() = before + along;
			}
			before += metres;
		}
	}

	std::vector<glm::dvec3> thrust(places.size());
	for (std::size_t at = 1; at < kStretches; ++at)
		thrust[at] =
		    ((places[at + 1] - places[at]) - (places[at] - places[at - 1])) / (seconds * seconds);
	double corner = 0.0;
	for (std::size_t point = 1; point + 1 < course.size(); ++point)
	{
		const double into = glm::distance(course[point], course[point - 1]);
		const double out = glm::distance(course[point + 1], course[point]);
		corner += into;
		const auto passed =
		    static_cast<std::size_t>(std::ranges::upper_bound(covered, corner) - covered.begin());
		if (passed < 3 || passed + 2 > kStretches)
			continue;
		const glm::dvec3 jump =
		    (thrust[passed - 1] - thrust[passed - 2]) + (thrust[passed] - thrust[passed + 1]);
		thrust[passed - 1] = thrust[passed - 2];
		thrust[passed] = thrust[passed + 1];
		const double reach = std::min(into, out) / 2.0;
		auto first = static_cast<std::size_t>(
		    std::ranges::lower_bound(covered, corner - reach) - covered.begin());
		auto last = static_cast<std::size_t>(
		    std::ranges::lower_bound(covered, corner + reach) - covered.begin());
		if (first == last)
		{
			first = passed - 1;
			last = passed + 1;
		}
		for (std::size_t at = first; at < last; ++at)
			thrust[at] += jump / static_cast<double>(last - first);
	}

	// No harder than the profile thrusts there, its boost half at each end, but for longer. The half
	// stretch at each end no difference is centred on goes with the one beside it.
	std::vector<Space::CruisePush> pushes;
	for (std::size_t at = 1; at < kStretches; ++at)
	{
		const double ended = static_cast<double>(std::min(at, kStretches - at)) * seconds;
		const auto &profile = *cruising.profile;
		const double most = ended * 2.0 < double{profile.boostSeconds} ? profile.boostAcceleration
		                                                               : profile.sustainedAcceleration;
		const double asked = glm::length(thrust[at]);
		pushes.push_back({std::min(asked, most), seconds * std::max(1.0, asked / most)});
	}
	pushes.front().seconds *= 1.5;
	pushes.back().seconds *= 1.5;
	return pushes;
}
} // namespace Manifest::Test
