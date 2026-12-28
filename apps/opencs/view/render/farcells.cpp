#include "farcells.hpp"

#include <algorithm>
#include <array>
#include <cstddef>

namespace
{
    unsigned char getLod(int distance)
    {
        if (distance <= 4)
            return 1;
        if (distance <= 8)
            return 2;
        if (distance <= 16)
            return 3;
        return 4;
    }
}

std::vector<CSVRender::FarCell> CSVRender::selectFarCells(
    CellPos camera, int distance, const std::set<CellPos>& loaded, const std::function<bool(CellPos)>& hasLand)
{
    std::vector<FarCell> result;

    if (distance <= 0)
        return result;

    std::set<CellPos> fullDetail;
    for (const CellPos& cell : loaded)
        for (const CellPos& affected : affectedCells(cell))
            fullDetail.insert(affected);

    const std::size_t size = static_cast<std::size_t>(distance) * 2 + 1;
    result.reserve(size * size);

    const auto add = [&](int x, int y, int ring) {
        const CellPos cell(camera.first + x, camera.second + y);
        const bool isFullDetail = fullDetail.contains(cell);

        // Only a cell in full detail can be a loaded one.
        if (isFullDetail && loaded.contains(cell))
            return;

        result.push_back(FarCell{ .mPos = cell,
            .mLod = isFullDetail ? static_cast<unsigned char>(0) : getLod(ring),
            .mHasLand = hasLand(cell) });
    };

    add(0, 0, 0);

    for (int ring = 1; ring <= distance; ++ring)
    {
        for (int x = -ring; x <= ring; ++x)
        {
            add(x, -ring, ring);
            add(x, ring, ring);
        }

        for (int y = -ring + 1; y < ring; ++y)
        {
            add(-ring, y, ring);
            add(ring, y, ring);
        }
    }

    return result;
}

std::vector<unsigned int> CSVRender::getLodFlags(const std::vector<FarCell>& cells)
{
    std::vector<unsigned int> result;

    if (cells.empty())
        return result;

    CellPos min = cells.front().mPos;
    CellPos max = min;
    for (const FarCell& cell : cells)
    {
        min = CellPos(std::min(min.first, cell.mPos.first), std::min(min.second, cell.mPos.second));
        max = CellPos(std::max(max.first, cell.mPos.first), std::max(max.second, cell.mPos.second));
    }

    // One more cell on each side, so every neighbour is in the grid. 0 needs no stitching: the neighbour has no
    // terrain, or is a loaded cell in full detail.
    const std::size_t width = static_cast<std::size_t>(max.first - min.first) + 3;
    const std::size_t height = static_cast<std::size_t>(max.second - min.second) + 3;
    std::vector<unsigned char> grid(width * height, 0);

    const auto getIndex = [&](const CellPos& cell) {
        return static_cast<std::size_t>(cell.second - min.second + 1) * width
            + static_cast<std::size_t>(cell.first - min.first + 1);
    };

    for (const FarCell& cell : cells)
        if (cell.mHasLand)
            grid[getIndex(cell.mPos)] = cell.mLod;

    result.reserve(cells.size());

    for (const FarCell& cell : cells)
    {
        const std::size_t index = getIndex(cell.mPos);
        // In the order of Terrain::Direction: north, east, south, west
        const std::array<unsigned int, 4> neighbours{ grid[index + width], grid[index + 1], grid[index - width],
            grid[index - 1] };
        const unsigned int lod = cell.mLod;
        unsigned int flags = lod << 16;

        for (std::size_t i = 0; i < neighbours.size(); ++i)
            if (neighbours[i] > lod) // the side with more detail does the stitching
                flags |= (neighbours[i] - lod) << (4 * i);

        result.push_back(flags);
    }

    return result;
}

std::vector<CSVRender::CellPos> CSVRender::affectedCells(CellPos changed)
{
    std::vector<CellPos> result;
    result.reserve(9);

    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            result.emplace_back(changed.first + x, changed.second + y);

    return result;
}
