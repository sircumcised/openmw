#include "gamesky.hpp"

#include <cmath>
#include <exception>
#include <stdexcept>
#include <string_view>

#include <osg/Array>
#include <osg/BlendFunc>
#include <osg/BoundingSphere>
#include <osg/CopyOp>
#include <osg/CullSettings>
#include <osg/Depth>
#include <osg/GL>
#include <osg/Geometry>
#include <osg/Group>
#include <osg/Image>
#include <osg/Material>
#include <osg/Matrix>
#include <osg/Matrixf>
#include <osg/Node>
#include <osg/NodeVisitor>
#include <osg/PositionAttitudeTransform>
#include <osg/PrimitiveSet>
#include <osg/Program>
#include <osg/Quat>
#include <osg/StateAttribute>
#include <osg/StateSet>
#include <osg/TexMat>
#include <osg/Texture2D>
#include <osg/Transform>
#include <osg/Uniform>
#include <osg/ValueObject>
#include <osg/Vec2f>
#include <osg/Vec3d>
#include <osg/Vec3f>
#include <osg/Vec4f>

#include <osgUtil/CullVisitor>

#include <apps/opencs/model/world/gamesettings.hpp>

#include <components/debug/debuglog.hpp>
#include <components/misc/osguservalues.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/sceneutil/depth.hpp>
#include <components/shader/shadermanager.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/pathutil.hpp>
#include <components/weather/weathercalc.hpp>

#include "mask.hpp"

namespace
{
    // Values of files/shaders/lib/sky/passes.glsl
    enum class Pass
    {
        Atmosphere = 0,
        Stars = 1,
        Clouds = 2,
        Sun = 4
    };

    constexpr int sSkyRenderBin = -1; // before the world, as RenderBin_Sky in the game

    // The state inside the models must not win over the state of the sky.
    constexpr osg::StateAttribute::OverrideValue sOverride = osg::StateAttribute::ON | osg::StateAttribute::OVERRIDE;

    /// Keeps the sky centred on the eye and away from the clipping and culling of the camera.
    class SkyNode : public osg::Transform
    {
    public:
        SkyNode()
        {
            // Culling works in node-local space, where the position of this node is not known.
            setCullingActive(false);
        }

        bool computeLocalToWorldMatrix(osg::Matrix& matrix, osg::NodeVisitor*) const override
        {
            matrix.setTrans(osg::Vec3d());
            return false;
        }

        osg::BoundingSphere computeBound() const override { return osg::BoundingSphere(); }

        void traverse(osg::NodeVisitor& visitor) override
        {
            if (visitor.getVisitorType() == osg::NodeVisitor::UPDATE_VISITOR)
                osg::Transform::traverse(visitor);
            else if (visitor.getVisitorType() == osg::NodeVisitor::CULL_VISITOR)
                cull(static_cast<osgUtil::CullVisitor&>(visitor));
        }

    private:
        void cull(osgUtil::CullVisitor& visitor)
        {
            const osg::Matrixd projection = CSVRender::getSkyProjection(*visitor.getProjectionMatrix());

            // The shader does not use the projection of OpenGL.
            osg::ref_ptr<osg::StateSet> stateSet = new osg::StateSet;
            stateSet->addUniform(new osg::Uniform("projectionMatrix", osg::Matrixf(projection)));

            const osg::CullSettings settings(visitor);
            visitor.setCullingMode(osg::CullSettings::NO_CULLING);
            visitor.pushStateSet(stateSet);
            visitor.pushProjectionMatrix(new osg::RefMatrix(projection));

            osg::Transform::traverse(visitor);

            visitor.popProjectionMatrix();
            visitor.popStateSet();
            visitor.setCullSettings(settings);
        }
    };

