#ifndef OPENCS_VIEW_FARCELLS_H
#define OPENCS_VIEW_FARCELLS_H

#include <functional>
#include <set>
#include <utility>
#include <vector>

namespace CSVRender
{
    using CellPos = std::pair<int, int>;

    /// A cell that is not loaded in the view, but close enough to be seen in the Game mode
    struct FarCell
    {
        CellPos mPos;
        unsigned char mLod; // every 2^mLod-th vertex is kept
        bool mHasLand;
    };

    /// \param distance In cells, on both axes. 0 gives an empty list.
    /// \param loaded Cells of the view, with their own terrain in full detail. The cells around them get the same
    /// detail, whatever their distance.
    /// \return The nearest cells first
    std::vector<FarCell> selectFarCells(
        CellPos camera, int distance, const std::set<CellPos>& loaded, const std::function<bool(CellPos)>& hasLand);

    /// The flags of Terrain::ChunkManager::getChunk: the level of detail, and for each side how much less detail the
    /// neighbour has. As getLodFlags in components/terrain/quadtreeworld.cpp.
    /// \return One value for each cell of the list
    std::vector<unsigned int> getLodFlags(const std::vector<FarCell>& cells);

    /// The normals, colours and textures at the border of a cell come from its neighbours.
    /// \return The cell and its 8 neighbours
    std::vector<CellPos> affectedCells(CellPos changed);
}

#endif
