#include "heightmapimage.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <vector>

#include <QImage>
#include <QRegularExpression>
#include <QString>

namespace CSMWorld
{
    namespace
    {
        constexpr int sMaxLevel = std::numeric_limits<quint16>::max();
    }

    HeightmapImageFormat getHeightmapImageFormat(const QImage& image)
    {
        if (image.width() < 2 || image.height() < 2)
            return HeightmapImageFormat::Unsupported;
        switch (image.format())
        {
            case QImage::Format_Grayscale8:
                return HeightmapImageFormat::Gray8;
            case QImage::Format_Grayscale16:
                return HeightmapImageFormat::Gray16;
            default:
                return HeightmapImageFormat::Unsupported;
        }
    }

    Heightmap toHeightmap(const QImage& image, int cellsX, int cellsY, const HeightRange& range)
    {
        const HeightmapImageFormat format = getHeightmapImageFormat(image);
        if (format == HeightmapImageFormat::Unsupported)
            throw std::invalid_argument("The image is not greyscale");

        const double scale = (static_cast<double>(range.mWhite) - range.mBlack)
            / (format == HeightmapImageFormat::Gray16 ? sMaxLevel : std::numeric_limits<uchar>::max());
        const auto addRow = [&](const auto* pixels, std::vector<float>& out) {
            for (int x = 0; x < image.width(); ++x)
                out.push_back(static_cast<float>(range.mBlack + pixels[x] * scale));
        };

        std::vector<float> heights;
        heights.reserve(static_cast<std::size_t>(image.width()) * image.height());
        for (int y = image.height() - 1; y >= 0; --y)
        {
            if (format == HeightmapImageFormat::Gray16)
                addRow(reinterpret_cast<const quint16*>(image.constScanLine(y)), heights);
            else
                addRow(image.constScanLine(y), heights);
        }
        return resample(heights, image.width(), image.height(), cellsX, cellsY);
    }

    QImage toImage(const Heightmap& map, const HeightRange& range)
    {
        QImage result(map.getWidth(), map.getHeight(), QImage::Format_Grayscale16);
        if (result.isNull())
            throw std::runtime_error("Not enough memory for the image");

        const double scale = sMaxLevel / (static_cast<double>(range.mWhite) - range.mBlack);
        for (int y = 0; y < map.getHeight(); ++y)
        {
            auto* const pixels = reinterpret_cast<quint16*>(result.scanLine(map.getHeight() - 1 - y));
            for (int x = 0; x < map.getWidth(); ++x)
            {
                const double level = std::round((map.at(x, y) - range.mBlack) * scale);
                pixels[x] = static_cast<quint16>(std::clamp(level, 0.0, static_cast<double>(sMaxLevel)));
            }
        }
        return result;
    }

    HeightRange getHeightRange(const Heightmap& map)
    {
        const auto [min, max] = std::minmax_element(map.getHeights().begin(), map.getHeights().end());
        constexpr int step = static_cast<int>(Heightmap::sHeightStep);
        HeightRange result;
        result.mBlack = static_cast<int>(std::floor(*min / step)) * step;
        result.mWhite = std::max(static_cast<int>(std::ceil(*max / step)) * step, result.mBlack + step);
        return result;
    }

    QString makeHeightmapFileName(const HeightmapFileInfo& info)
    {
        return QString("terrain_x%1_y%2_%3x%4_%5_%6.png")
            .arg(info.mCells.mX)
            .arg(info.mCells.mY)
            .arg(info.mCells.mWidth)
            .arg(info.mCells.mHeight)
            .arg(info.mRange.mBlack)
            .arg(info.mRange.mWhite);
    }

    std::optional<HeightmapFileInfo> parseHeightmapFileName(const QString& name)
    {
        static const QRegularExpression expression("_x(-?\\d+)_y(-?\\d+)_(\\d+)x(\\d+)_(-?\\d+)_(-?\\d+)(?!\\d)");
        const QRegularExpressionMatch match = expression.match(name);
        if (!match.hasMatch())
            return std::nullopt;

        int values[6];
        for (int i = 0; i < 6; ++i)
        {
            bool ok = false;
            values[i] = match.captured(i + 1).toInt(&ok);
            if (!ok)
                return std::nullopt;
        }
        if (values[2] < 1 || values[3] < 1 || values[5] <= values[4])
            return std::nullopt;
        return HeightmapFileInfo{ { values[0], values[1], values[2], values[3] }, { values[4], values[5] } };
    }
}
