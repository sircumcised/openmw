#ifndef CSM_WORLD_HEIGHTMAPCOMMANDS_H
#define CSM_WORLD_HEIGHTMAPCOMMANDS_H

#include <cstddef>
#include <vector>

#include "cellcoordinates.hpp"
#include "heightmap.hpp"

class QUndoStack;

namespace CSMWorld
{
    class Data;

    constexpr int sMaxHeightmapCells = 1024;
    constexpr int sMaxHeightmapBlendDistance = Heightmap::sCellSteps;

    /// What an import will do. Nothing is changed until importHeightmap is called.
    struct HeightmapImport
    {
        CellRectangle mCells;
        Heightmap mMap{ 1, 1 };

        /// Whether to write each cell, by rows from the south-west
        std::vector<bool> mWrite;

        int mNewCells = 0; ///< Cells without heights so far
        int mModifiedCells = 0;
        int mSkippedCells = 0; ///< Empty sea that stays without land
        std::size_t mObjects = 0; ///< Objects in the cells to write
        std::size_t mLimitedVertices = 0; ///< Vertices changed because the slope was too steep

        std::vector<CellCoordinates> mDeletedCells; ///< No import is possible with any of these.
        std::vector<CellCoordinates> mCrackedCells; ///< Cells where the surroundings do not fit together
    };

    /// \return The heights of all cells. Cells without heights are at the default height.
    Heightmap readHeightmap(const Data& data, const CellRectangle& cells);

    /// \param map The new heights, for the same number of cells
    /// \param blendDistance Number of vertices from the surrounding land to the unchanged map
    HeightmapImport prepareHeightmapImport(
        const Data& data, const CellRectangle& cells, Heightmap map, int blendDistance);

    /// Writes the heights as one step for undo.
    void importHeightmap(Data& data, QUndoStack& undoStack, const HeightmapImport& plan);
}

#endif
