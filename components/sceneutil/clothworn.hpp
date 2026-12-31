#ifndef OPENMW_COMPONENTS_SCENEUTIL_CLOTHWORN_H
#define OPENMW_COMPONENTS_SCENEUTIL_CLOTHWORN_H

// NerevarMoon: simulated cloaks. Fits the 20 capsules a cloak lies on to what the actor wears. Port of
// cloth-studio/src/xpbd/bip01Capsules.ts. No scene graph: hairphysics.cpp gathers the meshes.

#include <cstdint>
#include <vector>

#include "hairworn.hpp"

namespace SceneUtil::Cloth
{
    /// In the order the masks of a cloak count them. Offsets in the space of the bones and radii, game units.
    /// Shoulder plates are left out: the cloak goes under those. An empty mesh gives a bare body.
    std::vector<Hair::BodySpec> fitCapsules(const Hair::WornMesh& mesh, const Hair::RestPose& rest);
}

#endif
