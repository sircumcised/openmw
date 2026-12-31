#ifndef OPENMW_COMPONENTS_SCENEUTIL_LEGIK_H
#define OPENMW_COMPONENTS_SCENEUTIL_LEGIK_H

// NerevarMoon: two-bone leg IK, pure maths (no scene graph). Every function works in one rigid space with +Z up.
// Rotations use the osg row-vector order: `a * b` turns by `a` first, then by `b`.

#include <osg/Quat>
#include <osg/Vec3d>

namespace SceneUtil::LegIk
{
    struct Leg
    {
        osg::Vec3d mHip;
        osg::Vec3d mKnee;
        osg::Vec3d mAnkle;
    };

    struct Solution
    {
        osg::Quat mThigh; // turn of the thigh about the hip, on top of its current orientation
        osg::Quat mCalf; // turn of the calf about the knee, on top of its current orientation
        osg::Vec3d mKnee;
        osg::Vec3d mAnkle;
    };

    /// Hip to ankle distance to use for a wanted `distance`. The last 4% of the leg's `length` is approached
    /// asymptotically, so the knee straightens without a snap. A pose that is already straighter than that
    /// (`current`) keeps its distance.
    double softReach(double distance, double current, double length);

    /// Unit direction, perpendicular to the hip-ankle line, in which the knee bends. It is the bend of the current
    /// pose; near full extension it turns to `forward`, and a knee bent backwards does not count. A knee bent by more
    /// than 15% of the leg's length keeps its side whatever `forward` says.
    osg::Vec3d bendDirection(const Leg& leg, const osg::Vec3d& forward);

    /// Moves the ankle to `goal` (or as near as the leg allows) and keeps the bend plane of the current pose.
    /// A goal equal to the current ankle gives identity rotations unless the knee is straight or bent backwards.
    Solution solve(const Leg& leg, const osg::Vec3d& goal, const osg::Vec3d& forward);

    /// 1 for a goal the leg can use, falling to 0 for a goal far out of reach (from 1.15 to 1.5 leg lengths) or away
    /// from the leg's current direction (from 60 to 90 degrees). Continuous.
    double goalConfidence(const Leg& leg, const osg::Vec3d& goal);

    /// Turn of a planted foot against the body, radians in any range. Kept up to 60 degrees, then falling to 0 at
    /// 180, so it never jumps from one side to the other.
    double limitTwist(double angle);

    /// Turn that takes a foot from flat ground to ground with this normal, 40 degrees at most, scaled by `weight`.
    /// Identity for a normal that does not point up.
    osg::Quat alignToGround(const osg::Vec3d& normal, double weight);
}

#endif
