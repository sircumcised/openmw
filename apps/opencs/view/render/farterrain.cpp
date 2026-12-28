#include "farterrain.hpp"

#include <chrono>
#include <exception>
#include <string>
#include <utility>

#include <osg/Array>
#include <osg/BoundingSphere>
#include <osg/Camera>
#include <osg/Geometry>
#include <osg/Group>
#include <osg/Matrix>
#include <osg/Node>
#include <osg/NodeVisitor>
#include <osg/PrimitiveSet>
#include <osg/StateAttribute>
#include <osg/StateSet>
#include <osg/Texture2D>
#include <osg/Transform>
#include <osg/Vec2f>
#include <osg/Vec3f>

#include <apps/opencs/model/world/data.hpp>
#include <apps/opencs/model/world/idcollection.hpp>
#include <apps/opencs/model/world/land.hpp>
#include <apps/opencs/model/world/record.hpp>

#include <components/debug/debuglog.hpp>
#include <components/esm/refid.hpp>
#include <components/esm3/loadcell.hpp>
#include <components/fallback/fallback.hpp>
#include <components/misc/constants.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/sceneutil/positionattitudetransform.hpp>
#include <components/sceneutil/waterutil.hpp>
#include <components/terrain/chunkmanager.hpp>
#include <components/terrain/compositemaprenderer.hpp>
#include <components/terrain/texturemanager.hpp>
#include <components/vfs/pathutil.hpp>

#include "mask.hpp"
#include "terrainstorage.hpp"

namespace
{
    constexpr std::chrono::milliseconds sBuildTime{ 4 };

    // Unused chunks go with the next updateCache. The time is the number of the selection.
    constexpr double sExpiryDelay = 0.5;

    constexpr unsigned int sCompositeMapSize = 64;

    /// Only the cull visitor gets in. Bounds, picking and brushes do not see the content.
    class FarTerrainNode : public osg::Group
    {
    public:
        FarTerrainNode()
        {
            // There are no bounds to cull with. The children are culled one by one.
            setCullingActive(false);
        }

        osg::BoundingSphere computeBound() const override { return osg::BoundingSphere(); }

        void traverse(osg::NodeVisitor& visitor) override
        {
            if (visitor.getVisitorType() == osg::NodeVisitor::CULL_VISITOR)
                osg::Group::traverse(visitor);
        }
    };
}

CSVRender::FarTerrain::FarTerrain(osg::Group* parent, CSMWorld::Data& data)
    : mResourceSystem(data.getResourceSystem())
    , mData(data)
    , mStorage(std::make_unique<TerrainStorage>(data, false))
    , mCompositeMapRenderer(new Terrain::CompositeMapRenderer)
    , mRootNode(new FarTerrainNode)
{
    Resource::SceneManager* const sceneManager = mResourceSystem->getSceneManager();
    const ESM::RefId worldspace = ESM::Cell::sDefaultWorldspaceId;

    mTextureManager = std::make_unique<Terrain::TextureManager>(sceneManager, sExpiryDelay);

    mDetailedChunks = std::make_unique<Terrain::ChunkManager>(
        mStorage.get(), sceneManager, mTextureManager.get(), mCompositeMapRenderer.get(), worldspace, sExpiryDelay);
    mDetailedChunks->setCompositeMapLevel(2.f); // larger than a chunk: no composite map
    mDetailedChunks->setNodeMask(Mask_FarTerrain);

    mCompositeChunks = std::make_unique<Terrain::ChunkManager>(
        mStorage.get(), sceneManager, mTextureManager.get(), mCompositeMapRenderer.get(), worldspace, sExpiryDelay);
    mCompositeChunks->setCompositeMapLevel(1.f);
    mCompositeChunks->setCompositeMapSize(sCompositeMapSize);
    mCompositeChunks->setNodeMask(Mask_FarTerrain);

    createWaterStateSet();

    const CSMWorld::IdCollection<CSMWorld::Land>& lands = mData.getLand();
    for (int i = 0; i < lands.getSize(); ++i)
    {
        const CSMWorld::Record<CSMWorld::Land>& record = lands.getRecord(i);
        if (!record.isDeleted())
            mLand.emplace(record.get().mX, record.get().mY);
    }

    // Draws the composite maps, as in Terrain::World
    const osg::ref_ptr<osg::Camera> camera = new osg::Camera;
    camera->setRenderOrder(osg::Camera::PRE_RENDER, -1);
    camera->setProjectionMatrix(osg::Matrix::identity());
    camera->setViewMatrix(osg::Matrix::identity());
    camera->setReferenceFrame(osg::Transform::ABSOLUTE_RF);
    camera->setClearMask(0);
    camera->setNodeMask(Mask_FarTerrain);
    camera->addChild(mCompositeMapRenderer);

    mRootNode->setName("Far Terrain");
    mRootNode->setNodeMask(Mask_FarTerrain);
    mRootNode->addChild(camera);
    parent->addChild(mRootNode);

    mResourceSystem->addResourceManager(mTextureManager.get());
    mResourceSystem->addResourceManager(mDetailedChunks.get());
    mResourceSystem->addResourceManager(mCompositeChunks.get());
}

