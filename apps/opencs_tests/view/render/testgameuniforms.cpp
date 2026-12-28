#include <apps/opencs/view/render/gameuniforms.hpp>

#include <components/sceneutil/stateupdater.hpp>

#include <gtest/gtest.h>

#include <osg/Camera>
#include <osg/FrameStamp>
#include <osg/Group>
#include <osg/NodeCallback>
#include <osg/NodeVisitor>
#include <osg/StateSet>
#include <osg/Uniform>
#include <osg/Viewport>
#include <osg/ref_ptr>

#include <osgUtil/CullVisitor>
#include <osgUtil/SceneView>
#include <osgUtil/StateGraph>
#include <osgUtil/UpdateVisitor>

#include <string>
#include <utility>

namespace CSVRender
{
    namespace
    {
        constexpr float sMissing = -1.f;

        /// Reads the uniforms that apply to its node in the cull traversal.
        struct ReadUniforms : osg::NodeCallback
        {
            float mEmissiveMult = sMissing;
            float mSpecStrength = sMissing;

            static float find(const osgUtil::StateGraph* graph, const std::string& name)
            {
                float result = sMissing;
                for (; graph != nullptr; graph = graph->_parent)
                {
                    const osg::StateSet* const stateSet = graph->getStateSet();
                    const osg::Uniform* const uniform = stateSet == nullptr ? nullptr : stateSet->getUniform(name);
                    if (uniform != nullptr)
                    {
                        uniform->get(result);
                        break;
                    }
                }
                return result;
            }

            void operator()(osg::Node* node, osg::NodeVisitor* visitor) override
            {
                const osgUtil::StateGraph* const graph
                    = static_cast<osgUtil::CullVisitor*>(visitor)->getCurrentStateGraph();
                mEmissiveMult = find(graph, "emissiveMult");
                mSpecStrength = find(graph, "specStrength");
                traverse(node, visitor);
            }
        };

        struct CSVRenderGameUniformsTest : ::testing::Test
        {
            osg::ref_ptr<osg::Camera> mCamera = new osg::Camera;
            osg::ref_ptr<osg::Group> mRoot = new osg::Group;
            osg::ref_ptr<ReadUniforms> mReader = new ReadUniforms;
            unsigned int mFrame = 0;

            // As in RenderWidget
            CSVRenderGameUniformsTest()
            {
                mRoot->addUpdateCallback(new SceneUtil::StateUpdater);
                mRoot->addUpdateCallback(new SceneUtil::SharedUniformStateUpdater(1.f));

                osg::ref_ptr<osg::Group> object = new osg::Group;
                object->setCullingActive(false);
                object->setCullCallback(mReader);
                mRoot->addChild(object);

                mCamera->setViewport(new osg::Viewport(0, 0, 160, 90));
                mCamera->setProjectionMatrixAsPerspective(90, 16.0 / 9.0, 1, 1000);
                mCamera->addChild(mRoot);
            }

            /// \return emissiveMult and specStrength at the object. Needs no OpenGL.
            std::pair<float, float> drawFrame()
            {
                ++mFrame;
                osg::ref_ptr<osg::FrameStamp> frameStamp = new osg::FrameStamp;
                frameStamp->setFrameNumber(mFrame);

                osg::ref_ptr<osgUtil::UpdateVisitor> update = new osgUtil::UpdateVisitor;
                update->setFrameStamp(frameStamp);
                update->setTraversalNumber(mFrame);
                mRoot->accept(*update);

                mReader->mEmissiveMult = sMissing;
                mReader->mSpecStrength = sMissing;

                osg::ref_ptr<osgUtil::SceneView> sceneView = new osgUtil::SceneView;
                sceneView->setDefaults(0u);
                sceneView->setCamera(mCamera, false);
                sceneView->setFrameStamp(frameStamp);
                sceneView->cull();
                return { mReader->mEmissiveMult, mReader->mSpecStrength };
            }
        };

        TEST_F(CSVRenderGameUniformsTest, objectsSeeThemInEveryFrameUntilTheyAreRemoved)
        {
            const std::pair<float, float> missing(sMissing, sMissing);
            const std::pair<float, float> ones(1.f, 1.f);

            for (int i = 0; i < 3; ++i)
                EXPECT_EQ(drawFrame(), missing);

            const osg::ref_ptr<GameUniforms> uniforms = new GameUniforms;
            for (int entry = 0; entry < 2; ++entry)
            {
                SCOPED_TRACE(entry);
                mRoot->addCullCallback(uniforms);
                for (int i = 0; i < 3; ++i)
                    EXPECT_EQ(drawFrame(), ones);

                mRoot->removeCullCallback(uniforms);
                for (int i = 0; i < 3; ++i)
                    EXPECT_EQ(drawFrame(), missing);
            }
        }

        TEST_F(CSVRenderGameUniformsTest, valueOfTheMaterialWins)
        {
            mRoot->addCullCallback(new GameUniforms);
            mRoot->getChild(0)->getOrCreateStateSet()->addUniform(new osg::Uniform("emissiveMult", 3.f));
            EXPECT_EQ(drawFrame(), std::make_pair(3.f, 1.f));
        }
    }
}
