#include <components/sceneutil/hairphysics.hpp>
#include <components/sceneutil/hairsolver.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace
{
    using namespace SceneUtil::Hair;

    constexpr double sStep = 1.0 / 60;
    constexpr double sPiece = 0.05; // metres

    /// One lock of eight pieces that hangs to the side of a head whose own up is the solver's up.
    Document sideways()
    {
        Document out;
        out.mUp = { 0, 1, 0 };
        Chain chain;
        chain.mGroup = "a";
        for (int j = 0; j < 8; ++j)
        {
            chain.mBones.push_back("Hair_a_00_" + std::to_string(j));
            chain.mJoints.push_back({ j * sPiece * 70, 0, 0 });
        }
        chain.mTip = Vec3{ 8 * sPiece * 70, 0, 0 };
        out.mChains.push_back(chain);
        Dynamics dynamics;
        dynamics.mDamping = 1;
        out.mDynamics.emplace("a", dynamics);
        return out;
    }

    const Pose sHead{ 0, 1.7, 0, 0, 0, 0, 1 };

    double longest(const Locks& locks)
    {
        double most = 0;
        for (std::size_t i = 1; i < locks.mCount; ++i)
        {
            double sum = 0;
            for (std::size_t d = 0; d < 3; ++d)
                sum += std::pow(locks.mPos[i * 3 + d] - locks.mPos[i * 3 - 3 + d], 2);
            most = std::max(most, std::abs(std::sqrt(sum) / locks.mLength[i] - 1));
        }
        return most;
    }

    TEST(HairSolverTest, lockFallsAndKeepsItsLength)
    {
        HairSolver solver(sideways());
        solver.reset(sHead);
        Bodies none;
        none.resize(0);
        double most = 0;
        for (int step = 0; step < 600; ++step)
        {
            solver.step(sHead, sStep, none, nullptr);
            most = std::max(most, longest(solver.locks()));
        }
        EXPECT_LT(most, 0.01);
        const Locks& locks = solver.locks();
        const std::size_t tip = (locks.mCount - 1) * 3;
        EXPECT_NEAR(locks.mPos[tip], 0, 0.03);
        EXPECT_NEAR(locks.mPos[tip + 1], 1.7 - 8 * sPiece, 0.01);
    }

    TEST(HairSolverTest, sameStepsGiveSameHair)
    {
        HairSolver first(sideways());
        HairSolver second(sideways());
        Bodies none;
        none.resize(0);
        // The second one has moved before.
        second.reset(sHead);
        for (int step = 0; step < 50; ++step)
            second.step(sHead, sStep, none, nullptr);
        first.reset(sHead);
        second.reset(sHead);
        for (int step = 0; step < 100; ++step)
        {
            first.step(sHead, sStep, none, nullptr);
            second.step(sHead, sStep, none, nullptr);
        }
        for (std::size_t k = 0; k < first.locks().mCount * 3; ++k)
            EXPECT_EQ(first.locks().mPos[k], second.locks().mPos[k]);
    }

    TEST(HairSolverTest, resetHairHasNoTurns)
    {
        HairSolver solver(sideways());
        solver.reset(sHead);
        std::vector<std::array<double, 4>> turns;
        solver.turns(1, turns);
        ASSERT_EQ(turns.size(), 8u);
        for (const std::array<double, 4>& turn : turns)
            EXPECT_NEAR(std::abs(turn[3]), 1, 1e-9);
    }

    TEST(HairSolverTest, pictureBetweenStepsBeginsWhereTheLastOneEnded)
    {
        HairSolver solver(sideways());
        solver.reset(sHead);
        Bodies none;
        none.resize(0);
        std::vector<std::array<double, 4>> before;
        std::vector<std::array<double, 4>> after;
        for (int step = 0; step < 30; ++step)
        {
            solver.turns(1, before);
            // The head turns about its own up.
            const double half = (step + 1) * 0.02;
            solver.step({ 0, 1.7, 0, 0, std::sin(half), 0, std::cos(half) }, sStep, none, nullptr);
            solver.turns(0, after);
            for (std::size_t b = 0; b < before.size(); ++b)
                for (std::size_t d = 0; d < 4; ++d)
                    EXPECT_NEAR(before[b][d], after[b][d], 1e-5);
        }
    }

    TEST(HairSolverTest, brokenDocumentsAreRefused)
    {
        Document noDynamics = sideways();
        noDynamics.mDynamics.clear();
        EXPECT_THROW(Locks::create(noDynamics), std::runtime_error);

        Document jointMissing = sideways();
        jointMissing.mChains[0].mJoints.pop_back();
        EXPECT_THROW(Locks::create(jointMissing), std::runtime_error);

        EXPECT_THROW(parseDocument("{}"), std::exception);
        EXPECT_THROW(parseDocument("[1, 2"), std::exception);
    }

    TEST(HairSolverTest, documentIsRead)
    {
        const std::string curve = R"({"root": 2, "tip": 1, "power": 1})";
        const std::string json = R"({"format": "nm-hair", "version": 1, "unitsPerMeter": 70, "name": "x",
            "head": "Bip01 Head", "up": [0, 0, 1], "mesh": null,
            "chains": [{"group": "a", "bones": ["Hair_a_00_0", "Hair_a_00_1"], "joints": [[0, 0, 0], [0, 0, -4]],
                "tip": null, "onHead": 1}],
            "dynamics": {"a": {"stiffness": )"
            + curve + R"(, "cone": )" + curve + R"(, "radius": )" + curve + R"(, "mass": )" + curve
            + R"(, "damping": 1, "gravity": 1, "wind": 0.5, "staticFriction": 0.4, "kineticFriction": 0.3}},
            "inertia": {"linear": 0.5, "angular": 0.25}})";
        const Document document = parseDocument(json);
        EXPECT_EQ(document.mHead, "Bip01 Head");
        ASSERT_EQ(document.mChains.size(), 1u);
        EXPECT_EQ(document.mChains[0].mBones[1], "Hair_a_00_1");
        EXPECT_EQ(document.mChains[0].mJoints[1][2], -4);
        EXPECT_FALSE(document.mChains[0].mTip.has_value());
        EXPECT_EQ(document.mChains[0].mOnHead, 1);
        EXPECT_EQ(document.mDynamics.at("a").mStiffness.mRoot, 2);
        EXPECT_EQ(document.mDynamics.at("a").mKineticFriction, 0.3);
        EXPECT_EQ(document.mInertiaAngular, 0.25);
    }
}
