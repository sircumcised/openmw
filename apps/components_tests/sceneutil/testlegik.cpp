#include <components/sceneutil/legik.hpp>

#include <osg/Math>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

namespace
{
    using namespace SceneUtil::LegIk;

    // Bone lengths of base_anim.nif
    constexpr double sThigh = 32.45;
    constexpr double sCalf = 37.36;
    constexpr double sLength = sThigh + sCalf;
    const osg::Vec3d sForward(0, 1, 0);

    // A leg in the sagittal plane; `knee` is the angle between thigh and calf, 0 = straight, > 0 = normal bend
    Leg makeLeg(double hip, double knee)
    {
        Leg leg;
        leg.mHip = osg::Vec3d(-6.6, 1.8, 76.6);
        leg.mKnee = leg.mHip + osg::Vec3d(0, std::sin(hip), -std::cos(hip)) * sThigh;
        leg.mAnkle = leg.mKnee + osg::Vec3d(0, std::sin(hip - knee), -std::cos(hip - knee)) * sCalf;
        return leg;
    }

    double kneeAngle(const Leg& leg, const Solution& s)
    {
        osg::Vec3d a = s.mKnee - leg.mHip;
        osg::Vec3d b = s.mAnkle - s.mKnee;
        a.normalize();
        b.normalize();
        return std::acos(std::clamp(a * b, -1.0, 1.0));
    }

    void expectNear(const osg::Vec3d& a, const osg::Vec3d& b, double tolerance)
    {
        EXPECT_NEAR(a.x(), b.x(), tolerance);
        EXPECT_NEAR(a.y(), b.y(), tolerance);
        EXPECT_NEAR(a.z(), b.z(), tolerance);
    }

    double turnAngle(const osg::Quat& q)
    {
        return 2.0 * std::acos(std::min(1.0, std::abs(q.w())));
    }

    TEST(SceneUtilLegIkTest, goalAtTheAnimatedAnkleChangesNothing)
    {
        for (double knee : { 0.4, 0.8, 1.6, 2.2 })
        {
            const Leg leg = makeLeg(0.3, knee);
            const Solution s = solve(leg, leg.mAnkle, sForward);
            EXPECT_NEAR(turnAngle(s.mThigh), 0.0, 1e-5);
            EXPECT_NEAR(turnAngle(s.mCalf), 0.0, 1e-5);
            expectNear(s.mAnkle, leg.mAnkle, 1e-6);
        }
    }

    TEST(SceneUtilLegIkTest, aKneeTurnedOutKeepsItsPlane)
    {
        Leg leg = makeLeg(0.4, 0.9);
        const osg::Quat out(0.7, osg::Vec3d(0, 0, 1));
        leg.mKnee = leg.mHip + out * (leg.mKnee - leg.mHip);
        leg.mAnkle = leg.mHip + out * (leg.mAnkle - leg.mHip);
        const Solution s = solve(leg, leg.mAnkle, sForward);
        EXPECT_NEAR(turnAngle(s.mThigh), 0.0, 1e-5);
        EXPECT_NEAR(turnAngle(s.mCalf), 0.0, 1e-5);
    }

    TEST(SceneUtilLegIkTest, reachesTheGoalAndKeepsBoneLengths)
    {
        const Leg leg = makeLeg(0.3, 0.6);
        for (const osg::Vec3d& move : { osg::Vec3d(0, 0, 12), osg::Vec3d(5, -8, 4), osg::Vec3d(-6, 14, 9) })
        {
            const osg::Vec3d goal = leg.mAnkle + move;
            const Solution s = solve(leg, goal, sForward);
            expectNear(s.mAnkle, goal, 1e-6);
            EXPECT_NEAR((s.mKnee - leg.mHip).length(), sThigh, 1e-6);
            EXPECT_NEAR((s.mAnkle - s.mKnee).length(), sCalf, 1e-6);
        }
    }