    // As MWRender::createUnlitMaterial
    osg::ref_ptr<osg::Material> createUnlitMaterial(osg::Material::ColorMode colorMode)
    {
        osg::ref_ptr<osg::Material> material = new osg::Material;
        material->setDiffuse(osg::Material::FRONT_AND_BACK, osg::Vec4f(0.f, 0.f, 0.f, 1.f));
        material->setAmbient(osg::Material::FRONT_AND_BACK, osg::Vec4f(0.f, 0.f, 0.f, 1.f));
        material->setEmission(osg::Material::FRONT_AND_BACK, osg::Vec4f(1.f, 1.f, 1.f, 1.f));
        material->setSpecular(osg::Material::FRONT_AND_BACK, osg::Vec4f(0.f, 0.f, 0.f, 0.f));
        material->setColorMode(colorMode);
        return material;
    }

    osg::ref_ptr<osg::Uniform> createPassUniform(Pass pass)
    {
        return new osg::Uniform("pass", static_cast<int>(pass));
    }

    osg::ref_ptr<osg::Geometry> createQuad()
    {
        osg::ref_ptr<osg::Vec3Array> vertices = new osg::Vec3Array;
        vertices->push_back(osg::Vec3f(-0.5f, -0.5f, 0.f));
        vertices->push_back(osg::Vec3f(-0.5f, 0.5f, 0.f));
        vertices->push_back(osg::Vec3f(0.5f, 0.5f, 0.f));
        vertices->push_back(osg::Vec3f(0.5f, -0.5f, 0.f));

        osg::ref_ptr<osg::Vec2Array> texCoords = new osg::Vec2Array;
        texCoords->push_back(osg::Vec2f(0.f, 0.f));
        texCoords->push_back(osg::Vec2f(0.f, 1.f));
        texCoords->push_back(osg::Vec2f(1.f, 1.f));
        texCoords->push_back(osg::Vec2f(1.f, 0.f));

        osg::ref_ptr<osg::Vec4Array> colours = new osg::Vec4Array;
        colours->push_back(osg::Vec4f(1.f, 1.f, 1.f, 1.f));

        osg::ref_ptr<osg::Geometry> geometry = new osg::Geometry;
        geometry->setVertexArray(vertices);
        geometry->setTexCoordArray(0, texCoords, osg::Array::BIND_PER_VERTEX);
        geometry->setColorArray(colours, osg::Array::BIND_OVERALL);
        geometry->addPrimitiveSet(new osg::DrawArrays(osg::PrimitiveSet::QUADS, 0, 4));
        return geometry;
    }

    void requireFile(const Resource::SceneManager& sceneManager, const VFS::Path::Normalized& path)
    {
        if (!sceneManager.getVFS()->exists(path))
            throw std::runtime_error("the file does not exist");
    }

    osg::ref_ptr<osg::Group> loadMesh(
        Resource::SceneManager& sceneManager, const std::string& model, CSVRender::SkyMesh mesh)
    {
        const VFS::Path::Normalized path(model);
        requireFile(sceneManager, path);

        const osg::ref_ptr<osg::Node> instance = sceneManager.getInstance(path);

        bool isErrorMarker = false;
        if (instance->getUserValue(Misc::OsgUserValues::sErrorMarker, isErrorMarker) && isErrorMarker)
            throw std::runtime_error("the file could not be loaded");

        osg::ref_ptr<osg::Group> group = new osg::Group;
        group->addChild(instance);
        CSVRender::prepareSkyMesh(*group, mesh);
        return group;
    }

    osg::ref_ptr<osg::Texture2D> loadTexture(
        Resource::SceneManager& sceneManager, const VFS::Path::Normalized& path, osg::Texture::WrapMode wrap)
    {
        requireFile(sceneManager, path);

        Resource::ImageManager& imageManager = *sceneManager.getImageManager();
        const osg::ref_ptr<osg::Image> image = imageManager.getImage(path);
        if (image.get() == imageManager.getWarningImage())
            throw std::runtime_error("the file could not be loaded");

        osg::ref_ptr<osg::Texture2D> texture = new osg::Texture2D(image);
        texture->setWrap(osg::Texture::WRAP_S, wrap);
        texture->setWrap(osg::Texture::WRAP_T, wrap);
        return texture;
    }

