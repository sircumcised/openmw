#ifndef OPENCS_VIEW_GAMESKY_H
#define OPENCS_VIEW_GAMESKY_H

#include <string>

#include <osg/Matrixd>
#include <osg/Vec3f>
#include <osg/ref_ptr>

namespace osg
{
    class Group;
    class Material;
    class PositionAttitudeTransform;
    class TexMat;
    class Uniform;
}

namespace CSMWorld
{
    struct GameSettings;
}

namespace Resource
{
    class SceneManager;
}

namespace WeatherCalc
{
    struct State;
}

namespace CSVRender
{
    enum class SkyMesh
    {
        Atmosphere,
        Stars,
        Clouds
    };

    /// Replaces every geometry below \a group with a copy that has the vertex alpha the sky shader needs. The
    /// geometries of a model instance belong to the cached template, which other views use too.
    void prepareSkyMesh(osg::Group& group, SkyMesh mesh);

    /// Projection for the sky of a camera with the given projection: same angles, but its own near and far plane.
    /// An orthographic camera gets a perspective, because the sky is a dome of limited size around the eye.
    osg::Matrixd getSkyProjection(const osg::Matrixd& projection);

    /// Sky of the "Game" lighting mode: atmosphere, stars, sun disc and clouds, as in MWRender::SkyManager.
    /// Everything is below one node with the mask Mask_Sky. Only the cull and update visitors enter that node, so
    /// picking and scene bounds never see the sky.
    ///
    /// Changes the state sets in place, which is safe because the viewer of the 3D views is single threaded.
    class GameSky
    {
    public:
        /// A part of the sky with a missing or broken file is logged and left out.
        GameSky(osg::Group* parent, Resource::SceneManager& sceneManager, const CSMWorld::GameSettings& settings);

        GameSky(const GameSky&) = delete;
        GameSky& operator=(const GameSky&) = delete;

        /// Detaches the sky from its parent. Does not use the scene manager.
        ~GameSky();

        void setState(const WeatherCalc::State& state);

        /// Turns the clouds, see WeatherCalc::stormDirection. Cheap enough for every frame.
        void setStormDirection(const osg::Vec3f& direction);

        /// Moves the clouds.
        /// \return Has the picture changed?
        bool update(float dt);

    private:
        void createAtmosphere(const std::string& model);
        void createStars(const std::string& model);
        void createSun();
        void createClouds(const std::string& model);

        void setCloudTexture(const std::string& texture);

        Resource::SceneManager& mSceneManager;
        osg::ref_ptr<osg::Group> mRootNode;

        // The pointers of a part that could not be created are empty.
        osg::ref_ptr<osg::Material> mAtmosphereMaterial;

        osg::ref_ptr<osg::Group> mStars;
        osg::ref_ptr<osg::Uniform> mStarsOpacity;

        osg::ref_ptr<osg::PositionAttitudeTransform> mSun;
        osg::ref_ptr<osg::Material> mSunMaterial;

        osg::ref_ptr<osg::PositionAttitudeTransform> mClouds; // hidden without a texture
        osg::ref_ptr<osg::Material> mCloudMaterial;
        osg::ref_ptr<osg::TexMat> mCloudTexMat;
        std::string mCloudTexture;
        osg::Vec3f mStormDirection;
        float mCloudSpeed = 0.f;
        float mCloudOffset = 0.f;
    };
}

#endif
