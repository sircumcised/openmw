#include <apps/opencs/model/world/heightmap.hpp>
#include <apps/opencs/model/world/heightmapimage.hpp>

#include <gtest/gtest.h>

#include <QBuffer>
#include <QByteArray>
#include <QColor>
#include <QImage>
#include <QString>

#include <cstddef>

namespace CSMWorld
{
    namespace
    {
        /// Saves the image as PNG and loads it again.
        QImage saveAndLoad(const QImage& image)
        {
            QByteArray bytes;
            QBuffer buffer(&bytes);
            buffer.open(QIODevice::WriteOnly);
            EXPECT_TRUE(image.save(&buffer, "PNG"));
            QImage result;
            EXPECT_TRUE(result.loadFromData(bytes, "PNG"));
            return result;
        }

        TEST(CSMWorldHeightmapImageTest, pngKeepsAllHeights)
        {
            Heightmap map(2, 1);
            for (std::size_t i = 0; i < map.getHeights().size(); ++i)
                map.getHeights()[i] = static_cast<float>(i % 4000) * 8 - 4096;
            const HeightRange range = getHeightRange(map);
            EXPECT_EQ(range.mBlack, -4096);
            EXPECT_EQ(range.mWhite, 3999 * 8 - 4096);

            const QImage image = saveAndLoad(toImage(map, range));
            ASSERT_EQ(getHeightmapImageFormat(image), HeightmapImageFormat::Gray16);
            EXPECT_EQ(image.width(), 129);
            EXPECT_EQ(image.height(), 65);

            const Heightmap result = toHeightmap(image, 2, 1, range);
            ASSERT_EQ(result.getHeights().size(), map.getHeights().size());
            for (std::size_t i = 0; i < map.getHeights().size(); ++i)
                ASSERT_EQ(roundHeight(result.getHeights()[i]), map.getHeights()[i]) << i;
        }

        TEST(CSMWorldHeightmapImageTest, topOfTheImageIsNorth)
        {
            QImage image(65, 65, QImage::Format_Grayscale16);
            image.fill(Qt::black);
            reinterpret_cast<quint16*>(image.scanLine(0))[3] = 65535;
            const Heightmap map = toHeightmap(image, 1, 1, { 0, 1000 });
            EXPECT_FLOAT_EQ(map.at(3, 64), 1000);
            EXPECT_FLOAT_EQ(map.at(3, 0), 0);
        }

        TEST(CSMWorldHeightmapImageTest, readsEightBits)
        {
            QImage image(2, 2, QImage::Format_Grayscale8);
            image.fill(Qt::white);
            const QImage loaded = saveAndLoad(image);
            ASSERT_EQ(getHeightmapImageFormat(loaded), HeightmapImageFormat::Gray8);
            EXPECT_FLOAT_EQ(toHeightmap(loaded, 1, 1, { -100, 2000 }).at(10, 10), 2000);
        }

        TEST(CSMWorldHeightmapImageTest, rejectsColours)
        {
            QImage image(65, 65, QImage::Format_ARGB32);
            image.fill(QColor(200, 10, 10, 128));
            EXPECT_EQ(getHeightmapImageFormat(saveAndLoad(image)), HeightmapImageFormat::Unsupported);
            EXPECT_EQ(getHeightmapImageFormat(QImage()), HeightmapImageFormat::Unsupported);
        }

        TEST(CSMWorldHeightmapImageTest, flatMapHasARange)
        {
            const HeightRange range = getHeightRange(Heightmap(1, 1));
            EXPECT_EQ(range.mBlack, -2048);
            EXPECT_EQ(range.mWhite, -2040);
        }

        TEST(CSMWorldHeightmapImageTest, fileNameContainsAllValues)
        {
            const QString name = makeHeightmapFileName({ { -3, -10, 16, 8 }, { -512, 4096 } });
            EXPECT_EQ(name, QString("terrain_x-3_y-10_16x8_-512_4096.png"));

            const auto info = parseHeightmapFileName(name);
            ASSERT_TRUE(info.has_value());
            EXPECT_EQ(info->mCells.mX, -3);
            EXPECT_EQ(info->mCells.mY, -10);
            EXPECT_EQ(info->mCells.mWidth, 16);
            EXPECT_EQ(info->mCells.mHeight, 8);
            EXPECT_EQ(info->mRange.mBlack, -512);
            EXPECT_EQ(info->mRange.mWhite, 4096);
        }

        TEST(CSMWorldHeightmapImageTest, otherFileNamesContainNothing)
        {
            EXPECT_FALSE(parseHeightmapFileName("island.png").has_value());
            EXPECT_FALSE(parseHeightmapFileName("terrain_x1_y2_0x3_0_100.png").has_value());
            EXPECT_FALSE(parseHeightmapFileName("terrain_x1_y2_3x3_100_100.png").has_value());
            EXPECT_FALSE(parseHeightmapFileName("terrain_x99999999999_y2_3x3_0_100.png").has_value());
        }
    }
}