    template <class Function>
    void tryPart(std::string_view path, Function&& create)
    {
        try
        {
            create();
        }
        catch (const std::exception& e)
        {
            Log(Debug::Warning) << "Sky of the game view: skipping '" << path << "': " << e.what();
        }
    }

    void setVisible(osg::Node& node, bool visible)
    {
        node.setNodeMask(visible ? ~0u : 0u);
    }

    // As MWRender::ModVertexAlphaVisitor. The vertex numbers are those of the original meshes.
    void setVertexAlpha(osg::Geometry& geometry, CSVRender::SkyMesh mesh)
    {
        if (geometry.getVertexArray() == nullptr)
            return;

        const osg::Vec4Array* original = dynamic_cast<const osg::Vec4Array*>(geometry.getColorArray());
        osg::ref_ptr<osg::Vec4Array> colours = new osg::Vec4Array(geometry.getVertexArray()->getNumElements());

        for (unsigned int i = 0; i < colours->size(); ++i)
        {
            float alpha = 1.f;

            switch (mesh)
            {
                case CSVRender::SkyMesh::Atmosphere:
                    // A cylinder: every second vertex belongs to the bottom row.
                    alpha = i % 2 ? 0.f : 1.f;
                    break;
                case CSVRender::SkyMesh::Stars:
                    if (original != nullptr && i < original->size())
                        alpha = (*original)[i].x() == 1.f ? 1.f : 0.f;
                    break;
                case CSVRender::SkyMesh::Clouds:
                    if (i >= 49 && i <= 64)
                        alpha = 0.f; // bottom row
                    else if (i >= 33 && i <= 48)
                        alpha = 0.25098f; // second row
                    break;
            }

            (*colours)[i] = osg::Vec4f(0.f, 0.f, 0.f, alpha);
        }

        geometry.setColorArray(colours, osg::Array::BIND_PER_VERTEX);
    }
}

void CSVRender::prepareSkyMesh(osg::Group& group, SkyMesh mesh)
{
    for (unsigned int i = 0; i < group.getNumChildren(); ++i)
    {
        osg::Node* child = group.getChild(i);

        if (const osg::Geometry* geometry = child->asGeometry())
        {
            // Also copies the arrays, so that nothing is added to the buffer objects of the template.
            const osg::ref_ptr<osg::Geometry> copy
                = osg::clone(geometry, osg::CopyOp::DEEP_COPY_ARRAYS | osg::CopyOp::DEEP_COPY_PRIMITIVES);
            setVertexAlpha(*copy, mesh);
            group.setChild(i, copy);
        }
        else if (osg::Group* childGroup = child->asGroup())
            prepareSkyMesh(*childGroup, mesh);
    }
}

osg::Matrixd CSVRender::getSkyProjection(const osg::Matrixd& projection)
{
    constexpr double nearDistance = 1.0;
    constexpr double farDistance = 1000000.0;

    if (projection(3, 3) != 0.0) // orthographic
    {
        constexpr double fieldOfView = 90.0; // default of the "camera-fov" preference
        return osg::Matrixd::perspective(fieldOfView, projection(1, 1) / projection(0, 0), nearDistance, farDistance);
    }

    osg::Matrixd result = projection;
    result(2, 2) = -(farDistance + nearDistance) / (farDistance - nearDistance);
    result(3, 2) = -2.0 * farDistance * nearDistance / (farDistance - nearDistance);
    return result;
}

