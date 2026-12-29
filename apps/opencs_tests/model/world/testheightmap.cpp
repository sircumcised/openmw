#include <apps/opencs/model/world/heightmap.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <random>
#include <vector>

namespace CSMWorld
{
    namespace
    {
        constexpr int sSteps = Heightmap::sCellSteps;
        constexpr float sLimit = Heightmap::sMaxHeightDifference;

        std::vector<bool> allCells(const Heightmap& map)
        {
            return std::vector<bool>(static_cast<std::size_t>(map.getCellsX()) * map.getCellsY(), true);
        }

        /// The west border, as if there was land with this height
        std::vector<FixedVertex> makeWestBorder(const Heightmap& map, float height)
        {
            std::vector<FixedVertex> result;
            for (int y = 0; y < map.getHeight(); ++y)
                result.push_back({ 0, y, height });
            return result;
        }

        void expectCanBeSaved(const Heightmap& map)
        {
            for (int y = 0; y < map.getHeight(); ++y)
                for (int x = 1; x < map.getWidth(); ++x)
                    ASSERT_LE(std::abs(map.at(x, y) - map.at(x - 1, y)), sLimit) << x << " " << y;
            for (int x = 0; x < map.getWidth() - 1; x += sSteps)
                for (int y = 1; y < map.getHeight(); ++y)
                    ASSERT_LE(std::abs(map.at(x, y) - map.at(x, y - 1)), sLimit) << x << " " << y;
        }

        TEST(CSMWorldHeightmapTest, resampleKeepsHeightsOfTheRightSize)
        {
            std::vector<float> source(65 * 129);
            for (std::size_t i = 0; i < source.size(); ++i)
                source[i] = static_cast<float>(i);
            const Heightmap map = resample(source, 65, 129, 1, 2);
            EXPECT_EQ(map.getHeights(), source);
            EXPECT_EQ(map.at(3, 2), 2 * 65 + 3);
        }

        TEST(CSMWorldHeightmapTest, resampleInterpolatesBetweenTheCorners)
        {
            const Heightmap map = resample({ 0, 640, 1280, 1920 }, 2, 2, 1, 1);
            EXPECT_EQ(map.at(0, 0), 0);
            EXPECT_EQ(map.at(64, 0), 640);
            EXPECT_EQ(map.at(0, 64), 1280);
            EXPECT_EQ(map.at(64, 64), 1920);
            EXPECT_FLOAT_EQ(map.at(32, 0), 320);
            EXPECT_FLOAT_EQ(map.at(16, 32), 160 + 640);
        }

        TEST(CSMWorldHeightmapTest, cellsShareTheirBorder)
        {
            Heightmap map(2, 2);
            for (std::size_t i = 0; i < map.getHeights().size(); ++i)
                map.getHeights()[i] = static_cast<float>(i);
            const std::vector<float> west = getCellHeights(map, 0, 1);
            const std::vector<float> east = getCellHeights(map, 1, 1);
            ASSERT_EQ(west.size(), 65 * 65);
            for (int y = 0; y < 65; ++y)
                EXPECT_EQ(west[y * 65 + 64], east[y * 65]);
            EXPECT_EQ(west[0], map.at(0, 64));
        }

        TEST(CSMWorldHeightmapTest, blendReachesTheBorderAndLeavesTheRest)
        {
            Heightmap map(1, 1, 1000);
            blend(map, makeWestBorder(map, 200), 16);
            for (int y = 0; y < 65; ++y)
            {
                EXPECT_EQ(map.at(0, y), 200);
                for (int x = 1; x <= 16; ++x)
                    EXPECT_GE(map.at(x, y), map.at(x - 1, y));
                EXPECT_LT(map.at(1, y), 250);
                EXPECT_EQ(map.at(16, y), 1000);
                EXPECT_EQ(map.at(40, y), 1000);
            }
        }

        TEST(CSMWorldHeightmapTest, blendKeepsTheShapeOfTheMap)
        {
            Heightmap map(1, 1);
            for (int y = 0; y < 65; ++y)
                for (int x = 0; x < 65; ++x)
                    map.at(x, y) = 10.f * x;
            const Heightmap original = map;
            std::vector<FixedVertex> fixed = makeWestBorder(map, 0);
            fixed.push_back({ 64, 64, 1000 }); // the only one with another height
            blend(map, fixed, 16);
            for (int y = 0; y < 65; ++y)
                for (int x = 0; x < 65; ++x)
                    if (x <= 48 || y <= 48)
                        ASSERT_EQ(map.at(x, y), original.at(x, y)) << x << " " << y;
            EXPECT_EQ(map.at(64, 64), 1000);
            EXPECT_GT(map.at(60, 60), original.at(60, 60));
        }

