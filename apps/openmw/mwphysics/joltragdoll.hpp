#ifndef OPENMW_MWPHYSICS_JOLTRAGDOLL_H
#define OPENMW_MWPHYSICS_JOLTRAGDOLL_H

// NerevarMoon: Jolt ragdoll description built from an actor's live Bip01 bones. Internal to joltworld.cpp.

#include <string>
#include <vector>

#include <Jolt/Jolt.h>

#include <Jolt/Physics/Ragdoll/Ragdoll.h>

#include "joltworld.hpp"

namespace MWPhysics
{
    struct RagdollBuild
    {
        JPH::Ref<JPH::RagdollSettings> mSettings;
        std::vector<std::string> mNames; // bone name per body index
        std::vector<float> mScales; // uniform scale of each bone's world matrix
        int mChest = -1; // body index of the chest
        int mPelvis = 0;
        std::vector<float> mMuscleTorque; // N m the motor of each constraint can apply at full strength
    };

    /// Null mSettings when a required bone is missing. Body i sits exactly at bone mNames[i]'s world transform.
    RagdollBuild makeRagdoll(const std::vector<RagdollBone>& bones, float massKg, JPH::ObjectLayer layer);

    /// The joint motors take the pose the ragdoll is in as their target. Call once, after CreateRagdoll.
    void holdRagdollPose(JPH::Ragdoll& ragdoll);

    /// Muscle tone: each joint's motor pulls towards the held pose with `strength` (0 to 1) of its torque in
    /// `torque` (RagdollBuild::mMuscleTorque). Zero turns the motors off: a limp ragdoll.
    void setRagdollMuscle(JPH::Ragdoll& ragdoll, const std::vector<float>& torque, float strength);
}

#endif
