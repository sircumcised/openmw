#ifndef OPENMW_COMPONENTS_SCENEUTIL_HAIRWORN_H
#define OPENMW_COMPONENTS_SCENEUTIL_HAIRWORN_H

// NerevarMoon: simulated hair. Fits the bodies that hair falls on to what the actor wears, and finds the outer side of
// the shoulder plates. No scene graph: hairphysics.cpp gathers the meshes.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "hairdocument.hpp"

namespace SceneUtil::Hair
{
    /// Place of a bone in the rest pose, in the space of the actor (game units, x right, y ahead, z up, feet at 0),
    /// and its axes there: mAxes[0] is where the bone's own x points, and so on. Lengths 1.
    struct RestBone
    {
        Vec3 mPlace{};
        std::array<Vec3, 3> mAxes{};
    };
    /// By lower-case node name, "bip01 head".
    using RestPose = std::map<std::string, RestBone>;

    /// All that is worn and the skin under it, at rest, as one mesh.
    struct WornMesh
    {
        std::vector<std::string> mBones; // lower-case node names
        std::vector<Vec3> mPlaces;
        std::vector<int> mMain; // for each place, the bone in mBones that carries it most
        std::vector<char> mPlate; // for each place, whether it belongs to a shoulder plate (a pauldron part)
        std::vector<std::uint32_t> mTriangles; // x3
    };

    struct Worn
    {
        std::vector<BodySpec> mBodies; // at most sMostBodies; skull, face and jaw first
        std::vector<PlatePoint> mPlates;
    };

    /// An empty mesh gives the bodies of a bare Nord. May run in a worker thread: takes long (tens of milliseconds).
    Worn fitWorn(const WornMesh& mesh, const RestPose& rest);
}

#endif
