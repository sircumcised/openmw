#include "depthsplit.hpp"

#include <cstddef>
#include <string>

#include <osg/Camera>
#include <osg/CullSettings>
#include <osg/GL>
#include <osg/GLDefines>
#include <osg/Group>
#include <osg/Matrix>
#include <osg/Node>
#include <osg/StateAttribute>
#include <osg/StateSet>
#include <osg/View>

#include <osgUtil/CullVisitor>

#include <osgViewer/View>

#include <components/misc/constants.hpp>
#include <components/sceneutil/nodecallback.hpp>
#include <components/sceneutil/stateupdater.hpp>

#include "mask.hpp"

namespace
{
    const std::string sFarCamera = "Game Far Range";
    const std::string sNearCamera = "Game Near Range";

    constexpr osg::CullSettings::CullingMode sPlaneCulling
        = osg::CullSettings::NEAR_PLANE_CULLING | osg::CullSettings::FAR_PLANE_CULLING;

    /// Makes a slave follow the main camera. The viewer calls this in every frame, between update and cull.
    class UpdateRange : public osg::View::Slave::UpdateSlaveCallback
    {
    public:
        UpdateRange(std::size_t index, SceneUtil::PerViewUniformStateUpdater* uniforms)
            : mIndex(index)
            , mUniforms(uniforms)
        {
        }

        void updateSlave(osg::View& view, osg::View::Slave& slave) override
        {
            const osg::Camera& master = *view.getCamera();
            const osg::Matrixd& projection = master.getProjectionMatrix();

            double left, right, bottom, top, nearDistance, farDistance;
            if (!projection.getFrustum(left, right, bottom, top, nearDistance, farDistance))
                return;

            const osg::Matrixd range = CSVRender::replaceDepthRange(
                projection, CSVRender::splitDepth(nearDistance, farDistance, Constants::CellSizeInUnits)[mIndex]);

            slave._camera->setProjectionMatrix(range);
            slave._camera->setViewMatrix(master.getViewMatrix());

            // The shaders do not use the projection of OpenGL.
            mUniforms->setProjectionMatrix(range);
        }

    private:
        std::size_t mIndex;
        osg::ref_ptr<SceneUtil::PerViewUniformStateUpdater> mUniforms;
    };

    class KeepOnTop : public SceneUtil::NodeCallback<KeepOnTop, osg::Node*, osgUtil::CullVisitor*>
    {
    public:
        KeepOnTop()
            : mStateSet(new osg::StateSet)
        {
            // For shaders, which use the uniform "projectionMatrix" of the near range: keeps what is behind its far
            // plane.
            mStateSet->setMode(GL_DEPTH_CLAMP, osg::StateAttribute::ON);
        }

        void operator()(osg::Node* node, osgUtil::CullVisitor* visitor)
        {
            const std::string& camera = visitor->getCurrentCamera()->getName();

            if (camera == sFarCamera)
                return;

            if (camera != sNearCamera)
            {
                traverse(node, visitor);
                return;
            }

            // The culling mode only takes effect with the next projection matrix.
            const osg::CullSettings settings(*visitor);
            visitor->setCullingMode(visitor->getCullingMode() & ~sPlaneCulling);
            visitor->pushStateSet(mStateSet);

            // For everything else, the main camera has both ranges. The clamp is not enough here: the driver may still
            // drop display lists behind the far plane.
            const osg::Camera& master = *visitor->getCurrentCamera()->getView()->getCamera();
            visitor->pushProjectionMatrix(new osg::RefMatrix(master.getProjectionMatrix()));

            traverse(node, visitor);

            visitor->popProjectionMatrix();
            visitor->popStateSet();
            visitor->setCullSettings(settings);
        }

    private:
        osg::ref_ptr<osg::StateSet> mStateSet;
    };
}

std::array<CSVRender::DepthRange, 2> CSVRender::splitDepth(double nearDistance, double farDistance, double boundary)
{
    return { DepthRange{ boundary * 0.9975, farDistance }, DepthRange{ nearDistance, boundary } };
}

osg::Matrixd CSVRender::replaceDepthRange(const osg::Matrixd& perspective, const DepthRange& range)
{
    osg::Matrixd result = perspective;
    result(2, 2) = -(range.mFar + range.mNear) / (range.mFar - range.mNear);
    result(3, 2) = -2.0 * range.mFar * range.mNear / (range.mFar - range.mNear);
    return result;
}

void CSVRender::keepOnTop(osg::Node& node)
{
    node.addCullCallback(new KeepOnTop);

    // The near range must not cull the node, or a parent of it, before the callback runs.
    node.setCullingActive(false);
}

CSVRender::DepthSplit::DepthSplit(osgViewer::View& view, osg::Group& scene, Resource::SceneManager& sceneManager)
    : mView(view)
    , mCullMask(view.getCamera()->getCullMask())
{
    osg::Camera& master = *view.getCamera();

    for (std::size_t i = 0; i < mCameras.size(); ++i)
    {
        const bool isFar = i == 0;

        osg::ref_ptr<osg::Camera> camera = new osg::Camera;
        camera->setName(isFar ? sFarCamera : sNearCamera);
        camera->setGraphicsContext(master.getGraphicsContext());
        camera->setViewport(master.getViewport()); // shared, so it follows a change of size
        camera->setRenderOrder(master.getRenderOrder(), master.getRenderOrderNum() + 1 + static_cast<int>(i));
        camera->setClearMask(isFar ? 0 : GL_DEPTH_BUFFER_BIT);
        camera->setAllowEventFocus(false);

        // addSlave copies the cull settings of the main camera, except those set here.
        camera->setComputeNearFarMode(osg::CullSettings::DO_NOT_COMPUTE_NEAR_FAR);
        camera->setCullingMode(master.getCullingMode() | sPlaneCulling); // most objects are in one range only

        const osg::ref_ptr<SceneUtil::PerViewUniformStateUpdater> uniforms
            = new SceneUtil::PerViewUniformStateUpdater(&sceneManager);
        camera->addCullCallback(uniforms);

        // A slave with its own scene data would run the update callbacks of the scene once more in every frame.
        view.addSlave(camera, true);
        camera->setStats(nullptr); // the statistics overlay would keep raw pointers to them after the slave is gone
        view.getSlave(view.findSlaveIndexForCamera(camera))._updateSlaveCallback = new UpdateRange(i, uniforms);

        // The scene has to be a direct child, as in the main camera: the graphics context releases the OpenGL objects
        // of the children that a removed camera does not share with another one.
        camera->removeChildren(0, camera->getNumChildren());
        camera->addChild(&scene);

        mCameras[i] = camera;
    }

    setCullMask(mCullMask);

    // Unlike a node mask, this neither stops the clearing nor the update and intersection visitors.
    master.setCullMask(0);
}

CSVRender::DepthSplit::~DepthSplit()
{
    for (const osg::ref_ptr<osg::Camera>& camera : mCameras)
    {
        mView.removeSlave(mView.findSlaveIndexForCamera(camera));
        camera->setGraphicsContext(nullptr);
    }

    mView.getCamera()->setCullMask(mCullMask);
}

void CSVRender::DepthSplit::setCullMask(unsigned int mask)
{
    mCullMask = mask;
    mCameras[0]->setCullMask(mask);
    mCameras[1]->setCullMask(mask & ~Mask_Sky);
}