CSVRender::GameSky::GameSky(
    osg::Group* parent, Resource::SceneManager& sceneManager, const CSMWorld::GameSettings& settings)
    : mSceneManager(sceneManager)
    , mRootNode(new SkyNode)
    , mStormDirection(WeatherCalc::sDefaultStormDirection)
{
    mRootNode->setName("Game Sky");
    mRootNode->setNodeMask(Mask_Sky);
    parent->addChild(mRootNode);

    osg::StateSet* stateSet = mRootNode->getOrCreateStateSet();
    stateSet->setRenderBinDetails(sSkyRenderBin, "RenderBin");
    stateSet->setAttributeAndModes(
        new osg::BlendFunc(osg::BlendFunc::SRC_ALPHA, osg::BlendFunc::ONE_MINUS_SRC_ALPHA), osg::StateAttribute::ON);
    stateSet->setMode(GL_FOG, osg::StateAttribute::OFF);
    stateSet->addUniform(new osg::Uniform("diffuseMap", 0));

    osg::ref_ptr<osg::Depth> depth = new SceneUtil::AutoDepth;
    depth->setWriteMask(false);
    stateSet->setAttributeAndModes(depth, sOverride);

    // Nothing can be drawn without the shader.
    tryPart("sky shader", [&] {
        stateSet->setAttributeAndModes(mSceneManager.getShaderManager().getProgram("sky"), sOverride);

        const std::string& stars = mSceneManager.getVFS()->exists(VFS::Path::Normalized(settings.mSkyNight02))
            ? settings.mSkyNight02
            : settings.mSkyNight01;

        // In drawing order
        tryPart(settings.mSkyAtmosphere, [&] { createAtmosphere(settings.mSkyAtmosphere); });
        tryPart(stars, [&] { createStars(stars); });
        createSun();
        tryPart(settings.mSkyClouds, [&] { createClouds(settings.mSkyClouds); });
    });
}

CSVRender::GameSky::~GameSky()
{
    // The non-const getParents returns a copy, so removeChild does not change the list of the loop.
    for (osg::Group* parent : mRootNode->getParents())
        parent->removeChild(mRootNode);
}

void CSVRender::GameSky::createAtmosphere(const std::string& model)
{
    const osg::ref_ptr<osg::Group> node = loadMesh(mSceneManager, model, SkyMesh::Atmosphere);

    mAtmosphereMaterial = createUnlitMaterial(osg::Material::DIFFUSE);

    osg::StateSet* stateSet = node->getOrCreateStateSet();
    stateSet->setAttributeAndModes(mAtmosphereMaterial, sOverride);
    stateSet->addUniform(createPassUniform(Pass::Atmosphere));

    mRootNode->addChild(node);
}

void CSVRender::GameSky::createStars(const std::string& model)
{
    mStars = loadMesh(mSceneManager, model, SkyMesh::Stars);
    mStarsOpacity = new osg::Uniform("opacity", 0.f);

    osg::StateSet* stateSet = mStars->getOrCreateStateSet();
    stateSet->setAttributeAndModes(createUnlitMaterial(osg::Material::DIFFUSE), sOverride);
    stateSet->addUniform(createPassUniform(Pass::Stars));
    stateSet->addUniform(mStarsOpacity);

    setVisible(*mStars, false);
    mRootNode->addChild(mStars);
}

void CSVRender::GameSky::createSun()
{
    const VFS::Path::Normalized path("textures/tx_sun_05.dds");

    tryPart(path.view(), [&] {
        const osg::ref_ptr<osg::Texture2D> texture = loadTexture(mSceneManager, path, osg::Texture::CLAMP_TO_EDGE);

        mSunMaterial = createUnlitMaterial(osg::Material::OFF);

        mSun = new osg::PositionAttitudeTransform;
        mSun->setScale(osg::Vec3d(450.0, 450.0, 450.0));
        mSun->addChild(createQuad());

        osg::StateSet* stateSet = mSun->getOrCreateStateSet();
        stateSet->setTextureAttributeAndModes(0, texture, osg::StateAttribute::ON);
        stateSet->setAttributeAndModes(mSunMaterial, osg::StateAttribute::ON);
        stateSet->addUniform(createPassUniform(Pass::Sun));

        mRootNode->addChild(mSun);
    });
}

