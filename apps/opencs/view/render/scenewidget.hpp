#ifndef OPENCS_VIEW_SCENEWIDGET_H
#define OPENCS_VIEW_SCENEWIDGET_H

#include <memory>
#include <string>

#include <QColor>
#include <QObject>
#include <QTimer>
#include <QWidget>

#include <osg/PositionAttitudeTransform>
#include <osg/Vec4f>
#include <osg/ref_ptr>

#include <osgViewer/CompositeViewer>

class QMouseEvent;
class QWheelEvent;
class QResizeEvent;
class QShowEvent;

class osgQOpenGLWidget;
class CompositeOsgRenderer;

namespace Resource
{
    class ResourceSystem;
}

namespace osg
{
    class Group;
    class Camera;
    class Geometry;
    class Light;
}

namespace osg
{
    class View;
}

namespace osgViewer
{
    class StatsHandler;
}

namespace CSVWidget
{
    class SceneToolMode;
    class SceneToolbar;
}

namespace CSMPrefs
{
    class Setting;
}

namespace SceneUtil
{
    class PerViewUniformStateUpdater;
    class SharedUniformStateUpdater;
    class StateUpdater;
}

namespace WeatherCalc
{
    struct Fog;
}

namespace CSVRender
{
    class CameraController;
    class DepthSplit;
    class FreeCameraController;
    class OrbitCameraController;

    class RenderWidget : public QWidget
    {
        Q_OBJECT

    public:
        RenderWidget(std::shared_ptr<Resource::ResourceSystem> resourceSystem, QWidget* parent = nullptr,
            Qt::WindowFlags f = Qt::WindowFlags());
        virtual ~RenderWidget();

        /// Initiates a request to redraw the view
        void flagAsModified();

        void setVisibilityMask(unsigned int mask);

        osg::Camera* getCamera();

        /// Light, fog and background as in the game. The fog stays as given until resetGameLighting is called.
        void applyGameLighting(const osg::Vec4f& ambient, const osg::Vec4f& sun, const osg::Vec4f& sunPosition,
            const WeatherCalc::Fog& fog);

    protected:
        osgQOpenGLWidget* mWidget;
        CompositeOsgRenderer* mRenderer;
        osg::ref_ptr<osgViewer::View> mView;
        osg::ref_ptr<osg::Group> mRootNode;
        osg::ref_ptr<osg::Light> mSunLight;

        std::shared_ptr<Resource::ResourceSystem> mResourceSystem;

        osg::ref_ptr<SceneUtil::StateUpdater> mStateUpdater;
        osg::ref_ptr<SceneUtil::SharedUniformStateUpdater> mSharedUniformStateUpdater;
        osg::ref_ptr<SceneUtil::PerViewUniformStateUpdater> mPerViewUniformStateUpdater;

        void updateCameraParameters(double overrideAspect = -1.0);

        /// Undoes the part of applyGameLighting that the other lighting modes do not set themselves.
        void resetGameLighting();

        /// True from the first applyGameLighting to resetGameLighting, that is while the view is in the Game mode.
        bool isGameLighting() const { return mGameLighting; }

    private:
        /// Two depth ranges in the Game mode, except with an orthographic camera.
        void updateDepthSplit();

        /// The statistics overlay keeps the cameras it finds when it is first shown, and unowned pointers to their
        /// statistics. A new one is needed whenever the cameras change. It starts hidden.
        void resetStatsHandler();

        bool mGameLighting = false;
        std::unique_ptr<DepthSplit> mDepthSplit;
        osg::ref_ptr<osgViewer::StatsHandler> mStatsHandler;

    protected slots:

        void toggleRenderStats();
    };

    /// Extension of RenderWidget to support lighting mode selection & toolbar
    class SceneWidget : public RenderWidget
    {
        Q_OBJECT
    public:
        SceneWidget(std::shared_ptr<Resource::ResourceSystem> resourceSystem, QWidget* parent = nullptr,
            Qt::WindowFlags f = Qt::WindowFlags(), bool retrieveInput = true);
        virtual ~SceneWidget();

        virtual CSVWidget::SceneToolMode* makeLightingSelector(CSVWidget::SceneToolbar* parent);
        ///< \attention The created tool is not added to the toolbar (via addTool). Doing that
        /// is the responsibility of the calling function.

        void setDefaultAmbient(const osg::Vec4f& colour);
        ///< \note The actual ambient colour may differ based on lighting settings.

        void setExterior(bool isExterior);

        void setSelectionMarkerRoot(osg::ref_ptr<osg::PositionAttitudeTransform> selectionMarker)
        {
            mSelectionMarkerNode = selectionMarker;
        }

    protected:
        enum LightingMode
        {
            Bright,
            Night,
            Day
        };

        LightingMode mLightingMode = LightingMode::Day;

        /// Child to show in the day/night switch nodes of the models while in the Game mode
        int mGameDayNightIndex = 0;

        void setLighting(LightingMode mode);

        /// Sets the child to show in the day/night switch nodes of the whole scene.
        void setDayNightIndex(int index);

        void detachGradientCamera();

        void mouseMoveEvent(QMouseEvent* event) override;
        void wheelEvent(QWheelEvent* event) override;
        void resizeEvent(QResizeEvent* event) override;
        void showEvent(QShowEvent* event) override;

        osg::ref_ptr<osg::Geometry> createGradientRectangle(QColor& bgColour, QColor& gradientColour);
        osg::ref_ptr<osg::Camera> createGradientCamera(QColor& bgColour, QColor& gradientColour);
        void updateGradientCamera(QColor& bgColour, QColor& gradientColour);

        std::shared_ptr<Resource::ResourceSystem> mResourceSystem;

        osg::ref_ptr<osg::PositionAttitudeTransform> mSelectionMarkerNode;
        osg::ref_ptr<osg::Camera> mGradientCamera;
        osg::Vec4f mDefaultAmbient;
        bool mHasDefaultAmbient;
        bool mIsExterior;

        QPointF mPrevMouse;

        /// Tells update that camera isn't set
        bool mCamPositionSet;

        FreeCameraController* mFreeCamControl;
        OrbitCameraController* mOrbitCamControl;
        CameraController* mCurrentCamControl;

    public slots:
        void update(double dt);

    protected slots:

        virtual void settingChanged(const CSMPrefs::Setting* setting);

        void selectNavigationMode(const std::string& mode);

        virtual void selectLightingMode(const std::string& mode);

    signals:

        void focusToolbarRequest();
    };
}

#endif
