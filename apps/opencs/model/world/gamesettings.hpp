#ifndef CSM_WORLD_GAMESETTINGS_H
#define CSM_WORLD_GAMESETTINGS_H

#include <filesystem>
#include <string>
#include <vector>

#include <components/weather/fogcalc.hpp>

namespace CSMWorld
{
    /// Settings of the game (settings.cfg, not openmw-cs.cfg) that change how a cell looks.
    struct GameSettings
    {
        WeatherCalc::FogSettings mFog;
        bool mRadialFog, mExponentialFog, mForcePerPixelLighting, mClampLighting, mApplyLightingToEnvironmentMaps,
            mClassicFalloff, mMatchSunlightToSun;
        float mMinimumInteriorBrightness;
        int mMaxLights;
        float mMaximumLightDistance, mLightFadeStart, mLightBoundsMultiplier;
        bool mAutoUseObjectNormalMaps, mAutoUseObjectSpecularMaps, mAutoUseTerrainNormalMaps,
            mAutoUseTerrainSpecularMaps;
        std::string mNormalMapPattern, mNormalHeightMapPattern, mSpecularMapPattern, mTerrainSpecularMapPattern;
        std::string mSkyAtmosphere, mSkyClouds, mSkyNight01, mSkyNight02;
    };

    /// Reads defaults.bin from the first folder, then settings.cfg from every folder, later folders win.
    /// Never throws because of a file: a missing, unreadable or malformed one is logged and the previous values stay.
    /// The files are only read. Does not use the Settings values, which the editor does not initialise.
    GameSettings loadGameSettings(const std::vector<std::filesystem::path>& configPaths);
}

#endif
