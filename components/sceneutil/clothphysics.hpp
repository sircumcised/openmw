#ifndef OPENMW_COMPONENTS_SCENEUTIL_CLOTHPHYSICS_H
#define OPENMW_COMPONENTS_SCENEUTIL_CLOTHPHYSICS_H

// NerevarMoon: simulated cloaks on an actor. A cloak with "<model>.cloth" next to it brings bones (grafted under Bip01
// of the actor's skeleton, see hairhelmet.hpp) that a Cloak (clothsolver.hpp) moves once the body is posed. The cloth
// falls on capsules fitted to what the actor wears. Wind and work queue are those of the hair (hairphysics.hpp).

#include <string>
#include <string_view>
#include <vector>

#include <osg/Object>
#include <osg/ref_ptr>

#include <components/vfs/pathutil.hpp>

#include "hairphysics.hpp"

namespace SceneUtil::Cloth
{
    /// Looks for "<modelPath>.cloth" and keeps it with the model. Call before the model is optimised: its bones must
    /// stay. False when there is none, or when it is broken (logged): the cloak then hangs stiff from Bip01.
    bool attachDocument(osg::Node& model, const VFS::Manager& vfs, std::string_view modelPath);

    /// Starts the cloth of `part`, whose bones are already on the skeleton. It stops when the last reference to the
    /// result goes: keep it with the attached part. Null when the part has no document.
    osg::ref_ptr<osg::Object> start(const osg::Node& part, Skeleton& skeleton);

    /// What the actor wears, as Hair::setWorn has it. Costs nothing when the actor has no simulated cloak.
    void setWorn(Skeleton& skeleton, const std::vector<Hair::Part>& parts);

    /// The model to wear in the place of `model` over this cuirass, by "<model>.cuts" (see findCut in
    /// clothdocument.hpp). Empty when there is none.
    VFS::Path::Normalized cutFor(const VFS::Manager& vfs, VFS::Path::NormalizedView model, std::string_view cuirass);
}

#endif
