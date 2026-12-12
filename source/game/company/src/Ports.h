#pragma once

#include <jettison/sim/SimWorld.h>

#include <manifest/command/Requests.h>
#include <manifest/content/Content.h>
#include <manifest/travel/Travel.h>
#include <manifest/world/Identities.h>

namespace Manifest::Company
{
// Registers StartPort, DeliverPort and AbandonPort and the ports' system (kPortSystem, L05) between
// pricing and the berths. The identities, the fleet and the content must outlive the world.
void RegisterPorts(
    Jettison::Sim::SimWorld &world, Command::Requests &requests, World::Identities &identities,
    Travel::Fleet &fleet, const Content::ContentSet &content);
} // namespace Manifest::Company
