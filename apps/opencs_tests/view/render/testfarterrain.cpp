#include <apps/opencs/model/world/cell.hpp>
#include <apps/opencs/model/world/cellcoordinates.hpp>
#include <apps/opencs/model/world/data.hpp>
#include <apps/opencs/model/world/idcollection.hpp>
#include <apps/opencs/model/world/idtable.hpp>
#include <apps/opencs/model/world/land.hpp>
#include <apps/opencs/model/world/record.hpp>
#include <apps/opencs/model/world/universalid.hpp>
#include <apps/opencs/view/render/cellwater.hpp>
#include <apps/opencs/view/render/farterrain.hpp>
#include <apps/opencs/view/render/mask.hpp>
#include <apps/opencs/view/render/terrainstorage.hpp>

#include <components/esm/exteriorcelllocation.hpp>
#include <components/esm/refid.hpp>
#include <components/esm3/loadcell.hpp>
#include <components/esmterrain/storage.hpp>
#include <components/fallback/fallback.hpp>
#include <components/misc/constants.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/sceneutil/positionattitudetransform.hpp>
#include <components/testing/util.hpp>
#include <components/toutf8/toutf8.hpp>

#include <gtest/gtest.h>

#include <osg/Array>
#include <osg/ComputeBoundsVisitor>
#include <osg/Geometry>
#include <osg/Group>
#include <osg/Material>
#include <osg/Node>
#include <osg/PositionAttitudeTransform>
#include <osg/StateAttribute>
#include <osg/StateSet>
#include <osg/Stats>
#include <osg/Vec3d>
#include <osg/Vec3f>
#include <osg/ref_ptr>
#include <osgUtil/IntersectionVisitor>
#include <osgUtil/LineSegmentIntersector>

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace CSVRender
{
    namespace
    {
        /// The shaders are never compiled here, but a chunk cannot be created without the files.
        std::filesystem::path makeResources()
        {
            const std::filesystem::path result = TestingOpenMW::currentTestDirPath();
            const std::filesystem::path shaders = result / "shaders" / "compatibility";
            std::filesystem::create_directories(shaders);
            for (const char* name : { "terrain.vert", "terrain.frag", "terrain_composite.vert",
                     "terrain_composite.frag", "objects.vert", "objects.frag" })
                std::ofstream(shaders / name) << "void main() {}\n";
            return result;
        }

        struct CSVRenderFarTerrainTest : ::testing::Test
        {
            CSMWorld::Data mData{ ToUTF8::WINDOWS_1252, Files::PathContainer(), std::vector<std::string>(),
                makeResources() };
            osg::ref_ptr<osg::Group> mRoot = new osg::Group;

            void SetUp() override { Fallback::Map::clear(); }

            void TearDown() override { Fallback::Map::clear(); }

            /// \return The ID of the new cell
            std::string addCell(int x, int y)
            {
                const std::string id = CSMWorld::CellCoordinates::generateId(x, y);
                CSMWorld::Cell cell;
                cell.blank();
                cell.mId = ESM::RefId::stringRefId(id);
                auto& table = dynamic_cast<CSMWorld::IdTable&>(*mData.getTableModel(CSMWorld::UniversalId::Type_Cells));
                table.setRecord(id,
                    std::make_unique<CSMWorld::Record<CSMWorld::Cell>>(
                        CSMWorld::RecordBase::State_BaseOnly, &cell, &cell));
                return id;
            }

            /// \return -1 without a material
            static float getOpacity(const osg::Node& water)
            {
                const auto* const material = dynamic_cast<const osg::Material*>(
                    water.getStateSet()->getAttribute(osg::StateAttribute::MATERIAL));
                return material == nullptr ? -1.f : material->getDiffuse(osg::Material::FRONT).a();
            }

            /// Checks the opacity of near and far water outside and inside the Game mode, and after leaving it.
            void checkOpacity(float inGame)
            {
                const osg::ref_ptr<osg::Group> cellNode = new osg::Group;
                CellWater cellWater(mData, cellNode, addCell(0, 0), CSMWorld::CellCoordinates(0, 0));
                const auto getCellWater = [&]() -> const osg::Node& {
                    return *cellNode->getChild(0)->asGroup()->getChild(0)->asGroup()->getChild(0);
                };
                EXPECT_FLOAT_EQ(getOpacity(getCellWater()), 0.5f);

                mData.setUseGameShaders(true);
                cellWater.reloadAssets(); // as the views do
                EXPECT_FLOAT_EQ(getOpacity(getCellWater()), inGame);
                {
                    FarTerrain terrain(mRoot, mData);
                    terrain.setView({ 0, 0 }, 1, { { 0, 0 } });
                    ASSERT_NE(getWater(), nullptr);
                    EXPECT_FLOAT_EQ(getOpacity(*getWater()), inGame);
                }

                mData.setUseGameShaders(false);
                cellWater.reloadAssets();
                EXPECT_FLOAT_EQ(getOpacity(getCellWater()), 0.5f);
            }

            void setLand(int x, int y, CSMWorld::RecordBase::State state, float height = ESM::Land::DEFAULT_HEIGHT)
            {
                CSMWorld::Land land;
                land.mX = x;
                land.mY = y;
                land.blank();
                land.getLandData()->mHeights.fill(height);

                auto& table = dynamic_cast<CSMWorld::IdTable&>(*mData.getTableModel(CSMWorld::UniversalId::Type_Lands));
                table.setRecord(CSMWorld::Land::createUniqueRecordId(x, y),
                    std::make_unique<CSMWorld::Record<CSMWorld::Land>>(state, &land, &land));
            }

            static void buildAll(FarTerrain& terrain)
            {
                for (int i = 0; i < 1000; ++i)
                    if (!terrain.buildSome())
                        return;
                FAIL() << "The work does not end";
            }

            /// \return The place of the chunk among the children of the node, -1 if the cell has no terrain
            int getChunkIndex(int x, int y) const
            {
                const float size = static_cast<float>(Constants::CellSizeInUnits);
                const osg::Vec3f position(
                    (static_cast<float>(x) + 0.5f) * size, (static_cast<float>(y) + 0.5f) * size, 0.f);

                osg::Group* const node = mRoot->getChild(0)->asGroup();
                for (unsigned int i = 0; i < node->getNumChildren(); ++i)
                {
                    auto* const chunk = dynamic_cast<SceneUtil::PositionAttitudeTransform*>(node->getChild(i));
                    if (chunk != nullptr && chunk->getPosition() == position && chunk->getNumChildren() == 1)
                        return static_cast<int>(i);
                }
                return -1;
            }

            /// \return A null pointer if the cell has no terrain
            osg::Geometry* getChunk(int x, int y) const
            {
                const int index = getChunkIndex(x, y);
                if (index == -1)
                    return nullptr;
                osg::Group* const chunk
                    = mRoot->getChild(0)->asGroup()->getChild(static_cast<unsigned int>(index))->asGroup();
                return chunk->getChild(0)->asGeometry();
            }

            osg::Geometry* getWater() const
            {
                osg::Group* const node = mRoot->getChild(0)->asGroup();
                for (unsigned int i = 0; i < node->getNumChildren(); ++i)
                    if (node->getChild(i)->getName() == "Far Water")
                        return node->getChild(i)->asGeometry();
                return nullptr;
            }
        };

        TEST_F(CSVRenderFarTerrainTest, outsideTheMapThereIsOnlyWater)
        {
            FarTerrain terrain(mRoot, mData);
            ASSERT_EQ(mRoot->getNumChildren(), 1u);
            EXPECT_EQ(getWater(), nullptr);

            terrain.setView({ 500, 500 }, 2, {});
            EXPECT_FALSE(terrain.buildSome());

            osg::Group* const node = mRoot->getChild(0)->asGroup();
            ASSERT_NE(getWater(), nullptr);
            EXPECT_EQ(getWater()->getVertexArray()->getNumElements(), 25u * 4u);
            EXPECT_EQ(node->getNumChildren(), 2u); // the camera of the composite maps and the water

            EXPECT_EQ(node->getNodeMask(), static_cast<osg::Node::NodeMask>(Mask_FarTerrain | Mask_FarWater));
            EXPECT_EQ(node->getChild(0)->getNodeMask(), static_cast<osg::Node::NodeMask>(Mask_FarTerrain));
            EXPECT_EQ(getWater()->getNodeMask(), static_cast<osg::Node::NodeMask>(Mask_FarWater));

            terrain.setView({ 500, 500 }, 0, {});
            EXPECT_EQ(getWater(), nullptr);
        }

        TEST_F(CSVRenderFarTerrainTest, chunksFollowTheLoadedCells)
        {
            setLand(0, 0, CSMWorld::RecordBase::State_BaseOnly);
            setLand(1, 0, CSMWorld::RecordBase::State_BaseOnly);
            setLand(6, 0, CSMWorld::RecordBase::State_BaseOnly);

            FarTerrain terrain(mRoot, mData);
            terrain.setView({ 0, 0 }, 6, { { 0, 0 } });
            buildAll(terrain);

            EXPECT_EQ(getChunk(0, 0), nullptr);
            ASSERT_NE(getChunk(1, 0), nullptr);
            EXPECT_EQ(getChunk(1, 0)->getVertexArray()->getNumElements(), 65u * 65u);
            EXPECT_EQ(getChunk(1, 0)->getNodeMask(), static_cast<osg::Node::NodeMask>(Mask_FarTerrain));
            ASSERT_NE(getChunk(6, 0), nullptr);
            EXPECT_EQ(getChunk(6, 0)->getVertexArray()->getNumElements(), 17u * 17u);
            EXPECT_EQ(getChunk(2, 0), nullptr); // no land

            // Without a call of buildSome: the terrain of the cell is there in the same frame.
            terrain.setView({ 0, 0 }, 6, {});
            ASSERT_NE(getChunk(0, 0), nullptr);
            EXPECT_EQ(getChunk(0, 0)->getVertexArray()->getNumElements(), 33u * 33u);

            terrain.setView({ 0, 0 }, 6, { { 0, 0 } });
            EXPECT_EQ(getChunk(0, 0), nullptr);

            terrain.setView({ 0, 0 }, 5, { { 0, 0 } });
            EXPECT_EQ(getChunk(6, 0), nullptr); // out of range
        }

        TEST_F(CSVRenderFarTerrainTest, onlyChangedCellsAreRebuilt)
        {
            for (int x = 1; x <= 4; ++x)
                setLand(x, 0, CSMWorld::RecordBase::State_BaseOnly);

            FarTerrain terrain(mRoot, mData);
            terrain.setView({ 0, 0 }, 4, {});
            buildAll(terrain);

            // Keeping the old ones alive makes the addresses unique.
            const std::vector<osg::ref_ptr<osg::Geometry>> old{ getChunk(1, 0), getChunk(2, 0), getChunk(3, 0),
                getChunk(4, 0) };
            for (const auto& chunk : old)
                ASSERT_TRUE(chunk.valid());

            terrain.landChanged({ 1, 0 });
            buildAll(terrain);
            EXPECT_NE(getChunk(1, 0), old[0].get());
            EXPECT_NE(getChunk(2, 0), old[1].get());
            EXPECT_EQ(getChunk(3, 0), old[2].get());
            EXPECT_EQ(getChunk(4, 0), old[3].get());

            terrain.landTexturesChanged();
            buildAll(terrain);
            EXPECT_NE(getChunk(4, 0), old[3].get());
            EXPECT_NE(getChunk(4, 0), nullptr);
        }

        TEST_F(CSVRenderFarTerrainTest, editedHeightsShowInTheChunk)
        {
            setLand(1, 0, CSMWorld::RecordBase::State_BaseOnly, 100.f);

            FarTerrain terrain(mRoot, mData);
            terrain.setView({ 0, 0 }, 2, {});
            buildAll(terrain);

            // The south west corner
            const auto getHeight = [&] {
                const auto& vertices = dynamic_cast<const osg::Vec3Array&>(*getChunk(1, 0)->getVertexArray());
                return vertices[0].z();
            };

            ASSERT_NE(getChunk(1, 0), nullptr);
            EXPECT_FLOAT_EQ(getHeight(), 100.f);

            setLand(1, 0, CSMWorld::RecordBase::State_Modified, 300.f);
            terrain.landChanged({ 1, 0 });
            buildAll(terrain);
            ASSERT_NE(getChunk(1, 0), nullptr);
            EXPECT_FLOAT_EQ(getHeight(), 300.f);
        }

        TEST_F(CSVRenderFarTerrainTest, chunkIsRebuiltWhenOnlyItsFlagsChange)
        {
            for (int x = 2; x <= 5; ++x)
                setLand(x, 0, CSMWorld::RecordBase::State_BaseOnly);

            FarTerrain terrain(mRoot, mData);
            terrain.setView({ 0, 0 }, 6, {});
            buildAll(terrain);

            const osg::ref_ptr<osg::Geometry> old3 = getChunk(3, 0);
            const osg::ref_ptr<osg::Geometry> old4 = getChunk(4, 0);
            ASSERT_TRUE(old3.valid());
            ASSERT_TRUE(old4.valid());

            // Cell 5 goes from level 2 to level 1, the level of the others.
            terrain.setView({ 1, 0 }, 6, {});
            buildAll(terrain);

            EXPECT_EQ(getChunk(3, 0), old3.get());
            ASSERT_NE(getChunk(4, 0), nullptr);
            EXPECT_NE(getChunk(4, 0), old4.get());
            EXPECT_EQ(getChunk(4, 0)->getVertexArray()->getNumElements(), old4->getVertexArray()->getNumElements());
        }

        TEST_F(CSVRenderFarTerrainTest, cellsBesideLoadedOnesAreBuiltFirst)
        {
            setLand(0, 0, CSMWorld::RecordBase::State_BaseOnly);
            setLand(5, 0, CSMWorld::RecordBase::State_BaseOnly);

            FarTerrain terrain(mRoot, mData);
            terrain.setView({ 0, 0 }, 6, { { 6, 0 } });
            buildAll(terrain);

            // The nodes are in the order of the first build.
            ASSERT_NE(getChunkIndex(0, 0), -1);
            ASSERT_NE(getChunkIndex(5, 0), -1);
            EXPECT_LT(getChunkIndex(5, 0), getChunkIndex(0, 0));
        }

        TEST(CSVRenderMaskTest, farTerrainAndWaterFollowTheButtons)
        {
            const unsigned int other = Mask_Reference | Mask_Lighting;
            EXPECT_EQ(addGameLighting(other), other | Mask_Sky);
            EXPECT_EQ(addGameLighting(other | Mask_Terrain), other | Mask_Terrain | Mask_Sky | Mask_FarTerrain);
            EXPECT_EQ(addGameLighting(other | Mask_Water), other | Mask_Water | Mask_Sky | Mask_FarWater);
            EXPECT_EQ(addGameLighting(other | Mask_FarTerrain | Mask_FarWater), other | Mask_Sky);
        }

        TEST_F(CSVRenderFarTerrainTest, waterIsTheSameInLoadedAndFarCells)
        {
            const osg::ref_ptr<osg::Group> cellNode = new osg::Group;
            CellWater cellWater(mData, cellNode, addCell(0, 0), CSMWorld::CellCoordinates(0, 0));

            const auto getTransform
                = [&] { return dynamic_cast<osg::PositionAttitudeTransform*>(cellNode->getChild(0)); };
            const auto hasShader = [](const osg::Node& node) {
                return node.getStateSet()->getAttribute(osg::StateAttribute::PROGRAM) != nullptr;
            };
            const auto getCellWater
                = [&]() -> osg::Node& { return *getTransform()->getChild(0)->asGroup()->getChild(0); };

            ASSERT_NE(getTransform(), nullptr);
            ASSERT_EQ(getTransform()->getChild(0)->asGroup()->getNumChildren(), 1u);
            EXPECT_FALSE(hasShader(getCellWater()));

            mData.setUseGameShaders(true);
            cellWater.reloadAssets(); // as the views do
            EXPECT_TRUE(hasShader(getCellWater()));

            {
                FarTerrain terrain(mRoot, mData);
                terrain.setView({ 0, 0 }, 1, { { 0, 0 } });
                ASSERT_NE(getWater(), nullptr);
                EXPECT_TRUE(hasShader(*getWater()));

                const auto& vertices = dynamic_cast<const osg::Vec3Array&>(*getWater()->getVertexArray());
                EXPECT_FLOAT_EQ(vertices[0].z(), static_cast<float>(getTransform()->getPosition().z()));
                EXPECT_FLOAT_EQ(vertices[0].z(), -1.f);

                // The next water has the same state.
                const osg::ref_ptr<osg::StateSet> stateSet = getWater()->getStateSet();
                terrain.setView({ 1, 0 }, 1, { { 0, 0 } });
                ASSERT_NE(getWater(), nullptr);
                EXPECT_EQ(getWater()->getStateSet(), stateSet.get());
            }

            mData.setUseGameShaders(false);
            cellWater.reloadAssets();
            EXPECT_FALSE(hasShader(getCellWater()));
        }

        TEST_F(CSVRenderFarTerrainTest, waterHasTheOpacityOfTheGameOnlyInGameMode)
        {
            Fallback::Map::init({ { "Water_World_Alpha", "0.75" } });
            checkOpacity(0.75f);
        }

        TEST_F(CSVRenderFarTerrainTest, waterKeepsTheOpacityOfTheEditorWithoutTheFallback)
        {
            checkOpacity(0.5f);
        }

        TEST_F(CSVRenderFarTerrainTest, landIsAddedAndDeleted)
        {
            FarTerrain terrain(mRoot, mData);
            terrain.setView({ 0, 0 }, 2, {});
            buildAll(terrain);
            EXPECT_EQ(getChunk(1, 1), nullptr);

            setLand(1, 1, CSMWorld::RecordBase::State_BaseOnly);
            terrain.landChanged({ 1, 1 });
            buildAll(terrain);
            EXPECT_NE(getChunk(1, 1), nullptr);

            setLand(1, 1, CSMWorld::RecordBase::State_Deleted);
            terrain.landChanged({ 1, 1 });
            buildAll(terrain);
            EXPECT_EQ(getChunk(1, 1), nullptr);

            // Undo
            setLand(1, 1, CSMWorld::RecordBase::State_BaseOnly);
            terrain.landChanged({ 1, 1 });
            buildAll(terrain);
            EXPECT_NE(getChunk(1, 1), nullptr);
        }

        TEST_F(CSVRenderFarTerrainTest, storageWithoutAlterationIgnoresDeletedLand)
        {
            setLand(3, 4, CSMWorld::RecordBase::State_BaseOnly);
            setLand(5, 6, CSMWorld::RecordBase::State_Deleted);

            TerrainStorage withoutAlteration(mData, false);
            const TerrainStorage withAlteration(mData);
            ESMTerrain::Storage& storage = withoutAlteration;

            EXPECT_FALSE(withoutAlteration.useAlteration());
            EXPECT_TRUE(withAlteration.useAlteration());
            EXPECT_TRUE(storage.getLand(ESM::ExteriorCellLocation(3, 4, ESM::Cell::sDefaultWorldspaceId)).valid());
            EXPECT_FALSE(storage.getLand(ESM::ExteriorCellLocation(5, 6, ESM::Cell::sDefaultWorldspaceId)).valid());
        }

        TEST_F(CSVRenderFarTerrainTest, recordsDoNotChange)
        {
            setLand(1, 0, CSMWorld::RecordBase::State_BaseOnly);
            const CSMWorld::Record<CSMWorld::Land>& record = mData.getLand().getRecord(0);
            const ESM::Land::LandData* const landData = record.mBase.getLandData();
            ASSERT_NE(landData, nullptr);
            const auto heights = landData->mHeights;

            {
                FarTerrain terrain(mRoot, mData);
                terrain.setView({ 0, 0 }, 1, {});
                buildAll(terrain);
                ASSERT_NE(getChunk(1, 0), nullptr);
            }

            EXPECT_EQ(mData.getLand().getSize(), 1);
            EXPECT_EQ(record.mState, CSMWorld::RecordBase::State_BaseOnly);
            EXPECT_EQ(record.mBase.getLandData(), landData);
            EXPECT_EQ(landData->mHeights, heights);
        }

        TEST_F(CSVRenderFarTerrainTest, boundsAndIntersectionsIgnoreIt)
        {
            setLand(0, 0, CSMWorld::RecordBase::State_BaseOnly);

            FarTerrain terrain(mRoot, mData);
            terrain.setView({ 0, 0 }, 1, {});
            buildAll(terrain);
            ASSERT_NE(getChunk(0, 0), nullptr);

            const auto isHit = [](osg::Node& node) {
                const double centre = Constants::CellSizeInUnits / 2.0;
                osg::ref_ptr<osgUtil::LineSegmentIntersector> intersector
                    = new osgUtil::LineSegmentIntersector(osgUtil::Intersector::MODEL,
                        osg::Vec3d(centre + 10, centre + 20, 9000), osg::Vec3d(centre + 10, centre + 20, -9000));
                osgUtil::IntersectionVisitor visitor(intersector); // default mask, as in an empty scene
                node.accept(visitor);
                return intersector->containsIntersections();
            };

            EXPECT_TRUE(isHit(*getChunk(0, 0)->getParent(0))); // the segment does cross the terrain
            EXPECT_TRUE(isHit(*getWater()));
            EXPECT_FALSE(isHit(*mRoot));

            osg::ComputeBoundsVisitor visitor;
            mRoot->accept(visitor);
            EXPECT_FALSE(visitor.getBoundingBox().valid());
            EXPECT_FALSE(mRoot->getBound().valid());
        }

        TEST_F(CSVRenderFarTerrainTest, nothingIsLeftAfterDestruction)
        {
            setLand(0, 0, CSMWorld::RecordBase::State_BaseOnly);

            // Each registered manager reports its own attributes. Both chunk managers use the same name.
            const auto isReported = [&](const std::string& attribute) {
                const osg::ref_ptr<osg::Stats> stats = new osg::Stats("test");
                mData.getResourceSystem()->reportStats(1, stats);
                double value = 0;
                return stats->getAttribute(1, attribute, value);
            };

            auto terrain = std::make_unique<FarTerrain>(mRoot, mData);
            terrain->setView({ 0, 0 }, 1, {});
            buildAll(*terrain);
            EXPECT_TRUE(isReported("Terrain Chunk Count"));
            EXPECT_TRUE(isReported("Terrain Texture Count"));

            terrain.reset();
            EXPECT_EQ(mRoot->getNumChildren(), 0u);
            EXPECT_FALSE(isReported("Terrain Chunk Count"));
            EXPECT_FALSE(isReported("Terrain Texture Count"));
        }
    }
}
