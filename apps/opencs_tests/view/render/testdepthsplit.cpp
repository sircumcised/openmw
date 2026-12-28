#include <apps/opencs/model/world/data.hpp>
#include <apps/opencs/view/render/depthsplit.hpp>
#include <apps/opencs/view/render/mask.hpp>

#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/sceneutil/stateupdater.hpp>
#include <components/toutf8/toutf8.hpp>

#include <gtest/gtest.h>

#include <osg/Camera>
#include <osg/CullSettings>
#include <osg/FrameStamp>
#include <osg/GL>
#include <osg/Geometry>
#include <osg/Group>
#include <osg/Matrixd>
#include <osg/Matrixf>
#include <osg/Node>
#include <osg/Vec3d>
#include <osg/Vec3f>
#include <osg/View>
#include <osg/Viewport>
#include <osg/ref_ptr>

#include <osgUtil/IntersectionVisitor>
#include <osgUtil/LineSegmentIntersector>
#include <osgUtil/RenderLeaf>
#include <osgUtil/RenderStage>
#include <osgUtil/SceneView>
#include <osgUtil/StateGraph>
#include <osgUtil/Statistics>

#include <osgViewer/GraphicsWindow>
#include <osgViewer/View>

#include <array>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace CSVRender
{
    namespace
    {
        constexpr double sNear = 1;
        constexpr double sFar = 819200;
        constexpr double sBoundary = 8192;

        void expectNear(const osg::Matrixd& actual, const osg::Matrixd& expected)
        {
            for (int row = 0; row < 4; ++row)
                for (int column = 0; column < 4; ++column)
                    EXPECT_NEAR(actual(row, column), expected(row, column), 1e-6) << row << ", " << column;
        }

        // Distance between two neighbouring values of a depth buffer with 24 bits
        double getDepthStep(const osg::Matrixd& projection, double distance)
        {
            const double depth = projection(3, 2) / distance - projection(2, 2); // from -1 to 1
            const double next = depth + 2.0 / (std::pow(2.0, 24) - 1.0);
            return projection(3, 2) / (next + projection(2, 2)) - distance;
        }

        TEST(CSVRenderDepthSplitTest, rangesOverlapAtBoundary)
        {
            const std::array<DepthRange, 2> ranges = splitDepth(sNear, sFar, sBoundary);
            EXPECT_NEAR(ranges[0].mNear, 8171.52, 1e-6);
            EXPECT_EQ(ranges[0].mFar, 819200);
            EXPECT_EQ(ranges[1].mNear, 1);
            EXPECT_EQ(ranges[1].mFar, 8192);
        }

        TEST(CSVRenderDepthSplitTest, projectionKeepsFieldOfView)
        {
            const osg::Matrixd projection = osg::Matrixd::perspective(90, 16.0 / 9.0, sNear, sFar);

            for (const DepthRange& range : splitDepth(sNear, sFar, sBoundary))
            {
                SCOPED_TRACE(range.mNear);
                double fieldOfView, aspectRatio, nearDistance, farDistance;
                ASSERT_TRUE(replaceDepthRange(projection, range)
                        .getPerspective(fieldOfView, aspectRatio, nearDistance, farDistance));
                EXPECT_NEAR(fieldOfView, 90, 1e-6);
                EXPECT_NEAR(aspectRatio, 16.0 / 9.0, 1e-6);
                EXPECT_NEAR(nearDistance / range.mNear, 1, 1e-6);
                EXPECT_NEAR(farDistance / range.mFar, 1, 1e-6);
            }
        }

        TEST(CSVRenderDepthSplitTest, farPrecisionAt50Cells)
        {
            const double distance = 50 * 8192;
            const osg::Matrixd projection = osg::Matrixd::perspective(90, 16.0 / 9.0, sNear, sFar);
            const osg::Matrixd farProjection = replaceDepthRange(projection, splitDepth(sNear, sFar, sBoundary)[0]);

            EXPECT_GT(getDepthStep(farProjection, distance), 0);
            EXPECT_LT(getDepthStep(farProjection, distance), 2);
            EXPECT_GT(getDepthStep(projection, distance), 1000); // what the split is for
        }

        struct CSVRenderDepthSplitViewTest : ::testing::Test
        {
            static constexpr unsigned int sCullMask = Mask_Reference | Mask_Sky | Mask_FarTerrain | Mask_FarWater;

            CSMWorld::Data mData{ ToUTF8::WINDOWS_1252, Files::PathContainer(), std::vector<std::string>(),
                std::filesystem::path() };
            osg::ref_ptr<osgViewer::GraphicsWindowEmbedded> mWindow
                = new osgViewer::GraphicsWindowEmbedded(0, 0, 1600, 900);
            osg::ref_ptr<osgViewer::View> mView = new osgViewer::View;
            osg::ref_ptr<osg::Group> mScene = new osg::Group;
            std::unique_ptr<DepthSplit> mSplit; // last, because it needs the others when it is destroyed

            // As in RenderWidget
            CSVRenderDepthSplitViewTest()
            {
                osg::Camera& camera = *mView->getCamera();
                camera.setGraphicsContext(mWindow);
                camera.setViewport(new osg::Viewport(0, 0, 1600, 900));
                camera.setComputeNearFarMode(osg::CullSettings::DO_NOT_COMPUTE_NEAR_FAR);
                camera.setProjectionMatrixAsPerspective(90, 16.0 / 9.0, sNear, sFar);
                camera.setCullMask(sCullMask);
                mView->setLightingMode(osg::View::NO_LIGHT);
                mView->setSceneData(mScene.get());

                mSplit = std::make_unique<DepthSplit>(*mView, *mScene, *mData.getResourceSystem()->getSceneManager());
            }

            osg::Camera& getSlave(unsigned int index) { return *mView->getSlave(index)._camera; }

            // A square in front of the camera, which covers about a tenth of the height of the picture.
            static osg::ref_ptr<osg::Group> makeSquare(float distance, unsigned int mask, float x = 0.f)
            {
                const float size = distance * 0.2f;
                osg::ref_ptr<osg::Group> group = new osg::Group;
                group->setNodeMask(mask);
                group->addChild(osg::createTexturedQuadGeometry(osg::Vec3f(x - size / 2, -size / 2, -distance),
                    osg::Vec3f(size, 0.f, 0.f), osg::Vec3f(0.f, size, 0.f)));
                return group;
            }

            void setScene(osg::Node* node)
            {
                mScene->removeChildren(0, mScene->getNumChildren());
                mScene->addChild(node);
            }

            // Number of drawables after a real cull traversal, which needs no OpenGL
            static int countDrawn(osg::Camera& camera)
            {
                osg::ref_ptr<osgUtil::SceneView> sceneView = new osgUtil::SceneView;
                sceneView->setDefaults(0u);
                sceneView->setCamera(&camera, false);
                sceneView->setFrameStamp(new osg::FrameStamp);
                sceneView->inheritCullSettings(camera);
                sceneView->cull();
                osgUtil::Statistics statistics;
                sceneView->getStats(statistics);
                return statistics.numDrawables;
            }

            // In the far and in the near range
            std::pair<int, int> countDrawn(osg::Node* node)
            {
                setScene(node);
                mView->updateSlaves();
                EXPECT_EQ(countDrawn(*mView->getCamera()), 0);
                return { countDrawn(getSlave(0)), countDrawn(getSlave(1)) };
            }
        };

        TEST_F(CSVRenderDepthSplitViewTest, camerasDrawInOrderAndOnlyTheMainCameraClearsTheColour)
        {
            ASSERT_EQ(mView->getNumSlaves(), 2u);
            EXPECT_EQ(mWindow->getCameras().size(), 3u);

            EXPECT_EQ(
                mView->getCamera()->getClearMask(), static_cast<GLbitfield>(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT));
            EXPECT_EQ(getSlave(0).getClearMask(), 0u);
            EXPECT_EQ(getSlave(1).getClearMask(), static_cast<GLbitfield>(GL_DEPTH_BUFFER_BIT));

            const osg::CameraRenderOrderSortOp isBefore{};
            EXPECT_TRUE(isBefore(mView->getCamera(), &getSlave(0)));
            EXPECT_TRUE(isBefore(&getSlave(0), &getSlave(1)));

            for (unsigned int i = 0; i < 2; ++i)
            {
                SCOPED_TRACE(i);
                EXPECT_FALSE(getSlave(i).getAllowEventFocus());
                EXPECT_EQ(getSlave(i).getStats(), nullptr);
                // Otherwise the viewer updates the scene again for every slave.
                EXPECT_TRUE(mView->getSlave(i)._useMastersSceneData);
            }
        }

        TEST_F(CSVRenderDepthSplitViewTest, slavesFollowTheMainCamera)
        {
            const std::array<DepthRange, 2> ranges = splitDepth(sNear, sFar, sBoundary);
            osg::Camera& master = *mView->getCamera();

            const auto check = [&] {
                mView->updateSlaves();
                for (unsigned int i = 0; i < 2; ++i)
                {
                    SCOPED_TRACE(i);
                    osg::Camera& slave = getSlave(i);
                    expectNear(slave.getProjectionMatrix(), replaceDepthRange(master.getProjectionMatrix(), ranges[i]));
                    EXPECT_EQ(slave.getViewMatrix(), master.getViewMatrix());

                    const auto* uniforms
                        = dynamic_cast<const SceneUtil::PerViewUniformStateUpdater*>(slave.getCullCallback());
                    ASSERT_NE(uniforms, nullptr);
                    EXPECT_EQ(uniforms->getProjectionMatrix(), osg::Matrixf(slave.getProjectionMatrix()));
                }
            };

            check();

            master.setProjectionMatrixAsPerspective(50, 1.5, sNear, sFar);
            master.setViewMatrixAsLookAt(osg::Vec3d(10, 20, 30), osg::Vec3d(500, 0, 0), osg::Vec3d(0, 0, 1));
            check();

            mWindow->resized(0, 0, 800, 600);
            check();
            for (unsigned int i = 0; i < 2; ++i)
            {
                EXPECT_EQ(getSlave(i).getViewport()->width(), 800);
                EXPECT_EQ(getSlave(i).getViewport()->height(), 600);
            }
        }

        TEST_F(CSVRenderDepthSplitViewTest, everyObjectIsDrawnInTheRangesItReaches)
        {
            using Drawn = std::pair<int, int>;
            EXPECT_EQ(countDrawn(makeSquare(100, Mask_Reference)), Drawn(0, 1));
            EXPECT_EQ(countDrawn(makeSquare(8180, Mask_Reference)), Drawn(1, 1));
            EXPECT_EQ(countDrawn(makeSquare(20000, Mask_Reference)), Drawn(1, 0));
            EXPECT_EQ(countDrawn(makeSquare(8180, Mask_FarTerrain)), Drawn(1, 1));
            EXPECT_EQ(countDrawn(makeSquare(8180, Mask_FarWater)), Drawn(1, 1));
            EXPECT_EQ(countDrawn(makeSquare(8180, Mask_Sky)), Drawn(1, 0));
            EXPECT_EQ(countDrawn(makeSquare(8180, Mask_Pathgrid)), Drawn(0, 0));

            mSplit->setCullMask(Mask_Pathgrid | Mask_Sky);
            EXPECT_EQ(countDrawn(makeSquare(8180, Mask_Pathgrid)), Drawn(1, 1));
            EXPECT_EQ(countDrawn(makeSquare(8180, Mask_Sky)), Drawn(1, 0));
            EXPECT_EQ(countDrawn(makeSquare(8180, Mask_Reference)), Drawn(0, 0));
        }

        TEST_F(CSVRenderDepthSplitViewTest, nodesOnTopAreDrawnOnceInTheNearRange)
        {
            for (const float distance : { 100.f, 8180.f, 20000.f })
            {
                SCOPED_TRACE(distance);
                const osg::ref_ptr<osg::Group> marker = makeSquare(distance, Mask_Reference);
                keepOnTop(*marker);
                // The parent must not be culled either.
                osg::ref_ptr<osg::Group> cell = new osg::Group;
                cell->addChild(marker);
                EXPECT_EQ(countDrawn(cell.get()), std::make_pair(0, 1));
            }

            const osg::ref_ptr<osg::Group> outside = makeSquare(20000, Mask_Reference, 100000);
            keepOnTop(*outside);
            EXPECT_EQ(countDrawn(outside.get()), std::make_pair(0, 0));

            const osg::ref_ptr<osg::Group> marker = makeSquare(20000, Mask_Reference);
            keepOnTop(*marker);
            setScene(marker);
            mSplit.reset();
            EXPECT_EQ(countDrawn(*mView->getCamera()), 1);
        }

        // A driver may drop a display list behind the far plane, even with GL_DEPTH_CLAMP.
        TEST_F(CSVRenderDepthSplitViewTest, nodesOnTopAreBeforeTheFarPlane)
        {
            const osg::ref_ptr<osg::Group> marker = makeSquare(20000, Mask_Reference);
            keepOnTop(*marker);
            setScene(marker);
            mView->updateSlaves();

            osg::Camera& camera = getSlave(1);
            osg::ref_ptr<osgUtil::SceneView> sceneView = new osgUtil::SceneView;
            sceneView->setDefaults(0u);
            sceneView->setCamera(&camera, false);
            sceneView->setFrameStamp(new osg::FrameStamp);
            sceneView->inheritCullSettings(camera);
            sceneView->cull();

            int leaves = 0;
            for (const osgUtil::StateGraph* graph : sceneView->getRenderStage()->getStateGraphList())
            {
                for (const osg::ref_ptr<osgUtil::RenderLeaf>& leaf : graph->_leaves)
                {
                    ++leaves;
                    double left, right, bottom, top, nearDistance, farDistance;
                    ASSERT_TRUE(leaf->_projection->getFrustum(left, right, bottom, top, nearDistance, farDistance));
                    EXPECT_NEAR(nearDistance, sNear, 1e-6);
                    EXPECT_NEAR(farDistance / sFar, 1, 1e-6);
                }
            }
            EXPECT_EQ(leaves, 1);
        }

        TEST_F(CSVRenderDepthSplitViewTest, mainCameraCanStillPick)
        {
            setScene(makeSquare(20000, Mask_Reference));

            osg::ref_ptr<osgUtil::LineSegmentIntersector> intersector = new osgUtil::LineSegmentIntersector(
                osgUtil::Intersector::MODEL, osg::Vec3d(1, 2, 0), osg::Vec3d(1, 2, -30000));
            osgUtil::IntersectionVisitor visitor(intersector);
            visitor.setTraversalMask(Mask_Reference);
            mView->getCamera()->accept(visitor);

            ASSERT_TRUE(intersector->containsIntersections());
            EXPECT_NEAR(intersector->getFirstIntersection().getWorldIntersectPoint().z(), -20000, 1);
        }

        TEST_F(CSVRenderDepthSplitViewTest, destructorGivesTheSceneBackToTheMainCamera)
        {
            setScene(makeSquare(20000, Mask_Pathgrid));
            mSplit->setCullMask(Mask_Pathgrid);
            const osg::Matrixd projection = mView->getCamera()->getProjectionMatrix();

            mSplit.reset();

            EXPECT_EQ(mView->getNumSlaves(), 0u);
            EXPECT_EQ(mWindow->getCameras().size(), 1u);
            EXPECT_EQ(mScene->getNumParents(), 1u);
            EXPECT_EQ(mView->getCamera()->getCullMask(), static_cast<osg::Node::NodeMask>(Mask_Pathgrid));
            EXPECT_EQ(mView->getCamera()->getProjectionMatrix(), projection);
            EXPECT_EQ(countDrawn(*mView->getCamera()), 1);
        }
    }
}
