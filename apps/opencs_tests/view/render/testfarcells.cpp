#include <apps/opencs/view/render/farcells.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <map>
#include <set>
#include <vector>

namespace CSVRender
{
    namespace
    {
        bool landEverywhere(CellPos)
        {
            return true;
        }

        bool landNowhere(CellPos)
        {
            return false;
        }

        int getDistance(CellPos left, CellPos right)
        {
            return std::max(std::abs(left.first - right.first), std::abs(left.second - right.second));
        }

        std::map<CellPos, int> getLods(const std::vector<FarCell>& cells)
        {
            std::map<CellPos, int> result;
            for (const FarCell& cell : cells)
                result.emplace(cell.mPos, cell.mLod);
            return result;
        }

        TEST(CSVRenderFarCellsTest, distanceZeroIsEmpty)
        {
            EXPECT_TRUE(selectFarCells({ 3, -2 }, 0, {}, landEverywhere).empty());
        }

        TEST(CSVRenderFarCellsTest, loadedCellsAreSkipped)
        {
            const std::vector<FarCell> cells = selectFarCells({ 0, 0 }, 1, { { 0, 0 } }, landEverywhere);
            const std::map<CellPos, int> lods = getLods(cells);

            EXPECT_EQ(cells.size(), 8u);
            EXPECT_EQ(lods.size(), 8u); // no cell twice
            EXPECT_FALSE(lods.contains({ 0, 0 }));
        }

        TEST(CSVRenderFarCellsTest, lodGrowsWithDistance)
        {
            const CellPos camera(-7, 11);
            const std::vector<FarCell> cells = selectFarCells(camera, 20, {}, landEverywhere);
            const std::map<CellPos, int> lods = getLods(cells);

            ASSERT_EQ(cells.size(), 41u * 41u);
            ASSERT_EQ(lods.size(), 41u * 41u);

            const std::map<int, int> expected{ { 1, 1 }, { 4, 1 }, { 5, 2 }, { 8, 2 }, { 9, 3 }, { 16, 3 }, { 17, 4 },
                { 20, 4 } };
            for (const auto& [distance, lod] : expected)
            {
                EXPECT_EQ(lods.at({ camera.first + distance, camera.second }), lod) << distance;
                EXPECT_EQ(lods.at({ camera.first - 1, camera.second - distance }), lod) << distance;
                EXPECT_EQ(lods.at({ camera.first - distance, camera.second + distance }), lod) << distance;
            }
        }

        TEST(CSVRenderFarCellsTest, cellsTouchingLoadedUseLod0)
        {
            // One loaded cell near the camera and one far from it
            const std::set<CellPos> loaded{ { 0, 0 }, { 10, 3 } };
            const std::vector<FarCell> cells = selectFarCells({ 0, 0 }, 12, loaded, landEverywhere);

            int fullDetail = 0;
            for (const FarCell& cell : cells)
            {
                const bool touches = getDistance(cell.mPos, { 0, 0 }) == 1 || getDistance(cell.mPos, { 10, 3 }) == 1;
                EXPECT_EQ(cell.mLod == 0, touches) << cell.mPos.first << ", " << cell.mPos.second;
                if (touches)
                    ++fullDetail;
            }
            EXPECT_EQ(fullDetail, 16);
        }

        TEST(CSVRenderFarCellsTest, nearestFirst)
        {
            const CellPos camera(5, 5);
            const std::vector<FarCell> cells = selectFarCells(camera, 6, { { 6, 5 } }, landEverywhere);

            ASSERT_EQ(cells.size(), 13u * 13u - 1u);
            EXPECT_EQ(cells.front().mPos, camera);
            for (std::size_t i = 1; i < cells.size(); ++i)
                EXPECT_LE(getDistance(cells[i - 1].mPos, camera), getDistance(cells[i].mPos, camera));
        }

        TEST(CSVRenderFarCellsTest, outsideTheMapGivesOnlyWater)
        {
            const std::vector<FarCell> cells = selectFarCells({ 500, 500 }, 2, {}, landNowhere);

            EXPECT_EQ(cells.size(), 25u);
            for (const FarCell& cell : cells)
                EXPECT_FALSE(cell.mHasLand);
        }

        TEST(CSVRenderFarCellsTest, affectedCellsAreNine)
        {
            const std::vector<CellPos> cells = affectedCells({ -1, 4 });

            EXPECT_EQ(cells.size(), 9u);
            EXPECT_EQ(std::set<CellPos>(cells.begin(), cells.end()),
                (std::set<CellPos>{
                    { -2, 3 }, { -1, 3 }, { 0, 3 }, { -2, 4 }, { -1, 4 }, { 0, 4 }, { -2, 5 }, { -1, 5 }, { 0, 5 } }));
        }

        TEST(CSVRenderFarCellsTest, lodFlagsStitchToLessDetailedNeighbours)
        {
            const std::vector<FarCell> cells{
                { { 0, 0 }, 1, true }, { { 0, 1 }, 2, true }, // north
                { { 1, 0 }, 4, true }, // east
                { { 0, -1 }, 0, true }, // south, more detail
                { { -1, 0 }, 3, false }, // west, without terrain
            };

            const std::vector<unsigned int> flags = getLodFlags(cells);

            ASSERT_EQ(flags.size(), cells.size());
            EXPECT_EQ(flags[0], 0x10000u | 0x1u | 0x30u);
            EXPECT_EQ(flags[1], 0x20000u);
            EXPECT_EQ(flags[2], 0x40000u);
            EXPECT_EQ(flags[3], 0x1u); // one level less to the north
            EXPECT_TRUE(getLodFlags({}).empty());
        }

        TEST(CSVRenderFarCellsTest, lodFlagsUseSouthAndWest)
        {
            const std::vector<unsigned int> flags
                = getLodFlags({ { { 7, 7 }, 0, true }, { { 7, 6 }, 2, true }, { { 6, 7 }, 1, true } });

            ASSERT_EQ(flags.size(), 3u);
            EXPECT_EQ(flags[0], 0x200u | 0x1000u);
        }
    }
}