void CSVRender::GameSky::createClouds(const std::string& model)
{
    const osg::ref_ptr<osg::Group> mesh = loadMesh(mSceneManager, model, SkyMesh::Clouds);

    // SkyManager::create attaches the same mesh twice: through getInstance with a parent, then with addChild. The game
    // blends the clouds twice, which makes them denser than their texture.
    mClouds = new osg::PositionAttitudeTransform;
    mClouds->addChild(mesh);
    mClouds->addChild(mesh);

    mCloudMaterial = createUnlitMaterial(osg::Material::DIFFUSE);
    mCloudTexMat = new osg::TexMat;

    osg::StateSet* stateSet = mClouds->getOrCreateStateSet();
    stateSet->setAttributeAndModes(mCloudMaterial, sOverride);
    stateSet->setTextureAttributeAndModes(0, mCloudTexMat, sOverride);
    stateSet->addUniform(createPassUniform(Pass::Clouds));
    stateSet->addUniform(new osg::Uniform("opacity", 1.f));

    setVisible(*mClouds, false);
    mRootNode->addChild(mClouds);
}

void CSVRender::GameSky::setCloudTexture(const std::string& texture)
{
    if (mClouds == nullptr || mCloudTexture == texture)
        return;

    mCloudTexture = texture;
    setVisible(*mClouds, false);

    tryPart(texture, [&] {
        const VFS::Path::Normalized path
            = Misc::ResourceHelpers::correctTexturePath(VFS::Path::toNormalized(texture), *mSceneManager.getVFS());

        mClouds->getStateSet()->setTextureAttribute(
            0, loadTexture(mSceneManager, path, osg::Texture::REPEAT), sOverride);
        setVisible(*mClouds, true);
    });
}

void CSVRender::GameSky::setState(const WeatherCalc::State& state)
{
    if (mAtmosphereMaterial != nullptr)
        mAtmosphereMaterial->setEmission(osg::Material::FRONT_AND_BACK, state.mSkyColor);

    if (mStars != nullptr)
    {
        setVisible(*mStars, state.mNight);
        mStarsOpacity->set(state.mNightFade * state.mGlareView);
    }

    if (mSun != nullptr)
    {
        setVisible(*mSun, state.mSunVisible);

        osg::Vec3f direction = WeatherCalc::sunDiscPosition(state.mSunDirection);
        direction.normalize();
        osg::Quat attitude;
        attitude.makeRotate(osg::Vec3f(0.f, 0.f, 1.f), direction);
        mSun->setPosition(direction * 1000.f);
        mSun->setAttitude(attitude);

        const osg::Vec4f& colour = state.mSunDiscColor;
        mSunMaterial->setDiffuse(
            osg::Material::FRONT_AND_BACK, osg::Vec4f(0.f, 0.f, 0.f, colour.a() * state.mGlareView));
        mSunMaterial->setEmission(osg::Material::FRONT_AND_BACK, osg::Vec4f(colour.r(), colour.g(), colour.b(), 1.f));
    }

    if (mClouds != nullptr)
    {
        setCloudTexture(state.mCloudTexture);
        mCloudMaterial->setEmission(
            osg::Material::FRONT_AND_BACK, state.mFogColor + osg::Vec4f(0.13f, 0.13f, 0.13f, 0.f));
        mCloudSpeed = state.mCloudSpeed;
    }
}

void CSVRender::GameSky::setStormDirection(const osg::Vec3f& direction)
{
    if (mClouds == nullptr || mStormDirection == direction)
        return;

    mStormDirection = direction;

    osg::Quat attitude;
    attitude.makeRotate(WeatherCalc::sDefaultStormDirection, direction);
    mClouds->setAttitude(attitude);
}

bool CSVRender::GameSky::update(float dt)
{
    if (mClouds == nullptr || mClouds->getNodeMask() == 0 || mCloudSpeed == 0.f)
        return false;

    // As SkyManager::update, without the time scale of the game
    mCloudOffset = std::fmod(mCloudOffset + dt * mCloudSpeed / 400.f, 4.f);
    mCloudTexMat->setMatrix(osg::Matrix::translate(0.f, mCloudOffset, 0.f));
    return true;
}
