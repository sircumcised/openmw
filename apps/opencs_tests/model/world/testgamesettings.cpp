#include "apps/opencs/model/world/gamesettings.hpp"

#include <components/testing/util.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace CSMWorld
{
    namespace
    {
        // Base64 of "[Fog]\ndistant land fog end = 20000\n"
        constexpr std::string_view sEncodedDefaults = "W0ZvZ10KZGlzdGFudCBsYW5kIGZvZyBlbmQgPSAyMDAwMAo=";

        void writeFile(const std::filesystem::path& path, std::string_view content)
        {
            std::ofstream stream(path, std::ios::binary);
            stream << content;
            stream.close();
            ASSERT_TRUE(stream.good()) << path;
        }

        std::string readFile(const std::filesystem::path& path)
        {
            std::ifstream stream(path, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(stream), {});
        }

        struct CSMWorldGameSettingsTest : ::testing::Test
        {
            const std::filesystem::path mFirst = makeDir("first");
            const std::filesystem::path mSecond = makeDir("second");
            const std::filesystem::path mThird = makeDir("third");

            static std::filesystem::path makeDir(std::string_view name)
            {
                const std::filesystem::path path = TestingOpenMW::currentTestDirPath() / name;
                std::filesystem::create_directories(path);
                return path;
            }
        };

        TEST_F(CSMWorldGameSettingsTest, defaultsFileOverridesBuiltInDefaults)
        {
            writeFile(mFirst / "defaults.bin", sEncodedDefaults);

            EXPECT_EQ(loadGameSettings({ mFirst, mSecond }).mFog.mLandEnd, 20000.f);
        }

        TEST_F(CSMWorldGameSettingsTest, userValueOverridesDefault)
        {
            writeFile(mFirst / "defaults.bin", sEncodedDefaults);
            writeFile(mSecond / "settings.cfg", "[Fog]\ndistant land fog end = 30000\n");

            EXPECT_EQ(loadGameSettings({ mFirst, mSecond }).mFog.mLandEnd, 30000.f);
        }

        TEST_F(CSMWorldGameSettingsTest, laterFolderWins)
        {
            writeFile(mFirst / "settings.cfg", "[Fog]\ndistant land fog end = 1000\n");
            writeFile(mSecond / "settings.cfg", "[Fog]\ndistant land fog end = 2000\nradial fog = true\n");
            writeFile(mThird / "settings.cfg", "[Fog]\ndistant land fog end = 3000\n");

            const GameSettings settings = loadGameSettings({ mFirst, mSecond, mThird });

            EXPECT_EQ(settings.mFog.mLandEnd, 3000.f);
            EXPECT_TRUE(settings.mRadialFog);
        }

        TEST_F(CSMWorldGameSettingsTest, missingFilesGiveBuiltInDefaults)
        {
            const std::vector<std::filesystem::path> emptyFolders{ mFirst, mSecond };
            for (const auto& paths : { std::vector<std::filesystem::path>(), emptyFolders })
            {
                SCOPED_TRACE(paths.size());
                GameSettings settings{};
                ASSERT_NO_THROW(settings = loadGameSettings(paths));

                EXPECT_EQ(settings.mFog.mLandEnd, 40960.f);
                EXPECT_FALSE(settings.mFog.mUseDistantFog);
                EXPECT_EQ(settings.mSkyClouds, "meshes/sky_clouds_01.nif");
            }
        }

        TEST_F(CSMWorldGameSettingsTest, malformedNumberKeepsPreviousValue)
        {
            for (const std::string value : { "abc", "", "nan", "inf" })
            {
                SCOPED_TRACE(value);
                writeFile(mFirst / "settings.cfg", "[Fog]\ndistant land fog end = 30000\n");
                writeFile(mSecond / "settings.cfg",
                    "[Fog]\ndistant land fog end = " + value + "\ndistant land fog start = 500\n");

                const GameSettings settings = loadGameSettings({ mFirst, mSecond });

                EXPECT_EQ(settings.mFog.mLandEnd, 30000.f);
                EXPECT_EQ(settings.mFog.mLandStart, 500.f);
            }
        }

        TEST_F(CSMWorldGameSettingsTest, malformedFileIsSkipped)
        {
            writeFile(mFirst / "defaults.bin", "not base64");
            writeFile(mSecond / "settings.cfg", "[Fog\ndistant land fog end = 1000\n");
            writeFile(mThird / "settings.cfg", "[Fog]\ndistant land fog start = 500\n");

            const GameSettings settings = loadGameSettings({ mFirst, mSecond, mThird });

            EXPECT_EQ(settings.mFog.mLandEnd, 40960.f);
            EXPECT_EQ(settings.mFog.mLandStart, 500.f);
        }

        TEST_F(CSMWorldGameSettingsTest, numbersAreClampedLikeInTheGame)
        {
            writeFile(mFirst / "settings.cfg",
                "[Camera]\nviewing distance = -5\n[Shaders]\nmax lights = 100\nlight bounds multiplier = 9\n");

            const GameSettings settings = loadGameSettings({ mFirst });

            EXPECT_GT(settings.mFog.mViewDistance, 0.f);
            EXPECT_EQ(settings.mMaxLights, 64);
            EXPECT_EQ(settings.mLightBoundsMultiplier, 5.f);
        }

        TEST_F(CSMWorldGameSettingsTest, filesAreNotWritten)
        {
            const std::filesystem::path path = mFirst / "settings.cfg";
            const std::string content = "# comment\n[Fog]\ndistant land fog end = abc\nunknown = 1\n";
            writeFile(path, content);
            // A time in the past, so that a write in the same clock tick is noticed too.
            std::filesystem::last_write_time(
                path, std::filesystem::file_time_type::clock::now() - std::chrono::hours(1));
            const auto time = std::filesystem::last_write_time(path);

            loadGameSettings({ mFirst });

            EXPECT_EQ(readFile(path), content);
            EXPECT_EQ(std::filesystem::last_write_time(path), time);
            EXPECT_FALSE(std::filesystem::exists(mFirst / "defaults.bin"));
        }
    }
}