    TEST(SceneUtilLegIkTest, theRotationsBuildTheSamePoseAsThePositions)
    {
        const Leg leg = makeLeg(0.2, 0.5);
        const Solution s = solve(leg, leg.mAnkle + osg::Vec3d(4, -9, 10), sForward);
        const osg::Vec3d knee = leg.mHip + s.mThigh * (leg.mKnee - leg.mHip);
        const osg::Vec3d ankle = knee + s.mCalf * (leg.mAnkle - leg.mKnee);
        expectNear(knee, s.mKnee, 1e-6);
        expectNear(ankle, s.mAnkle, 1e-6);
    }

    TEST(SceneUtilLegIkTest, theKneeStaysInFront)
    {
        // straight, almost straight and bent backwards by up to 6 degrees
        for (double knee : { 0.0, 0.01, -0.02, -0.1 })
        {
            const Leg leg = makeLeg(0.1, knee);
            EXPECT_GT(bendDirection(leg, sForward) * sForward, 0.9);
            const Solution s = solve(leg, leg.mAnkle + osg::Vec3d(0, 0, 8), sForward);
            osg::Vec3d line = s.mAnkle - leg.mHip;
            line.normalize();
            const osg::Vec3d thigh = s.mKnee - leg.mHip;
            EXPECT_GT((thigh - line * (thigh * line)).y(), 5.0);
        }
    }

    TEST(SceneUtilLegIkTest, aBentKneeIgnoresToesThatPointBack)
    {
        // The left leg in the air of a running stride: the toes point down and slightly back
        const Leg leg{ osg::Vec3d(0, 0, 66), osg::Vec3d(0, 18, 38), osg::Vec3d(0, -8, 14) };
        const Solution s = solve(leg, leg.mAnkle + osg::Vec3d(0, 0, 1), osg::Vec3d(0.02, -1, 0));
        EXPECT_GT(s.mKnee.y(), 10.0);
        EXPECT_LT(std::abs(s.mKnee.x()), 1.0);
    }

    TEST(SceneUtilLegIkTest, theBendDirectionDoesNotJumpWhileAKneeBehindTheToesBends)
    {
        // The knee goes out at 135 degrees from `forward`
        const auto bend = [](double aside) {
            const osg::Vec3d out = osg::Vec3d(1, -1, 0) * (aside / std::sqrt(2.0));
            return bendDirection(
                Leg{ osg::Vec3d(0, 0, 66), osg::Vec3d(0, 0, 38) + out, osg::Vec3d(0, 0, 4) }, sForward);
        };
        osg::Vec3d last = bend(0.0);
        for (double aside = 0.0; aside < 25.0; aside += 0.01)
        {
            const osg::Vec3d now = bend(aside);
            EXPECT_LT((now - last).length(), 0.02) << "aside " << aside;
            last = now;
        }
        EXPECT_GT(last * osg::Vec3d(1, -1, 0), 1.4);
    }

    TEST(SceneUtilLegIkTest, theBendDirectionDoesNotJumpWhileTheAnimatedKneeCrossesStraight)
    {
        osg::Vec3d last = bendDirection(makeLeg(0.1, 0.3), osg::Vec3d(0.2, 1, 0));
        for (double knee = 0.3; knee > -0.3; knee -= 0.002)
        {
            const osg::Vec3d now = bendDirection(makeLeg(0.1, knee), osg::Vec3d(0.2, 1, 0));
            EXPECT_LT((now - last).length(), 0.02) << "knee " << knee;
            last = now;
        }
    }

    TEST(SceneUtilLegIkTest, theKneeStraightensWithoutASnap)
    {
        const Leg leg = makeLeg(0.3, 0.6);
        const double start = (leg.mAnkle - leg.mHip).length();
        double lastAngle = kneeAngle(leg, solve(leg, leg.mHip + osg::Vec3d(0, 0, -start), sForward));
        for (double reach = start; reach < sLength * 1.4; reach += 0.05)
        {
            const double angle = kneeAngle(leg, solve(leg, leg.mHip + osg::Vec3d(0, 0, -reach), sForward));
            EXPECT_LT(std::abs(angle - lastAngle), 0.012) << "reach " << reach;
            lastAngle = angle;
        }
        EXPECT_LT(lastAngle, 0.05);
    }

