#ifndef CSM_WORLD_HEIGHTMAPIMAGE_H
#define CSM_WORLD_HEIGHTMAPIMAGE_H

#include <optional>

#include "heightmap.hpp"

class QImage;
class QString;

namespace CSMWorld
{
    /// Heights of the black and the white pixels
    struct HeightRange
    {
        int mBlack = 0;
        int mWhite = 0;
    };

    enum class HeightmapImageFormat
    {
        Unsupported,
        Gray8,
        Gray16,
    };

    struct HeightmapFileInfo
    {
        CellRectangle mCells;
        HeightRange mRange;
    };

    HeightmapImageFormat getHeightmapImageFormat(const QImage& image);

    /// \param image Greyscale, with the north at the top
    Heightmap toHeightmap(const QImage& image, int cellsX, int cellsY, const HeightRange& range);

    /// \return 16 bit greyscale, with the north at the top
    QImage toImage(const Heightmap& map, const HeightRange& range);

    /// \return The range of the heights, in steps that can be saved. White is always above black.
    HeightRange getHeightRange(const Heightmap& map);

    /// \return A file name that contains all values needed to import the image again
    QString makeHeightmapFileName(const HeightmapFileInfo& info);

    std::optional<HeightmapFileInfo> parseHeightmapFileName(const QString& name);
}

#endif