        TEST(CSMWorldHeightmapTest, blendWithoutDistanceChangesTheBorderOnly)
        {
            Heightmap map(1, 1, 1000);
            blend(map, makeWestBorder(map, 200), 0);
            EXPECT_EQ(map.at(0, 5), 200);
            EXPECT_EQ(map.at(1, 5), 1000);
        }

        TEST(CSMWorldHeightmapTest, limitSlopeKeepsSteepColumnsThatCanBeSaved)
        {
            // Only the first column of a cell stores differences between rows.
            Heightmap map(1, 1, 0);
            for (int y = 10; y < 65; ++y)
                for (int x = 0; x < 65; ++x)
                    map.at(x, y) = std::min(100.f * x, 2000.f);
            const Heightmap original = map;
            EXPECT_EQ(limitSlope(map, {}, allCells(map)).mChangedVertices, 0);
            EXPECT_EQ(map.getHeights(), original.getHeights());
        }

        TEST(CSMWorldHeightmapTest, limitSlopeMakesARandomMapSavable)
        {
            std::minstd_rand random(1);
            std::uniform_int_distribution<int> heights(-1000, 4000);
            Heightmap map(3, 2);
            for (float& height : map.getHeights())
                height = heights(random) * Heightmap::sHeightStep;
            const std::vector<FixedVertex> border = makeWestBorder(map, 8000);
            blend(map, border, 0);

            const SlopeLimitResult result = limitSlope(map, border, allCells(map));
            EXPECT_GT(result.mChangedVertices, 0);
            EXPECT_TRUE(result.mTooSteepCells.empty());
            expectCanBeSaved(map);
            for (int y = 0; y < map.getHeight(); ++y)
                EXPECT_EQ(map.at(0, y), 8000);
        }

        TEST(CSMWorldHeightmapTest, limitSlopeReportsFixedVerticesThatAreTooSteep)
        {
            Heightmap map(2, 1, 0);
            const std::vector<FixedVertex> fixed{ { 0, 0, 0 }, { 0, 1, 5000 } };
            blend(map, fixed, 0);
            const SlopeLimitResult result = limitSlope(map, fixed, allCells(map));
            ASSERT_EQ(result.mTooSteepCells.size(), 1);
            EXPECT_EQ(result.mTooSteepCells.front(), std::make_pair(0, 0));
            EXPECT_EQ(map.at(0, 1), 5000);
        }

        TEST(CSMWorldHeightmapTest, limitSlopeIgnoresOtherCells)
        {
            // The sea bed east of a coast must not pull the coast down.
            Heightmap map(2, 1);
            for (int y = 0; y < 65; ++y)
                for (int x = 0; x <= 64; ++x)
                    map.at(x, y) = 4000;
            EXPECT_EQ(limitSlope(map, {}, { true, false }).mChangedVertices, 0);
            EXPECT_GT(limitSlope(map, {}, { true, true }).mChangedVertices, 0);
        }

        TEST(CSMWorldHeightmapTest, normalPointsAwayFromTheSlope)
        {
            const auto flat = getNormal(5, 5.f, 5.f, std::nullopt, 5.f);
            EXPECT_EQ(flat[0], 0);
            EXPECT_EQ(flat[1], 0);
            EXPECT_EQ(flat[2], 127);

            const auto slope = getNormal(0, -128.f, 128.f, 0.f, 0.f);
            EXPECT_EQ(slope[0], -90);
            EXPECT_EQ(slope[1], 0);
            EXPECT_EQ(slope[2], 90);

            EXPECT_EQ(getNormal(0, std::nullopt, 128.f, 0.f, 0.f), slope);
        }

        TEST(CSMWorldHeightmapTest, roundHeightGivesMultiplesOfTheStep)
        {
            EXPECT_EQ(roundHeight(3), 0);
            EXPECT_EQ(roundHeight(13), 16);
            EXPECT_EQ(roundHeight(-13), -16);
        }
    }
}