    TEST(SceneUtilLegIkTest, softReachIsMonotonicAndNeverPastTheLeg)
    {
        for (double current : { 50.0, 68.0, 69.0, sLength })
        {
            EXPECT_NEAR(softReach(current, current, sLength), current, 1e-9);
            double last = 0.0;
            for (double d = 1.0; d < 150.0; d += 0.25)
            {
                const double reach = softReach(d, current, sLength);
                EXPECT_GE(reach, last);
                EXPECT_LE(reach, std::min(d, sLength) + 1e-9);
                last = reach;
            }
        }
    }

    TEST(SceneUtilLegIkTest, degenerateLegsAndGoalsStayFinite)
    {
        const Leg straight = makeLeg(0.0, 0.0);
        const Leg folded = makeLeg(1.2, 3.1);
        const Leg empty{};
        for (const Leg& leg : { straight, folded, empty })
            for (const osg::Vec3d& goal : { leg.mHip, leg.mHip + osg::Vec3d(0, 0, 40), osg::Vec3d(1e5, 1e5, 0) })
                for (const osg::Vec3d& forward : { osg::Vec3d(), osg::Vec3d(0, 0, -1), sForward })
                {
                    const Solution s = solve(leg, goal, forward);
                    for (int i = 0; i < 4; ++i)
                    {
                        EXPECT_TRUE(std::isfinite(s.mThigh[i]));
                        EXPECT_TRUE(std::isfinite(s.mCalf[i]));
                    }
                    EXPECT_TRUE(s.mKnee.valid());
                    EXPECT_TRUE(s.mAnkle.valid());
                    EXPECT_TRUE(std::isfinite(goalConfidence(leg, goal)));
                }
    }

    TEST(SceneUtilLegIkTest, goalConfidenceFadesOutOfReach)
    {
        const Leg leg = makeLeg(0.2, 0.4);
        EXPECT_DOUBLE_EQ(goalConfidence(leg, leg.mAnkle), 1.0);
        EXPECT_DOUBLE_EQ(goalConfidence(leg, leg.mHip + osg::Vec3d(0, 0, -sLength * 1.1)), 1.0);
        EXPECT_DOUBLE_EQ(goalConfidence(leg, leg.mHip + osg::Vec3d(0, 0, -sLength * 1.6)), 0.0);
        EXPECT_DOUBLE_EQ(goalConfidence(leg, leg.mHip + osg::Vec3d(0, 0, 30)), 0.0);
        const double half = goalConfidence(leg, leg.mHip + osg::Vec3d(0, 0, -sLength * 1.3));
        EXPECT_GT(half, 0.0);
        EXPECT_LT(half, 1.0);
    }

    TEST(SceneUtilLegIkTest, twistIsContinuousAcrossTheHalfTurn)
    {
        EXPECT_NEAR(limitTwist(0.5), 0.5, 1e-9);
        EXPECT_NEAR(limitTwist(0.5 + 2.0 * osg::PI), 0.5, 1e-9);
        EXPECT_NEAR(limitTwist(osg::PI - 1e-6), 0.0, 1e-5);
        EXPECT_NEAR(limitTwist(osg::PI + 1e-6), 0.0, 1e-5);
        double last = limitTwist(-7.0);
        for (double a = -7.0; a < 7.0; a += 0.01)
        {
            EXPECT_LT(std::abs(limitTwist(a) - last), 0.0101);
            last = limitTwist(a);
        }
    }

    TEST(SceneUtilLegIkTest, groundAlignmentTurnsUpToTheNormal)
    {
        osg::Vec3d normal(0.2, -0.3, 1.0);
        normal.normalize();
        expectNear(alignToGround(normal, 1.0) * osg::Vec3d(0, 0, 1), normal, 1e-9);
        EXPECT_NEAR(turnAngle(alignToGround(normal, 0.5)), std::acos(normal.z()) / 2.0, 1e-6);
        EXPECT_NEAR(turnAngle(alignToGround(osg::Vec3d(0, 0, 1), 1.0)), 0.0, 1e-9);
        EXPECT_NEAR(turnAngle(alignToGround(osg::Vec3d(1, 0, 0.1), 1.0)), 40.0 * osg::PI / 180.0, 1e-6);
        EXPECT_NEAR(turnAngle(alignToGround(osg::Vec3d(0.1, 0, -1), 1.0)), 0.0, 1e-9);
    }
}