CSVRender::FarTerrain::~FarTerrain()
{
    mResourceSystem->removeResourceManager(mCompositeChunks.get());
    mResourceSystem->removeResourceManager(mDetailedChunks.get());
    mResourceSystem->removeResourceManager(mTextureManager.get());

    // The non-const getParents returns a copy, so removeChild does not change the list of the loop.
    for (osg::Group* parent : mRootNode->getParents())
        parent->removeChild(mRootNode);
}

void CSVRender::FarTerrain::createWaterStateSet()
{
    // The same water as CellWater
    constexpr float alpha = 0.5f;
    constexpr int renderBin = osg::StateSet::TRANSPARENT_BIN - 1;

    constexpr VFS::Path::NormalizedView prefix("textures/water");
    VFS::Path::Normalized texturePath(prefix);
    texturePath /= std::string(Fallback::Map::getString("Water_SurfaceTexture")) + "00.dds";

    const osg::ref_ptr<osg::Texture2D> texture = new osg::Texture2D;
    texture->setImage(mResourceSystem->getImageManager()->getImage(texturePath));
    texture->setWrap(osg::Texture::WRAP_S, osg::Texture::REPEAT);
    texture->setWrap(osg::Texture::WRAP_T, osg::Texture::REPEAT);

    mWaterStateSet = SceneUtil::createSimpleWaterStateSet(alpha, renderBin);
    mWaterStateSet->setTextureAttributeAndModes(0, texture, osg::StateAttribute::ON);
}

void CSVRender::FarTerrain::setView(CellPos camera, int distance, const std::set<CellPos>& loaded)
{
    if (camera == mCamera && distance == mDistance && loaded == mLoaded && mChangedLand.empty())
        return;

    const std::set<CellPos> previouslyLoaded = std::move(mLoaded);

    mCamera = camera;
    mDistance = distance;
    mLoaded = loaded;

    applyChangedLand();
    select();

    // The terrain of these cells has just been deleted: without a replacement in this frame there would be a hole.
    if (previouslyLoaded != mLoaded)
        for (std::size_t i = 0; i < mCells.size(); ++i)
            if (previouslyLoaded.contains(mCells[i].mPos))
                build(i);
}

void CSVRender::FarTerrain::landChanged(CellPos cell)
{
    for (const CellPos& affected : affectedCells(cell))
    {
        const auto found = mChunks.find(affected);
        if (found != mChunks.end())
            found->second.mOutdated = true;
    }

    mChangedLand.insert(cell);
    mNextCell = 0;
    clearChunkCaches();
}

void CSVRender::FarTerrain::landTexturesChanged()
{
    for (auto& [_, chunk] : mChunks)
        chunk.mOutdated = true;

    mNextCell = 0;
    clearChunkCaches();
}

bool CSVRender::FarTerrain::buildSome()
{
    const auto deadline = std::chrono::steady_clock::now() + sBuildTime;

    if (!mChangedLand.empty())
    {
        applyChangedLand();
        select();
    }

    // At least one chunk is built, so a slow selection cannot stop the progress.
    while (mNextCell < mCells.size())
        if (build(mNextCell++) && std::chrono::steady_clock::now() >= deadline)
            break;

    return mNextCell < mCells.size();
}

bool CSVRender::FarTerrain::isLand(CellPos cell) const
{
    const CSMWorld::IdCollection<CSMWorld::Land>& lands = mData.getLand();
    const int index
        = lands.searchId(ESM::RefId::stringRefId(CSMWorld::Land::createUniqueRecordId(cell.first, cell.second)));
    return index != -1 && !lands.getRecord(index).isDeleted();
}

void CSVRender::FarTerrain::applyChangedLand()
{
    for (const CellPos& cell : mChangedLand)
    {
        if (isLand(cell))
            mLand.insert(cell);
        else
            mLand.erase(cell);
    }

    mChangedLand.clear();
}

void CSVRender::FarTerrain::select()
{
    mCells = selectFarCells(mCamera, mDistance, mLoaded, [this](CellPos cell) { return mLand.contains(cell); });
    mLodFlags = getLodFlags(mCells);
    mNextCell = 0;
    ++mSelection;

    // A chunk with other flags stays visible until buildSome replaces it.
    for (const FarCell& cell : mCells)
    {
        if (!cell.mHasLand)
            continue;
        const auto found = mChunks.find(cell.mPos);
        if (found != mChunks.end())
            found->second.mSelection = mSelection;
    }

    std::erase_if(mChunks, [this](const auto& item) {
        if (item.second.mSelection == mSelection)
            return false;
        mRootNode->removeChild(item.second.mNode);
        return true;
    });

    rebuildWater();

    mDetailedChunks->updateCache(static_cast<double>(mSelection));
    mCompositeChunks->updateCache(static_cast<double>(mSelection));
}

