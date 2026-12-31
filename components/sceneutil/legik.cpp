#include "legik.hpp"

#include <osg/Math>
#include <osg/Matrixd>

#include <algorithm>
#include <cmath>

namespace SceneUtil::LegIk
{
    namespace
    {
        constexpr double sSoftPart = 0.04;
        constexpr double sStraightPart = 0.05;
        // Sideways bend, in leg lengths, up to which a knee behind `front` is bent backwards, and from which it is
        // `front` that is wrong: the toes of a foot in the air can point down and back
        constexpr double sBackwardBend = 0.08;
        constexpr double sTrueBend = 0.15;
        const double sMaxTwist = 60.0 * osg::PI / 180.0;
        const double sMaxSlope = 40.0 * osg::PI / 180.0;

        osg::Vec3d perpendicularTo(const osg::Vec3d& v, const osg::Vec3d& axis)
        {
            return v - axis * (v * axis);
        }

        osg::Vec3d normalized(osg::Vec3d v, const osg::Vec3d& fallback)
        {
            return v.normalize() > 1e-9 ? v : fallback;
        }

        osg::Vec3d anyPerpendicular(const osg::Vec3d& axis)
        {
            const osg::Vec3d other = std::abs(axis.x()) < 0.7 ? osg::Vec3d(1, 0, 0) : osg::Vec3d(0, 1, 0);
            return normalized(perpendicularTo(other, axis), osg::Vec3d(0, 0, 1));
        }

        double fade(double value, double full, double none)
        {
            const double t = std::clamp((value - none) / (full - none), 0.0, 1.0);
            return t * t * (3.0 - 2.0 * t);
        }

        // Rotation from the reference axes to axes with X along `segment` and Z on the hinge side
        osg::Quat frame(const osg::Vec3d& segment, const osg::Vec3d& hinge)
        {
            const osg::Vec3d x = normalized(segment, osg::Vec3d(0, 0, -1));
            const osg::Vec3d z = normalized(perpendicularTo(hinge, x), anyPerpendicular(x));
            const osg::Vec3d y = z ^ x;
            return osg::Matrixd(x.x(), x.y(), x.z(), 0, y.x(), y.y(), y.z(), 0, z.x(), z.y(), z.z(), 0, 0, 0, 0, 1)
                .getRotate();
        }
    }

    double softReach(double distance, double current, double length)
    {
        const double start = std::max(length * (1.0 - sSoftPart), std::min(current, length));
        if (distance <= start)
            return distance;
        const double range = length - start;
        if (range < length * 1e-6)
            return length;
        return start + range * (1.0 - std::exp(-(distance - start) / range));
    }

    osg::Vec3d bendDirection(const Leg& leg, const osg::Vec3d& forward)
    {
        const osg::Vec3d down = normalized(leg.mAnkle - leg.mHip, osg::Vec3d(0, 0, -1));
        const osg::Vec3d front = normalized(perpendicularTo(forward, down), anyPerpendicular(down));
        osg::Vec3d bend = perpendicularTo(leg.mKnee - leg.mHip, down);
        const double length = (leg.mKnee - leg.mHip).length() + (leg.mAnkle - leg.mKnee).length();
        bend -= front * std::min(0.0, bend * front)
            * fade(bend.length(), length * sBackwardBend, length * sTrueBend);
        // Up to sBackwardBend the bend is never opposite to `front`, so the sum below is not zero. Beyond it, only a
        // bend exactly opposite to `front` can give zero, and `front` is used then.
        bend += front * std::max(0.0, length * sStraightPart - bend.length());
        return normalized(bend, front);
    }

    Solution solve(const Leg& leg, const osg::Vec3d& goal, const osg::Vec3d& forward)
    {
        const double upper = (leg.mKnee - leg.mHip).length();
        const double lower = (leg.mAnkle - leg.mKnee).length();
        const double length = upper + lower;
        if (upper < 1e-6 || lower < 1e-6)
            return Solution{ osg::Quat(), osg::Quat(), leg.mKnee, leg.mAnkle };

        const double current = (leg.mAnkle - leg.mHip).length();
        const osg::Vec3d down = normalized(leg.mAnkle - leg.mHip, osg::Vec3d(0, 0, -1));
        const osg::Vec3d newDown = normalized(goal - leg.mHip, down);
        double reach = softReach((goal - leg.mHip).length(), current, length);
        // The leg does not fold more than this, unless the animation already does
        reach = std::max(reach, std::min(current, length * 0.3));
        reach = std::max(reach, std::abs(upper - lower) + length * 1e-4);

        const osg::Vec3d bend = bendDirection(leg, forward);
        osg::Quat swing;
        swing.makeRotate(down, newDown);
        const osg::Vec3d newBend = normalized(perpendicularTo(swing * bend, newDown), anyPerpendicular(newDown));

        const double along
            = std::clamp((upper * upper + reach * reach - lower * lower) / (2.0 * reach), -upper, upper);
        const double aside = std::sqrt(std::max(0.0, upper * upper - along * along));

        Solution result;
        result.mKnee = leg.mHip + newDown * along + newBend * aside;
        result.mAnkle = leg.mHip + newDown * reach;

        const osg::Vec3d hinge = down ^ bend;
        const osg::Vec3d newHinge = newDown ^ newBend;
        result.mThigh = frame(leg.mKnee - leg.mHip, hinge).inverse() * frame(result.mKnee - leg.mHip, newHinge);
        result.mCalf = frame(leg.mAnkle - leg.mKnee, hinge).inverse() * frame(result.mAnkle - result.mKnee, newHinge);
        return result;
    }

    double goalConfidence(const Leg& leg, const osg::Vec3d& goal)
    {
        const double length = (leg.mKnee - leg.mHip).length() + (leg.mAnkle - leg.mKnee).length();
        if (length < 1e-6)
            return 0.0;
        const osg::Vec3d down = normalized(leg.mAnkle - leg.mHip, osg::Vec3d(0, 0, -1));
        const osg::Vec3d newDown = normalized(goal - leg.mHip, down);
        return fade((goal - leg.mHip).length() / length, 1.15, 1.5) * fade(down * newDown, 0.5, 0.0);
    }

    double limitTwist(double angle)
    {
        angle = std::remainder(angle, 2.0 * osg::PI);
        const double size = std::abs(angle);
        if (size <= sMaxTwist)
            return angle;
        return std::copysign(sMaxTwist * (osg::PI - size) / (osg::PI - sMaxTwist), angle);
    }

    osg::Quat alignToGround(const osg::Vec3d& normal, double weight)
    {
        const osg::Vec3d n = normalized(normal, osg::Vec3d(0, 0, 1));
        const osg::Vec3d axis = osg::Vec3d(0, 0, 1) ^ n;
        const double sine = axis.length();
        if (n.z() <= 0.0 || sine < 1e-6)
            return osg::Quat();
        const double angle = std::min(std::atan2(sine, n.z()), sMaxSlope) * std::clamp(weight, 0.0, 1.0);
        return osg::Quat(angle, axis / sine);
    }
}
