#ifndef CSM_WORLD_HEIGHTMAP_H
#define CSM_WORLD_HEIGHTMAP_H

#include <array>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace CSMWorld
{
    /// A rectangle of exterior cells. mX and mY are the coordinates of the south-west cell.
    struct CellRectangle
    {
        int mX = 0;
        int mY = 0;
        int mWidth = 1;
        int mHeight = 1;

        int getCellCount() const { return mWidth * mHeight; }
    };

    /// Heights of all vertices of a rectangle of cells. Cells next to each other share the vertices of their border.
    class Heightmap
    {
    public:
        /// Steps between two vertices along one side of a cell
        static constexpr int sCellSteps = 64;
        static constexpr int sCellVertices = sCellSteps + 1;

        /// Heights are saved in steps of this size.
        static constexpr float sHeightStep = 8;

        /// The biggest difference of neighbouring heights that can be saved
        static constexpr float sMaxHeightDifference = 127 * sHeightStep;

        /// Height of the sea bed where there is no land
        static constexpr float sDefaultHeight = -2048;

        Heightmap(int cellsX, int cellsY, float height = sDefaultHeight);

        int getCellsX() const { return mCellsX; }
        int getCellsY() const { return mCellsY; }
        int getWidth() const { return mCellsX * sCellSteps + 1; }
        int getHeight() const { return mCellsY * sCellSteps + 1; }

        /// \param y Counted from the south
        float& at(int x, int y) { return mHeights[getIndex(x, y)]; }
        float at(int x, int y) const { return mHeights[getIndex(x, y)]; }

        std::vector<float>& getHeights() { return mHeights; }
        const std::vector<float>& getHeights() const { return mHeights; }

        std::size_t getIndex(int x, int y) const { return static_cast<std::size_t>(y) * getWidth() + x; }

    private:
        int mCellsX;
        int mCellsY;
        std::vector<float> mHeights;
    };

    struct FixedVertex
    {
        int mX;
        int mY;
        float mHeight;
    };

    struct SlopeLimitResult
    {
        std::size_t mChangedVertices = 0;

        /// Cells of the map, counted from its south-west corner, that are still too steep because of fixed vertices
        std::vector<std::pair<int, int>> mTooSteepCells;
    };

    /// \return The nearest height that can be saved
    float roundHeight(float height);

    /// Bilinear resampling to the vertices of a rectangle of cells
    /// \param source Rows from the south to the north
    Heightmap resample(const std::vector<float>& source, int width, int height, int cellsX, int cellsY);

    /// Gives fixed vertices their height, and moves the vertices closer than \a distance by a part of the same
    /// difference.
    void blend(Heightmap& map, const std::vector<FixedVertex>& fixed, int distance);

    /// Changes heights until every difference that a land record stores can be saved: those along the rows and along the
    /// first column of each cell. Fixed vertices keep their height.
    /// \param cells Whether to check each cell, by rows from the south-west
    SlopeLimitResult limitSlope(
        Heightmap& map, const std::vector<FixedVertex>& fixed, const std::vector<bool>& cells);

    /// \return The heights of one cell, in the order of a land record
    std::vector<float> getCellHeights(const Heightmap& map, int cellX, int cellY);

    /// \return The normal of a vertex, scaled to 127, from the heights around it
    std::array<signed char, 3> getNormal(float height, std::optional<float> west, std::optional<float> east,
        std::optional<float> south, std::optional<float> north);
}

#endif
