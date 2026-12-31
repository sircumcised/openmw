#ifndef OPENMW_COMPONENTS_SCENEUTIL_HAIRDOCUMENT_H
#define OPENMW_COMPONENTS_SCENEUTIL_HAIRDOCUMENT_H

// NerevarMoon: simulated hair. What a hairstyle is made of ("<model>.hair.json") and what it lies on.
// Plain data with no scene graph, so that the solver can be tested on its own.
// Files and specs are in game units (70 to a metre, Z up). HairSolver works in metres with Y up.

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace SceneUtil::Hair
{
    using Vec3 = std::array<double, 3>;

    /// From the scalp (t = 0) to the tip (t = 1): root + (tip - root) * t ^ power.
    struct Curve
    {
        double mRoot = 0;
        double mTip = 0;
        double mPower = 1;
    };

    /// How the locks of a group move.
    struct Dynamics
    {
        Curve mStiffness; // radians a second
        Curve mCone{ 180, 180, 1 }; // degrees
        Curve mRadius{ 1, 1, 1 }; // game units
        Curve mMass{ 1, 1, 1 };
        double mDamping = 0; // 1/s
        double mGravity = 1;
        double mWind = 0; // 1/s
        double mStaticFriction = 0;
        double mKineticFriction = 0;
    };

    /// One lock: bones in a row, each the child of the one before, the first a child of the head.
    struct Chain
    {
        std::string mGroup;
        std::vector<std::string> mBones;
        std::vector<Vec3> mJoints; // one for each bone, in the space of the head
        std::optional<Vec3> mTip; // end of the last bone; none: as long as the last piece
        int mOnHead = 0; // pieces at the start that lie on the skull and are carried by the head
    };

    struct Document
    {
        double mUnitsPerMeter = 70;
        std::string mHead = "Bip01 Head";
        Vec3 mUp{ 0, 0, 1 }; // straight up in the space of the head, as the hair was modelled
        std::vector<Chain> mChains;
        std::map<std::string, Dynamics> mDynamics;
        double mInertiaLinear = 1;
        double mInertiaAngular = 1;
    };

    /// A tapered capsule between two bones. Offsets in the space of each bone, game units, as the radii.
    struct BodySpec
    {
        std::string mName;
        std::string mBone;
        std::string mToBone;
        Vec3 mOffsetA{};
        Vec3 mOffsetB{};
        double mRadiusA = 0;
        double mRadiusB = 0;
    };

    /// A point on the outer side of a shoulder plate. Place (game units) and direction in the space of its bone.
    struct PlatePoint
    {
        std::string mBone;
        Vec3 mPlace{};
        Vec3 mNormal{};
    };

    /// The bodies come first with skull, face and jaw, in this order: the solver counts on it.
    constexpr int sMostBodies = 32;
}

#endif
