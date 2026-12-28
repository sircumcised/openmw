#ifndef OPENCS_VIEW_DEPTHSPLIT_H
#define OPENCS_VIEW_DEPTHSPLIT_H

#include <array>

#include <osg/Camera>
#include <osg/Matrixd>
#include <osg/ref_ptr>

namespace osg
{
    class Group;
    class Node;
}

namespace osgViewer
{
    class View;
}

namespace Resource
{
    class SceneManager;
}

namespace CSVRender
{
    struct DepthRange
    {
        double mNear;
        double mFar;
    };

    /// \return The far range, then the near range. The far range starts 0.25% before \a boundary, which is 20 units at
    /// 8192. Rounding moves the end of the near range by up to 4 units there, or 12 on very long edges, so no gap
    /// remains. A wider overlap would show, because it blends transparent surfaces twice.
    std::array<DepthRange, 2> splitDepth(double nearDistance, double farDistance, double boundary);

    /// Same angles as \a perspective, but another near and far plane.
    osg::Matrixd replaceDepthRange(const osg::Matrixd& perspective, const DepthRange& range);

    /// For a node that is drawn without depth test. While a DepthSplit exists, only the near range draws the node, at
    /// any distance. The near range would otherwise cover the part of it in the far range.
    void keepOnTop(osg::Node& node);

    /// Draws a scene in two depth ranges, first the far one and then the near one, because a single depth buffer is too
    /// coarse for distant terrain.
    ///
    /// The main camera of the view keeps its projection, view matrix and viewport, which picking uses, and its
    /// children. It only clears the picture, and two slave cameras follow it. It must have a perspective projection.
    ///
    /// The uniform "projectionMatrix" comes from the slaves: \a scene must not set it itself.
    class DepthSplit
    {
    public:
        DepthSplit(osgViewer::View& view, osg::Group& scene, Resource::SceneManager& sceneManager);

        DepthSplit(const DepthSplit&) = delete;
        DepthSplit& operator=(const DepthSplit&) = delete;

        /// Removes the slaves. The main camera draws the scene again, with the last cull mask.
        ~DepthSplit();

        /// Replaces setCullMask of the main camera. The sky is only drawn in the far range.
        void setCullMask(unsigned int mask);

    private:
        osgViewer::View& mView;
        std::array<osg::ref_ptr<osg::Camera>, 2> mCameras; // as in splitDepth
        unsigned int mCullMask;
    };
}

#endif
