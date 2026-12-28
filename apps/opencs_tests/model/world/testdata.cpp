#include "apps/opencs/model/world/data.hpp"

#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/shader/shadermanager.hpp>
#include <components/toutf8/toutf8.hpp>

#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <vector>

namespace CSMWorld
{
    namespace
    {
        struct CSMWorldDataTest : ::testing::Test
        {
            Data mData{ ToUTF8::WINDOWS_1252, Files::PathContainer(), std::vector<std::string>(),
                std::filesystem::path() };

            Shader::ShaderManager::DefineMap getDefines()
            {
                return mData.getResourceSystem()->getSceneManager()->getShaderManager().getGlobalDefines();
            }

            // Every value differs from the shader defaults.
            static GameSettings makeSettings()
            {
                GameSettings settings = loadGameSettings({});
                settings.mForcePerPixelLighting = true;
                settings.mClampLighting = false;
                settings.mApplyLightingToEnvironmentMaps = true;
                settings.mClassicFalloff = false;
                settings.mRadialFog = false;
                settings.mExponentialFog = true;
                return settings;
            }
        };

        TEST_F(CSMWorldDataTest, gameShadersChangeOnlyTheGameDefinesAndAreReversible)
        {
            const Shader::ShaderManager::DefineMap editorDefines = getDefines();
            mData.setGameSettings(makeSettings());
            EXPECT_FALSE(mData.usesGameShaders());
            EXPECT_EQ(getDefines(), editorDefines);

            Shader::ShaderManager::DefineMap expected = editorDefines;
            expected["forcePPL"] = "1";
            expected["clamp"] = "0";
            expected["preLightEnv"] = "1";
            expected["classicFalloff"] = "0";
            expected["radialFog"] = "1"; // exponential fog is always radial
            expected["exponentialFog"] = "1";
            expected["reverseZ"] = "1"; // fog by the distance from the eye in both depth ranges

            mData.setUseGameShaders(true);
            EXPECT_EQ(getDefines(), expected);

            mData.setUseGameShaders(false);
            EXPECT_EQ(getDefines(), editorDefines);
        }

        TEST_F(CSMWorldDataTest, assetTablesChangedIsEmittedOncePerSwitchAfterTheDefines)
        {
            mData.setGameSettings(makeSettings());
            std::vector<std::string> seen;
            QObject::connect(&mData, &Data::assetTablesChanged, &mData,
                [&] { seen.push_back(getDefines()["forcePPL"] + (mData.usesGameShaders() ? " game" : " editor")); });

            mData.setUseGameShaders(false);
            mData.setUseGameShaders(true);
            mData.setUseGameShaders(true);
            mData.setUseGameShaders(false);

            EXPECT_EQ(seen, (std::vector<std::string>{ "1 game", "0 editor" }));
        }

        TEST_F(CSMWorldDataTest, gameShadersSurviveAssetReload)
        {
            mData.setGameSettings(makeSettings());
            mData.setUseGameShaders(true);
            const Shader::ShaderManager::DefineMap gameDefines = getDefines();

            mData.assetsChanged();

            EXPECT_TRUE(mData.usesGameShaders());
            EXPECT_EQ(getDefines(), gameDefines);
        }
    }
}
