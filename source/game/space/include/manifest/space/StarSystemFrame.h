#pragma once

#include <manifest/space/StarSystem.h>

namespace Jettison::Physics
{
class PhysicsWorld;
}

namespace Jettison::Sim
{
class SimWorld;
}

namespace Manifest::Space
{
// Defines a star system as the physics frame of its name (Jettison::Sim::FrameId,
// Jettison::Physics::FrameModel): its bodies are what rails and local frames name
// (Jettison::Physics::OnRails, Jettison::Physics::LocalFrame), each where its orbit has it and turned
// as it spins, or as a jump point faces (Space::BodyOrientation); and its gravity is each body with a
// gravitational parameter pulling as a point mass, and as one whose mass is all within the point's
// distance from its centre, inside its radius. The system has to be resolved (Space::Resolve), as
// reading one does. Throws std::invalid_argument for one that is not, or has no name or bodies, or
// whose frame is already defined.
void DefineStarSystem(Jettison::Physics::PhysicsWorld &physics, Space::StarSystem system);

// Lets the world add gate sites to the star systems given (GateSites, L11), and generate systems of
// its own (GeneratedSystem, L12), while it runs, by Jettison's frames defined while the world runs
// (Jettison::Physics::PhysicsWorld::AttachRunTimeFrames): registers GateSites and GeneratedSystem as
// components, and makes the frame of a system an entity holds, as a Jettison::Physics::RunTimeFrame
// with its GateSites, or with its GeneratedSystem and any GateSites, as DefineStarSystem does from its
// definition with them (WithSites); a system no entity holds keeps the frame DefineStarSystem gave
// it. A holder of a system given with no GateSites, or with a GeneratedSystem too, or of a system
// neither given nor generated, makes no frame (std::invalid_argument), and a save holding one does
// not load. Throws as AttachRunTimeFrames does.
void AttachGateSites(
    Jettison::Sim::SimWorld &world, Jettison::Physics::PhysicsWorld &physics,
    Space::StarSystems systems);
} // namespace Manifest::Space
