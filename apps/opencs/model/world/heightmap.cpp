#include "heightmap.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace CSMWorld
{
    namespace
    {
        /// Distance between two vertices in units
        constexpr float sVertexDistance = 128;

        /// Calls \a function with the index and the previous index of every difference that the land record of a cell
        /// stores, first away from its south-west corner and then back.
        void visitDifferences(const Heightmap& map, int cellX, int cellY, const auto& function)
        {
            const std::size_t rowSize = map.getWidth();
            const std::size_t origin = map.getIndex(cellX * Heightmap::sCellSteps, cellY * Heightmap::sCellSteps);
            for (int y = 1; y <= Heightmap::sCellSteps; ++y)
                function(origin + y * rowSize, origin + (y - 1) * rowSize);
            for (int y = Heightmap::sCellSteps; y > 0; --y)
                function(origin + (y - 1) * rowSize, origin + y * rowSize);
            for (int y = 0; y <= Heightmap::sCellSteps; ++y)
            {
                const std::size_t row = origin + y * rowSize;
                for (int x = 1; x <= Heightmap::sCellSteps; ++x)
                    function(row + x, row + x - 1);
                for (int x = Heightmap::sCellSteps; x > 0; --x)
                    function(row + x - 1, row + x);
            }
        }

        void visitCells(const Heightmap& map, const std::vector<bool>& cells, const auto& function)
        {
            for (int y = 0; y < map.getCellsY(); ++y)
                for (int x = 0; x < map.getCellsX(); ++x)
                    if (cells[static_cast<std::size_t>(y) * map.getCellsX() + x])
                        function(x, y);
        }

        bool isTooSteep(const Heightmap& map, int cellX, int cellY)
        {
            bool result = false;
            const std::vector<float>& heights = map.getHeights();
            visitDifferences(map, cellX, cellY, [&](std::size_t index, std::size_t previous) {
                result = result || std::abs(heights[index] - heights[previous]) > Heightmap::sMaxHeightDifference;
            });
            return result;
        }

        /// Repeats \a function over all differences until it returns false for each of them.
        void repeat(const Heightmap& map, const std::vector<bool>& cells, const auto& function)
        {
            bool changed = true;
            while (changed)
            {
                changed = false;
                visitCells(map, cells, [&](int x, int y) {
                    visitDifferences(map, x, y, [&](std::size_t index, std::size_t previous) {
                        if (function(index, previous))
                            changed = true;
                    });
                });
            }
        }
    }

    Heightmap::Heightmap(int cellsX, int cellsY, float height)
        : mCellsX(cellsX)
        , mCellsY(cellsY)
    {
        if (cellsX < 1 || cellsY < 1)
            throw std::invalid_argument("A heightmap needs at least one cell");
        mHeights.assign(static_cast<std::size_t>(getWidth()) * getHeight(), height);
    }

    float roundHeight(float height)
    {
        return std::round(height / Heightmap::sHeightStep) * Heightmap::sHeightStep;
    }

    Heightmap resample(const std::vector<float>& source, int width, int height, int cellsX, int cellsY)
    {
        if (width < 2 || height < 2 || source.size() != static_cast<std::size_t>(width) * height)
            throw std::invalid_argument("Invalid size of the source heights");

        Heightmap result(cellsX, cellsY);
        if (result.getWidth() == width && result.getHeight() == height)
        {
            result.getHeights() = source;
            return result;
        }

        const auto get = [&](int x, int y) -> double { return source[static_cast<std::size_t>(y) * width + x]; };
        for (int y = 0; y < result.getHeight(); ++y)
        {
            const double sourceY = static_cast<double>(y) * (height - 1) / (result.getHeight() - 1);
            const int y0 = std::min(static_cast<int>(sourceY), height - 2);
            for (int x = 0; x < result.getWidth(); ++x)
            {
                const double sourceX = static_cast<double>(x) * (width - 1) / (result.getWidth() - 1);
                const int x0 = std::min(static_cast<int>(sourceX), width - 2);
                const double south = std::lerp(get(x0, y0), get(x0 + 1, y0), sourceX - x0);
                const double north = std::lerp(get(x0, y0 + 1), get(x0 + 1, y0 + 1), sourceX - x0);
                result.at(x, y) = static_cast<float>(std::lerp(south, north, sourceY - y0));
            }
        }
        return result;
    }

    void blend(Heightmap& map, const std::vector<FixedVertex>& fixed, int distance)
    {
        const bool same = std::all_of(fixed.begin(), fixed.end(),
            [&](const FixedVertex& vertex) { return map.at(vertex.mX, vertex.mY) == vertex.mHeight; });
        if (same)
            return;

        if (distance > 0)
        {
            // Mean of the differences at the fixed vertices in reach, where near ones count more
            const std::size_t size = map.getHeights().size();
            std::vector<float> weights(size, 0.f);
            std::vector<float> differences(size, 0.f);
            std::vector<float> nearest(size, static_cast<float>(distance));

            for (const FixedVertex& vertex : fixed)
            {
                const float difference = vertex.mHeight - map.at(vertex.mX, vertex.mY);
                const int maxX = std::min(vertex.mX + distance, map.getWidth() - 1);
                const int maxY = std::min(vertex.mY + distance, map.getHeight() - 1);
                for (int y = std::max(vertex.mY - distance, 0); y <= maxY; ++y)
                {
                    for (int x = std::max(vertex.mX - distance, 0); x <= maxX; ++x)
                    {
                        const float dx = static_cast<float>(x - vertex.mX);
                        const float dy = static_cast<float>(y - vertex.mY);
                        const float length = std::sqrt(dx * dx + dy * dy);
                        if (length == 0 || length >= distance)
                            continue;
                        const float inverse = 1 / length - 1.f / distance; // 0 at the end, without a jump
                        const std::size_t index = map.getIndex(x, y);
                        weights[index] += inverse * inverse;
                        differences[index] += inverse * inverse * difference;
                        nearest[index] = std::min(nearest[index], length);
                    }
                }
            }

            for (std::size_t i = 0; i < size; ++i)
            {
                if (weights[i] == 0)
                    continue;
                const float part = 1 - nearest[i] / distance;
                map.getHeights()[i] += differences[i] / weights[i] * part * part * (3 - 2 * part);
            }
        }

        for (const FixedVertex& vertex : fixed)
            map.at(vertex.mX, vertex.mY) = vertex.mHeight;
    }

    SlopeLimitResult limitSlope(
        Heightmap& map, const std::vector<FixedVertex>& fixed, const std::vector<bool>& cells)
    {
        if (cells.size() != static_cast<std::size_t>(map.getCellsX()) * map.getCellsY())
            throw std::invalid_argument("Invalid number of cells");

        SlopeLimitResult result;
        bool tooSteep = false;
        visitCells(map, cells, [&](int x, int y) { tooSteep = tooSteep || isTooSteep(map, x, y); });
        if (!tooSteep)
            return result;

        constexpr float limit = Heightmap::sMaxHeightDifference;
        const std::vector<float> original = map.getHeights();
        std::vector<float>& heights = map.getHeights();
        std::vector<bool> isFixed(heights.size(), false);

        // Heights that the fixed vertices allow
        std::vector<float> lowest(heights.size(), -std::numeric_limits<float>::infinity());
        std::vector<float> highest(heights.size(), std::numeric_limits<float>::infinity());
        for (const FixedVertex& vertex : fixed)
        {
            const std::size_t index = map.getIndex(vertex.mX, vertex.mY);
            isFixed[index] = true;
            lowest[index] = highest[index] = heights[index];
        }
        repeat(map, cells, [&](std::size_t index, std::size_t previous) {
            if (isFixed[index])
                return false;
            const float low = std::max(lowest[index], lowest[previous] - limit);
            const float high = std::min(highest[index], highest[previous] + limit);
            const bool changed = low != lowest[index] || high != highest[index];
            lowest[index] = low;
            highest[index] = high;
            return changed;
        });
        for (std::size_t i = 0; i < heights.size(); ++i)
            if (!isFixed[i])
                heights[i] = std::min(std::max(heights[i], lowest[i]), highest[i]);

        // Lower what is still too high.
        repeat(map, cells, [&](std::size_t index, std::size_t previous) {
            if (isFixed[index] || heights[index] <= heights[previous] + limit)
                return false;
            heights[index] = heights[previous] + limit;
            return true;
        });

        for (std::size_t i = 0; i < heights.size(); ++i)
            if (heights[i] != original[i])
                ++result.mChangedVertices;
        visitCells(map, cells, [&](int x, int y) {
            if (isTooSteep(map, x, y))
                result.mTooSteepCells.emplace_back(x, y);
        });
        return result;
    }

    std::vector<float> getCellHeights(const Heightmap& map, int cellX, int cellY)
    {
        std::vector<float> result;
        result.reserve(static_cast<std::size_t>(Heightmap::sCellVertices) * Heightmap::sCellVertices);
        for (int y = 0; y < Heightmap::sCellVertices; ++y)
            for (int x = 0; x < Heightmap::sCellVertices; ++x)
                result.push_back(map.at(cellX * Heightmap::sCellSteps + x, cellY * Heightmap::sCellSteps + y));
        return result;
    }

    std::array<signed char, 3> getNormal(float height, std::optional<float> west, std::optional<float> east,
        std::optional<float> south, std::optional<float> north)
    {
        const auto getSlope = [&](std::optional<float> before, std::optional<float> after) {
            const float steps = static_cast<float>(before.has_value()) + static_cast<float>(after.has_value());
            if (steps == 0)
                return 0.f;
            return (after.value_or(height) - before.value_or(height)) / (steps * sVertexDistance);
        };
        const float x = -getSlope(west, east);
        const float y = -getSlope(south, north);
        const float scale = 127 / std::sqrt(x * x + y * y + 1);
        return { static_cast<signed char>(std::round(x * scale)), static_cast<signed char>(std::round(y * scale)),
            static_cast<signed char>(std::round(scale)) };
    }
}
