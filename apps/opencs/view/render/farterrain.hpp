#ifndef OPENCS_VIEW_FARTERRAIN_H
#define OPENCS_VIEW_FARTERRAIN_H

#include <cstddef>
#include <map>
#include <memory>
#include <set>
#include <vector>

#include <osg/ref_ptr>

#include "farcells.hpp"

namespace osg
{
    class Geometry;
    class Group;
    class StateSet;
}

namespace CSMWorld
{
    class Data;
}

namespace Resource
{
    class ResourceSystem;
}

namespace SceneUtil
{
    class PositionAttitudeTransform;
}

namespace Terrain
{
    class ChunkManager;
    class CompositeMapRenderer;
    class TextureManager;
}

namespace CSVRender
{
    class TerrainStorage;

    /// \brief Terrain and water of the exterior cells that are not loaded in the view
    ///
    /// Only drawn: the node has no bounds and lets no intersection visitor in, so nothing here can be picked or edited.
    /// It reads the records and never changes them.
    class FarTerrain
    {
    public:
        /// \param data Must use the game shaders at this moment.
        FarTerrain(osg::Group* parent, CSMWorld::Data& data);

        ~FarTerrain();

        FarTerrain(const FarTerrain&) = delete;
        FarTerrain& operator=(const FarTerrain&) = delete;

        /// Cheap if nothing has changed.
        ///
        /// Cells that leave \a loaded get their terrain in this call, all of them and without the time limit of
        /// buildSome. Their own terrain has just been deleted, so the next frame would show a hole. All other cells are
        /// built in buildSome.
        /// \param distance In cells
        /// \param loaded Cells of the view, which draw their own terrain and water
        void setView(CellPos camera, int distance, const std::set<CellPos>& loaded);

        /// The land record of the cell was added or changed, or is about to be removed. It is not read before the next
        /// call of setView or buildSome.
        void landChanged(CellPos cell);

        void landTexturesChanged();

        /// Cells that touch a loaded one come first, because there the cracks are closest.
        /// Works for at most 4 ms, plus the rest of the chunk that is being built at that moment.
        /// \return True if work remains
        bool buildSome();

    private:
        struct Chunk
        {
            osg::ref_ptr<SceneUtil::PositionAttitudeTransform> mNode;
            unsigned int mLodFlags = 0;
            bool mOutdated = false; // the data has changed
            std::size_t mSelection = 0; // the last selection that contains the cell
        };

        std::shared_ptr<Resource::ResourceSystem> mResourceSystem; // the view can outlive the document for a moment
        const CSMWorld::Data& mData;

        std::unique_ptr<TerrainStorage> mStorage;
        std::unique_ptr<Terrain::TextureManager> mTextureManager;
        osg::ref_ptr<Terrain::CompositeMapRenderer> mCompositeMapRenderer;
        std::unique_ptr<Terrain::ChunkManager> mDetailedChunks; // levels 0 and 1
        std::unique_ptr<Terrain::ChunkManager> mCompositeChunks; // levels 2 to 4, with a single small texture

        osg::ref_ptr<osg::Group> mRootNode;
        osg::ref_ptr<osg::StateSet> mWaterStateSet;
        osg::ref_ptr<osg::Geometry> mWater;

        std::set<CellPos> mLand; // cells with a land record that is not deleted
        std::set<CellPos> mChangedLand;

        CellPos mCamera;
        int mDistance = 0;
        std::set<CellPos> mLoaded;

        std::vector<FarCell> mCells;
        std::vector<unsigned int> mLodFlags; // one for each element of mCells
        std::map<CellPos, Chunk> mChunks;
        std::size_t mNextCell = 0; // the elements of mCells before this one are up to date
        std::size_t mSelection = 0;

        bool isLand(CellPos cell) const;

        void applyChangedLand();

        /// Bring mCells into sync with the view and the land records, and drop the chunks out of range.
        void select();

        /// Does nothing if the chunk of the cell is up to date.
        /// \return Was a chunk built?
        bool build(std::size_t index);

        void rebuildWater();

        void clearChunkCaches();
    };
}

#endif
