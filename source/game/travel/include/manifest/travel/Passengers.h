#pragma once

#include <string>
#include <string_view>

#include <jettison/sim/SimWorld.h>

#include <manifest/command/Requests.h>
#include <manifest/content/Content.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Identities.h>
#include <manifest/world/Passengers.h>

namespace Manifest::Travel
{
// Passengers who pay a fare (L121, D-218; docs/travel.md, "Passengers"): parties of people wait at the
// stations for a ship to another by a time, in a scenario with passengers. Nobody bids: the first
// company to take a party has it.

// The command that takes a party aboard a ship docked where it waits: its people take room as the good
// ItemPassengers does and breathe the ship's air until they leave it, which they do of themselves as
// it docks where they are going, or anywhere once their fare has run out. Refused, writing nothing,
// for a ship the world does not have, or a party it never had (UnknownTarget); another company's ship
// (NotAuthorised); one not docked (NotDocked) or setting out (Travelling); a party taken already or
// that has given up (Closed), or waits elsewhere (WrongVenue); a ship flying itself (OnPolicy); a trip
// there refused for more than its fuel or its company's credits, as Travel would refuse it; a hold with
// no room for them (CapacityExceeded); and a ship whose air would not last everyone aboard the fastest
// it could be there and passengers.airSpareDays more, or that carries no one (InsufficientAir).
struct Board
{
	std::string partyId;
	std::string shipId;
};

// The command that puts a party off a docked ship short of where it is going: it pays nothing, its
// region has its fare back, and the company is marked for it (World::Conduct::PassengersFailed), but
// where the station they are bound for is gone or refuses the ship. Refused for a ship the world does
// not have or a party not aboard it (UnknownTarget), another company's ship (NotAuthorised), and one
// not docked (NotDocked) or setting out (Travelling).
struct PutOff
{
	std::string partyId;
	std::string shipId;
};

inline constexpr std::string_view kBoard = "Manifest.Travel.Board";
inline constexpr std::string_view kPutOff = "Manifest.Travel.PutOff";
inline constexpr std::uint32_t kPassengersVersion = 1;

// The system, by the name the step's table gives it: after manifest.rescue. A party aboard a ship
// docked where it is going leaves it and pays World::FareAt, the rest back to its region; one whose
// fare has run out leaves at any station the ship is docked at. As each simulation hour ends, the
// parties that have waited passengers.waitHours give up, their fare back, and each open station may
// list another (Content::PassengerTuning), drawn from the step and the station.
inline constexpr std::string_view kPassengerSystem = "manifest.passengers";

void RegisterPassengerCommandTypes();

// Register calls it. The fleet must outlive the world's last step, as the rest must.
void RegisterPassengers(
    Jettison::Sim::SimWorld &world, Command::Requests &requests, World::Identities &identities,
    const Fleet &fleet);
} // namespace Manifest::Travel
