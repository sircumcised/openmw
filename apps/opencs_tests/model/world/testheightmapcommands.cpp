#include <apps/opencs/model/world/cell.hpp>
#include <apps/opencs/model/world/cellcoordinates.hpp>
#include <apps/opencs/model/world/data.hpp>
#include <apps/opencs/model/world/heightmap.hpp>
#include <apps/opencs/model/world/heightmapcommands.hpp>
#include <apps/opencs/model/world/heightmapimage.hpp>
#include <apps/opencs/model/world/idcollection.hpp>
#include <apps/opencs/model/world/idtable.hpp>
#include <apps/opencs/model/world/land.hpp>
#include <apps/opencs/model/world/record.hpp>
#include <apps/opencs/model/world/regionmap.hpp>
#include <apps/opencs/model/world/universalid.hpp>

#include <components/esm/refid.hpp>
#include <components/esm3/loadland.hpp>
#include <components/toutf8/toutf8.hpp>

#include <gtest/gtest.h>

#include <QAbstractItemModel>
#include <QImage>
#include <QModelIndex>
#include <QObject>
#include <QString>
#include <QUndoStack>
#include <QVariant>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace CSMWorld
{
    namespace
    {
        struct CSMWorldHeightmapCommandsTest : ::testing::Test
        {
            Data mData{ ToUTF8::WINDOWS_1252, Files::PathContainer(), std::vector<std::string>(),
                std::filesystem::path() };
            QUndoStack mUndoStack; // last, because the commands refer to the tables

            static ESM::RefId getId(int x, int y)
            {
                return ESM::RefId::stringRefId(CellCoordinates::generateId(x, y));
            }

            void addCell(int x, int y, RecordBase::State state = RecordBase::State_BaseOnly)
            {
                Cell cell;
                cell.blank();
                cell.mId = getId(x, y);
                auto& table = dynamic_cast<IdTable&>(*mData.getTableModel(UniversalId::Type_Cells));
                table.setRecord(
                    CellCoordinates::generateId(x, y), std::make_unique<Record<Cell>>(state, &cell, &cell));
            }

            /// \param getHeight Called with the vertex of the cell
            void addLand(int x, int y, const auto& getHeight)
            {
                addCell(x, y);
                Land land;
                land.blank();
                land.mX = x;
                land.mY = y;
                for (int j = 0; j < Land::LAND_SIZE; ++j)
                    for (int i = 0; i < Land::LAND_SIZE; ++i)
                        land.getLandData()->mHeights[j * Land::LAND_SIZE + i] = static_cast<float>(getHeight(i, j));
                land.getLandData()->mColours[0] = 77;
                mData.getLand().appendRecord(
                    std::make_unique<Record<Land>>(Record<Land>(RecordBase::State_BaseOnly, &land)));
            }

            void addFlatLand(int x, int y, float height)
            {
                addLand(x, y, [=](int, int) { return height; });
            }

            bool hasLand(int x, int y) { return mData.getLand().searchId(getId(x, y)) != -1; }

            bool hasCell(int x, int y) { return mData.getCells().searchId(getId(x, y)) != -1; }

            const Record<Land>& getRecord(int x, int y) { return mData.getLand().getRecord(getId(x, y)); }

            const Land::LandData& getLand(int x, int y) { return *getRecord(x, y).get().getLandData(); }

            float getHeight(int x, int y, int vertexX, int vertexY)
            {
                return getLand(x, y).mHeights[vertexY * Land::LAND_SIZE + vertexX];
            }

            HeightmapImport importMap(const CellRectangle& cells, Heightmap map, int blendDistance = 16)
            {
                HeightmapImport result = prepareHeightmapImport(mData, cells, std::move(map), blendDistance);
                importHeightmap(mData, mUndoStack, result);
                return result;
            }
        };

        TEST_F(CSMWorldHeightmapCommandsTest, createsLandAndCells)
        {
            const HeightmapImport result = importMap({ -1, 2, 2, 1 }, Heightmap(2, 1, 800));
            EXPECT_EQ(result.mNewCells, 2);
            EXPECT_EQ(result.mModifiedCells, 0);
            for (int x : { -1, 0 })
            {
                ASSERT_TRUE(hasLand(x, 2));
                ASSERT_TRUE(hasCell(x, 2));
                EXPECT_TRUE(mData.getCells().getRecord(getId(x, 2)).get().isExterior());
                EXPECT_EQ(getHeight(x, 2, 0, 0), 800);
                EXPECT_EQ(getHeight(x, 2, 64, 64), 800);
                EXPECT_EQ(getLand(x, 2).mMinHeight, 800);
                EXPECT_EQ(getLand(x, 2).mMaxHeight, 800);
                EXPECT_EQ(getLand(x, 2).mNormals[2], 127);
                EXPECT_EQ(getLand(x, 2).mTextures[0], 0);
            }
        }

        TEST_F(CSMWorldHeightmapCommandsTest, isOneStepForUndoAndRedo)
        {
            addFlatLand(0, 0, 160);
            importMap({ 0, 0, 2, 1 }, Heightmap(2, 1, 800));
            EXPECT_EQ(mUndoStack.count(), 1);

            for (int i = 0; i < 2; ++i)
            {
                mUndoStack.undo();
                EXPECT_EQ(getHeight(0, 0, 5, 5), 160);
                EXPECT_EQ(getRecord(0, 0).mState, RecordBase::State_BaseOnly);
                EXPECT_FALSE(hasLand(1, 0));
                EXPECT_FALSE(hasCell(1, 0));

                mUndoStack.redo();
                EXPECT_EQ(getHeight(0, 0, 5, 5), 800);
                EXPECT_TRUE(hasLand(1, 0));
                EXPECT_TRUE(hasCell(1, 0));
            }
        }

        TEST_F(CSMWorldHeightmapCommandsTest, blendsIntoSurroundingLand)
        {
            addFlatLand(0, 0, 80);
            addFlatLand(-1, 0, 160);
            const HeightmapImport result = importMap({ 0, 0, 1, 1 }, Heightmap(1, 1, 800));
            EXPECT_EQ(result.mModifiedCells, 1);
            EXPECT_TRUE(result.mCrackedCells.empty());
            EXPECT_EQ(getHeight(0, 0, 0, 30), 160);
            EXPECT_LT(getHeight(0, 0, 1, 30), 200);
            EXPECT_EQ(getHeight(0, 0, 16, 30), 800);
            EXPECT_EQ(getHeight(0, 0, 64, 30), 800); // no land in the east
            EXPECT_EQ(getHeight(-1, 0, 64, 30), 160);
            EXPECT_EQ(getRecord(-1, 0).mState, RecordBase::State_BaseOnly);
        }

        TEST_F(CSMWorldHeightmapCommandsTest, blendsIntoADiagonalCell)
        {
            addFlatLand(1, 1, 160);
            importMap({ 0, 0, 1, 1 }, Heightmap(1, 1, 800));
            EXPECT_EQ(getHeight(0, 0, 64, 64), 160);
            EXPECT_EQ(getHeight(0, 0, 10, 10), 800);
        }

        TEST_F(CSMWorldHeightmapCommandsTest, reportsSurroundingsThatDoNotFit)
        {
            addFlatLand(-1, 0, 160);
            addFlatLand(0, -1, 240);
            const HeightmapImport result = prepareHeightmapImport(mData, { 0, 0, 1, 1 }, Heightmap(1, 1, 800), 16);
            ASSERT_EQ(result.mCrackedCells.size(), 1);
            EXPECT_EQ(result.mCrackedCells.front(), CellCoordinates(0, -1));
            EXPECT_EQ(result.mMap.at(0, 0), 160);
            EXPECT_EQ(result.mMap.at(1, 0), 240);
        }

        TEST_F(CSMWorldHeightmapCommandsTest, keepsColoursOfExistingLand)
        {
            addFlatLand(0, 0, 80);
            importMap({ 0, 0, 1, 1 }, Heightmap(1, 1, 800));
            EXPECT_EQ(getLand(0, 0).mColours[0], 77);
            EXPECT_EQ(getLand(0, 0).mColours[1], 255);
        }

        TEST_F(CSMWorldHeightmapCommandsTest, leavesEmptySeaAlone)
        {
            Heightmap map(2, 1);
            for (int y = 0; y < map.getHeight(); ++y)
                for (int x = 0; x <= 64; ++x)
                    map.at(x, y) = 80;
            const HeightmapImport result = importMap({ 0, 0, 2, 1 }, std::move(map));
            EXPECT_EQ(result.mSkippedCells, 1);
            EXPECT_EQ(result.mNewCells, 1);
            EXPECT_FALSE(hasLand(1, 0));
            EXPECT_FALSE(hasCell(1, 0));
            EXPECT_EQ(getHeight(0, 0, 63, 5), 80);
        }

        TEST_F(CSMWorldHeightmapCommandsTest, landWithoutHeightsIsMissing)
        {
            addCell(0, 0);
            Land land;
            land.blank();
            land.mX = 0;
            land.mY = 0;
            land.getLandData()->mDataLoaded &= ~Land::DATA_VHGT;
            mData.getLand().appendRecord(
                std::make_unique<Record<Land>>(Record<Land>(RecordBase::State_BaseOnly, &land)));

            EXPECT_EQ(readHeightmap(mData, { 0, 0, 1, 1 }).at(5, 5), Heightmap::sDefaultHeight);
            const HeightmapImport next = prepareHeightmapImport(mData, { 1, 0, 1, 1 }, Heightmap(1, 1, 80), 16);
            EXPECT_EQ(next.mMap.at(0, 5), 80);
            EXPECT_EQ(importMap({ 0, 0, 1, 1 }, Heightmap(1, 1, 80)).mNewCells, 1);
            EXPECT_EQ(getHeight(0, 0, 5, 5), 80);
        }

        TEST_F(CSMWorldHeightmapCommandsTest, refusesDeletedCells)
        {
            addCell(0, 0, RecordBase::State_Deleted);
            const HeightmapImport result = prepareHeightmapImport(mData, { 0, 0, 1, 1 }, Heightmap(1, 1, 80), 16);
            ASSERT_EQ(result.mDeletedCells.size(), 1);
            EXPECT_EQ(result.mDeletedCells.front(), CellCoordinates(0, 0));
            EXPECT_THROW(importHeightmap(mData, mUndoStack, result), std::invalid_argument);
            EXPECT_EQ(mUndoStack.count(), 0);
        }

        TEST_F(CSMWorldHeightmapCommandsTest, unchangedImageChangesNoHeight)
        {
            // Steep between two rows, but not in the first column, as in some cells of the original game
            for (int y : { 0, 1, 2 })
                for (int x : { 0, 1, 2 })
                    addLand(x, y, [&](int i, int j) {
                        return (y * 64 + j > 30 ? std::min({ i, 64 - i, 10 }) * 400 : 0) - 16;
                    });

            const CellRectangle cells{ 1, 1, 1, 1 };
            const CellRectangle corner{ 0, 0, 2, 2 };
            for (const CellRectangle& rectangle : { cells, corner })
            {
                const Heightmap map = readHeightmap(mData, rectangle);
                const HeightRange range = getHeightRange(map);
                const HeightmapImport result = prepareHeightmapImport(mData, rectangle,
                    toHeightmap(toImage(map, range), rectangle.mWidth, rectangle.mHeight, range), 16);
                EXPECT_EQ(result.mMap.getHeights(), map.getHeights());
                EXPECT_EQ(result.mLimitedVertices, 0);
                EXPECT_TRUE(result.mCrackedCells.empty());
            }
        }

        TEST_F(CSMWorldHeightmapCommandsTest, normalsUseSurroundingLand)
        {
            addLand(-1, 0, [](int x, int) { return (x - 64) * 128; });
            Heightmap map(1, 1);
            for (int y = 0; y < 65; ++y)
                for (int x = 0; x < 65; ++x)
                    map.at(x, y) = static_cast<float>(x * 128);
            importMap({ 0, 0, 1, 1 }, std::move(map));
            const auto& normals = getLand(0, 0).mNormals;
            for (int x : { 0, 1, 63, 64 })
            {
                EXPECT_EQ(normals[(10 * 65 + x) * 3], -90) << x;
                EXPECT_EQ(normals[(10 * 65 + x) * 3 + 1], 0) << x;
                EXPECT_EQ(normals[(10 * 65 + x) * 3 + 2], 90) << x;
            }
        }

        TEST_F(CSMWorldHeightmapCommandsTest, skippedSeaDoesNotChangeOtherCells)
        {
            // The land in the north touches the import at the empty cell only, apart from one corner.
            addFlatLand(0, 0, 0);
            addFlatLand(1, 1, 0);
            const CellRectangle cells{ 0, 0, 2, 1 };
            const HeightmapImport result = prepareHeightmapImport(mData, cells, readHeightmap(mData, cells), 16);
            EXPECT_EQ(result.mSkippedCells, 1);
            EXPECT_EQ(getCellHeights(result.mMap, 0, 0), std::vector<float>(65 * 65, 0.f));
        }

        TEST_F(CSMWorldHeightmapCommandsTest, heightsOnTheOuterBorderAreLand)
        {
            Heightmap map(1, 1);
            map.at(0, 5) = -1600;
            EXPECT_EQ(prepareHeightmapImport(mData, { 0, 0, 1, 1 }, map, 16).mNewCells, 1);

            addFlatLand(-1, 0, -1600); // now they belong to this cell
            EXPECT_EQ(prepareHeightmapImport(mData, { 0, 0, 1, 1 }, map, 16).mNewCells, 0);
        }

        TEST_F(CSMWorldHeightmapCommandsTest, undoRestoresLandWithoutHeights)
        {
            addCell(0, 0);
            Land land;
            land.blank();
            land.mX = 0;
            land.mY = 0;
            land.setPlugin(-1); // as after painting a texture
            constexpr int missing = Land::DATA_VHGT | Land::DATA_WNAM;
            land.mDataTypes &= ~missing;
            land.getLandData()->mDataLoaded &= ~missing;
            mData.getLand().appendRecord(
                std::make_unique<Record<Land>>(Record<Land>(RecordBase::State_BaseOnly, &land)));

            importMap({ 0, 0, 1, 1 }, Heightmap(1, 1, 80));
            for (int i = 0; i < 2; ++i)
            {
                EXPECT_EQ(getHeight(0, 0, 5, 5), 80);
                EXPECT_EQ(getRecord(0, 0).get().mDataTypes & missing, missing); // needed for the world map
                mUndoStack.undo();
                EXPECT_FALSE(getRecord(0, 0).get().isDataLoaded(Land::DATA_VHGT));
                EXPECT_EQ(getRecord(0, 0).mState, RecordBase::State_BaseOnly);
                mUndoStack.redo();
            }
        }

        TEST_F(CSMWorldHeightmapCommandsTest, refusesDeletedCellsInEmptySea)
        {
            addCell(0, 0, RecordBase::State_Deleted);
            EXPECT_EQ(prepareHeightmapImport(mData, { 0, 0, 1, 1 }, Heightmap(1, 1), 16).mDeletedCells.size(), 1);
        }

        TEST_F(CSMWorldHeightmapCommandsTest, regionMapFollowsUndoAndRedo)
        {
            addFlatLand(0, 0, 160);
            const auto& map = dynamic_cast<const RegionMap&>(*mData.getTableModel(UniversalId::Type_RegionMap));
            const auto getCell = [&](int row, int column) {
                return map.data(map.index(row, column), RegionMap::Role_CellId).toString().toStdString();
            };
            int columns = map.columnCount();
            int rows = map.rowCount();
            QObject::connect(&map, &QAbstractItemModel::columnsInserted, &map,
                [&](const QModelIndex&, int first, int last) { columns += last - first + 1; });
            QObject::connect(&map, &QAbstractItemModel::columnsRemoved, &map,
                [&](const QModelIndex&, int first, int last) { columns -= last - first + 1; });
            QObject::connect(&map, &QAbstractItemModel::rowsInserted, &map,
                [&](const QModelIndex&, int first, int last) { rows += last - first + 1; });
            QObject::connect(&map, &QAbstractItemModel::rowsRemoved, &map,
                [&](const QModelIndex&, int first, int last) { rows -= last - first + 1; });

            importMap({ -2, -1, 4, 5 }, Heightmap(4, 5, 80));
            for (int i = 0; i < 2; ++i)
            {
                EXPECT_EQ(map.columnCount(), 4);
                EXPECT_EQ(map.rowCount(), 5);
                EXPECT_EQ(columns, 4); // what a view has counted
                EXPECT_EQ(rows, 5);
                EXPECT_EQ(getCell(0, 0), "#-2 3");
                EXPECT_EQ(getCell(4, 3), "#1 -1");

                mUndoStack.undo();
                EXPECT_EQ(map.columnCount(), 1);
                EXPECT_EQ(map.rowCount(), 1);
                EXPECT_EQ(columns, 1);
                EXPECT_EQ(rows, 1);
                EXPECT_EQ(getCell(0, 0), "#0 0");
                mUndoStack.redo();
            }
        }

        TEST_F(CSMWorldHeightmapCommandsTest, refusesTooManyCells)
        {
            EXPECT_THROW(prepareHeightmapImport(mData, { 0, 0, 41, 25 }, Heightmap(41, 25), 16), std::invalid_argument);
        }
    }
}