bool CSVRender::FarTerrain::build(std::size_t index)
{
    const FarCell& cell = mCells[index];
    const unsigned int lodFlags = mLodFlags[index];

    if (!cell.mHasLand)
        return false;

    Chunk& chunk = mChunks[cell.mPos];

    if (chunk.mNode != nullptr && !chunk.mOutdated && chunk.mLodFlags == lodFlags)
        return false;

    const osg::Vec2f centre(static_cast<float>(cell.mPos.first) + 0.5f, static_cast<float>(cell.mPos.second) + 0.5f);

    if (chunk.mNode == nullptr)
    {
        constexpr float cellSize = static_cast<float>(Constants::CellSizeInUnits);
        chunk.mNode = new SceneUtil::PositionAttitudeTransform;
        chunk.mNode->setNodeMask(Mask_FarTerrain);
        chunk.mNode->setPosition(osg::Vec3f(centre.x() * cellSize, centre.y() * cellSize, 0.f));
        mRootNode->addChild(chunk.mNode);
    }

    chunk.mNode->removeChildren(0, chunk.mNode->getNumChildren());
    chunk.mLodFlags = lodFlags;
    chunk.mOutdated = false;
    chunk.mSelection = mSelection;

    try
    {
        Terrain::ChunkManager& manager = cell.mLod < 2 ? *mDetailedChunks : *mCompositeChunks;
        chunk.mNode->addChild(manager.getChunk(1.f, centre, cell.mLod, lodFlags, false, osg::Vec3f(), true));
    }
    catch (const std::exception& e)
    {
        // The cell stays empty until its flags or its data change.
        Log(Debug::Error) << "Failed to create the distant terrain of cell " << cell.mPos.first << ", "
                          << cell.mPos.second << ": " << e.what();
    }

    return true;
}

void CSVRender::FarTerrain::rebuildWater()
{
    if (mWater != nullptr)
    {
        mRootNode->removeChild(mWater);
        mWater = nullptr;
    }

    if (mCells.empty())
        return;

    constexpr float cellSize = static_cast<float>(Constants::CellSizeInUnits);
    constexpr float textureRepeatsPerCell = 6.f; // a whole number, so the texture continues in the next cell

    const osg::ref_ptr<osg::Vec3Array> vertices = new osg::Vec3Array;
    const osg::ref_ptr<osg::Vec2Array> texCoords = new osg::Vec2Array;
    vertices->reserve(mCells.size() * 4);
    texCoords->reserve(mCells.size() * 4);

    // The order and the direction of the texture are those of SceneUtil::createWaterGeometry.
    for (const FarCell& cell : mCells)
    {
        const float west = static_cast<float>(cell.mPos.first) * cellSize;
        const float south = static_cast<float>(cell.mPos.second) * cellSize;
        const float east = west + cellSize;
        const float north = south + cellSize;

        vertices->push_back(osg::Vec3f(west, north, 0.f));
        vertices->push_back(osg::Vec3f(west, south, 0.f));
        vertices->push_back(osg::Vec3f(east, south, 0.f));
        vertices->push_back(osg::Vec3f(east, north, 0.f));

        texCoords->push_back(osg::Vec2f(0.f, 0.f));
        texCoords->push_back(osg::Vec2f(0.f, textureRepeatsPerCell));
        texCoords->push_back(osg::Vec2f(textureRepeatsPerCell, textureRepeatsPerCell));
        texCoords->push_back(osg::Vec2f(textureRepeatsPerCell, 0.f));
    }

    const osg::ref_ptr<osg::Vec3Array> normal = new osg::Vec3Array;
    normal->push_back(osg::Vec3f(0.f, 0.f, 1.f));

    mWater = new osg::Geometry;
    mWater->setName("Far Water");
    mWater->setNodeMask(Mask_FarTerrain);
    mWater->setUseDisplayList(false);
    mWater->setUseVertexBufferObjects(true);
    mWater->setVertexArray(vertices);
    mWater->setTexCoordArray(0, texCoords, osg::Array::BIND_PER_VERTEX);
    mWater->setNormalArray(normal, osg::Array::BIND_OVERALL);
    mWater->addPrimitiveSet(new osg::DrawArrays(osg::PrimitiveSet::QUADS, 0, static_cast<GLsizei>(vertices->size())));
    mWater->setStateSet(mWaterStateSet);
    mRootNode->addChild(mWater);
}

void CSVRender::FarTerrain::clearChunkCaches()
{
    // The key of a chunk does not contain the data, and a cached chunk is the template for other flags.
    mDetailedChunks->clearCache();
    mCompositeChunks->clearCache();
}
