#ifndef OPENMW_COMPONENTS_SCENEUTIL_HAIRPHYSICS_H
#define OPENMW_COMPONENTS_SCENEUTIL_HAIRPHYSICS_H

// NerevarMoon: simulated hair on an actor. A hair model with "<model>.hair.json" next to it brings bones for its locks
// (grafted onto the actor's skeleton, see hairhelmet.hpp) that HairSolver turns once the body is posed. The hair falls
// on the body and on the shoulder plates of what the actor wears.

#include <cstdint>
#include <string>
#include <memory>
#include <string_view>
#include <vector>

#include <osg/Matrixd>
#include <osg/Object>
#include <osg/Vec3f>
#include <osg/ref_ptr>

#include "hairdocument.hpp"
#include "hairworn.hpp"

namespace osg
{
    class Node;
}

namespace VFS
{
    class Manager;
}

namespace SceneUtil
{
    class Skeleton;
    class WorkQueue;
}

namespace SceneUtil::Hair
{
    /// Reads a "<model>.hair.json". Throws std::exception with what is wrong in it.
    Document parseDocument(const std::string& json);

    /// Looks for "<modelPath>.hair.json" and keeps it with the model. Call before the model is optimised: its bones must
    /// stay. False when there is none, or when it is broken (logged): the hair is then stiff.
    bool attachDocument(osg::Node& model, const VFS::Manager& vfs, std::string_view modelPath);

    /// Starts the hair of `part`, whose bones are already on the skeleton. The hair stops when the last reference to the
    /// result goes: keep it with the attached part. Null when the part has no document.
    osg::ref_ptr<osg::Object> start(const osg::Node& part, Skeleton& skeleton);

    /// Something that hair can fall on.
    struct Part
    {
        osg::Node* mNode = nullptr;
        bool mPlate = false; // a pauldron
    };
    /// What the actor wears, and the skin where it wears nothing; without head, hair, helmet, shield and weapon. Call it
    /// when that has changed. Costs nothing when the actor has no simulated hair.
    void setWorn(Skeleton& skeleton, const std::vector<Part>& parts);

    // ---- shared with the cloaks (clothphysics.cpp)

    /// What an actor wears, as it is in the rest pose of its skeleton.
    struct Outfit
    {
        WornMesh mMesh;
        RestPose mRest;
        std::uint64_t mHash = 0; // the same for actors who wear the same
    };
    /// False when the skeleton has no file or no Bip01 Head.
    bool readOutfit(Skeleton& skeleton, const std::vector<Part>& parts, Outfit& out);
    /// From the space of the actor (game units, Z up) to the space of the solvers: metres, Y up, less `origin`.
    osg::Matrixd toSolverSpace(const osg::Matrixd& world, const osg::Vec3d& origin);
    const std::shared_ptr<WorkQueue>& getWorkQueue();
    /// m/s, and degrees as WindSettings has them.
    void getWind(double& speed, double& heading);

    /// Where the hair is fitted to what is worn. Null: at once, in the calling thread.
    void setWorkQueue(std::shared_ptr<WorkQueue> queue);

    /// `strength`: wind speed of the weather, 0 to about 1. `direction`: where it blows to; its length does not count.
    void setWind(float strength, const osg::Vec3f& direction);
}

#endif
