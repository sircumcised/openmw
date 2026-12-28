#include <apps/opencs/model/world/data.hpp>
#include <apps/opencs/model/world/gamesettings.hpp>
#include <apps/opencs/view/render/gamesky.hpp>
#include <apps/opencs/view/render/mask.hpp>

#include <components/fallback/fallback.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/toutf8/toutf8.hpp>
#include <components/weather/weathercalc.hpp>

#include <gtest/gtest.h>

#include <osg/Array>
#include <osg/BoundingBox>
#include <osg/ComputeBoundsVisitor>
#include <osg/Geometry>
#include <osg/Group>
#include <osg/Matrixd>
#include <osg/Node>
#include <osg/PrimitiveSet>
#include <osg/Vec3d>
#include <osg/Vec3f>
#include <osg/Vec4f>
#include <osg/ref_ptr>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace CSVRender
{
    namespace
    {
        osg::ref_ptr<osg::Geometry> makeGeometry(unsigned int vertices)
        {
            osg::ref_ptr<osg::Geometry> geometry = new osg::Geometry;
            geometry->setVertexArray(new osg::Vec3Array(vertices));
            geometry->addPrimitiveSet(new osg::DrawArrays(osg::PrimitiveSet::POINTS, 0, vertices));
            return geometry;
        }

        // Alpha of every vertex of the first child of the group
        std::vector<float> getAlpha(osg::Group& group)
        {
            std::vector<float> result;
            const osg::Geometry* geometry = group.getChild(0)->asGeometry();
            if (geometry == nullptr)
                return result;
            const auto* colours = dynamic_cast<const osg::Vec4Array*>(geometry->getColorArray());
            if (colours == nullptr)
                return result;
            for (const osg::Vec4f& colour : *colours)
                result.push_back(colour.a());
            return result;
        }

        TEST(CSVRenderGameSkyTest, atmosphereFadesAtEverySecondVertex)
        {
            osg::ref_ptr<osg::Group> group = new osg::Group;
            group->addChild(makeGeometry(4));
            prepareSkyMesh(*group, SkyMesh::Atmosphere);
            EXPECT_EQ(getAlpha(*group), (std::vector<float>{ 1.f, 0.f, 1.f, 0.f }));
        }

        TEST(CSVRenderGameSkyTest, cloudsFadeInTheTwoBottomRows)
        {
            osg::ref_ptr<osg::Group> group = new osg::Group;
            group->addChild(makeGeometry(66));
            prepareSkyMesh(*group, SkyMesh::Clouds);
            const std::vector<float> alpha = getAlpha(*group);
            ASSERT_EQ(alpha.size(), 66u);
            EXPECT_EQ(alpha[32], 1.f);
            EXPECT_EQ(alpha[33], 0.25098f);
            EXPECT_EQ(alpha[48], 0.25098f);
            EXPECT_EQ(alpha[49], 0.f);
            EXPECT_EQ(alpha[64], 0.f);
            EXPECT_EQ(alpha[65], 1.f);
        }

        TEST(CSVRenderGameSkyTest, sharedGeometryStaysUnchangedSoStarsCanBePreparedAgain)
        {
            const osg::ref_ptr<osg::Geometry> shared = makeGeometry(2);
            osg::ref_ptr<osg::Vec4Array> colours = new osg::Vec4Array;
            colours->push_back(osg::Vec4f(1.f, 1.f, 1.f, 1.f));
            colours->push_back(osg::Vec4f(0.5f, 0.5f, 0.5f, 1.f));
            shared->setColorArray(colours.get(), osg::Array::BIND_PER_VERTEX);

            for (int i = 0; i < 2; ++i)
            {
                SCOPED_TRACE(i);
                osg::ref_ptr<osg::Group> inner = new osg::Group;
                inner->addChild(shared);
                osg::ref_ptr<osg::Group> group = new osg::Group;
                group->addChild(inner);

                prepareSkyMesh(*group, SkyMesh::Stars);

                EXPECT_EQ(getAlpha(*inner), (std::vector<float>{ 1.f, 0.f }));
                EXPECT_NE(inner->getChild(0), shared.get());
                EXPECT_EQ(shared->getColorArray(), colours.get());
                EXPECT_EQ((*colours)[0], osg::Vec4f(1.f, 1.f, 1.f, 1.f));
            }
        }

        // The clip coordinates of a point must not depend on the near and far plane of the camera, except the depth.
        TEST(CSVRenderGameSkyTest, projectionKeepsTheAnglesAndIgnoresNearAndFar)
        {
            const osg::Vec3d point(300, -200, -9000);
            for (const double nearDistance : { 1.0, 8192.0 })
            {
                SCOPED_TRACE(nearDistance);
                const osg::Matrixd camera = osg::Matrixd::perspective(75, 1.5, nearDistance, nearDistance * 2);
                const osg::Vec3d expected = point * camera;
                const osg::Vec3d actual = point * getSkyProjection(camera);
                EXPECT_NEAR(actual.x(), expected.x(), 1e-9);
                EXPECT_NEAR(actual.y(), expected.y(), 1e-9);
                for (const double distance : { 2.0, 9000.0, 900000.0 })
                {
                    const osg::Vec3d projected = osg::Vec3d(0, 0, -distance) * getSkyProjection(camera);
                    EXPECT_GT(projected.z(), -1.0) << distance;
                    EXPECT_LT(projected.z(), 1.0) << distance;
                }
            }
        }

        TEST(CSVRenderGameSkyTest, orthographicCameraGetsAPerspectiveWithTheSameAspectRatio)
        {
            const osg::Matrixd actual = getSkyProjection(osg::Matrixd::ortho(-2000, 2000, -1000, 1000, 1, 819200));
            double fieldOfView, aspectRatio, nearDistance, farDistance;
            ASSERT_TRUE(actual.getPerspective(fieldOfView, aspectRatio, nearDistance, farDistance));
            EXPECT_NEAR(fieldOfView, 90, 1e-6);
            EXPECT_NEAR(aspectRatio, 2, 1e-6);
        }

        TEST(CSVRenderGameSkyTest, missingFilesGiveAnEmptySkyThatDetachesItself)
        {
            Fallback::Map::clear();
            CSMWorld::Data data{ ToUTF8::WINDOWS_1252, Files::PathContainer(), std::vector<std::string>(),
                std::filesystem::path() };
            osg::ref_ptr<osg::Group> root = new osg::Group;

            auto sky = std::make_unique<GameSky>(
                root.get(), *data.getResourceSystem()->getSceneManager(), CSMWorld::loadGameSettings({}));

            ASSERT_EQ(root->getNumChildren(), 1u);
            EXPECT_EQ(root->getChild(0)->getNodeMask(), static_cast<osg::Node::NodeMask>(Mask_Sky));
            ASSERT_NE(root->getChild(0)->asGroup(), nullptr);
            EXPECT_EQ(root->getChild(0)->asGroup()->getNumChildren(), 0u);

            sky->setState(WeatherCalc::calculate(0, 12));
            sky->setStormDirection(osg::Vec3f(1.f, 0.f, 0.f));
            EXPECT_FALSE(sky->update(1.f));

            sky.reset();
            EXPECT_EQ(root->getNumChildren(), 0u);
        }

        TEST(CSVRenderGameSkyTest, sceneBoundsIgnoreTheSky)
        {
            CSMWorld::Data data{ ToUTF8::WINDOWS_1252, Files::PathContainer(), std::vector<std::string>(),
                std::filesystem::path() };
            osg::ref_ptr<osg::Group> root = new osg::Group;
            const GameSky sky(root.get(), *data.getResourceSystem()->getSceneManager(), CSMWorld::loadGameSettings({}));

            osg::ref_ptr<osg::Geometry> dome = makeGeometry(2);
            dome->setVertexArray(new osg::Vec3Array(2, std::vector<osg::Vec3f>{ { -9, -9, -9 }, { 9, 9, 9 } }.data()));
            root->getChild(0)->asGroup()->addChild(dome);

            osg::ComputeBoundsVisitor visitor; // default mask, as in the fallback of CameraController::setup
            root->accept(visitor);

            EXPECT_FALSE(visitor.getBoundingBox().valid());
            EXPECT_FALSE(root->getBound().valid());
        }
    }
}
