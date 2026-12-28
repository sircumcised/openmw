#ifndef OPENMW_COMPONENTS_WEATHER_WEATHERCALC_H
#define OPENMW_COMPONENTS_WEATHER_WEATHERCALC_H

#include <array>
#include <string>
#include <string_view>

#include <osg/Vec3f>
#include <osg/Vec4f>

/// Weather colours and sun as the game computes them (apps/openmw/mwworld/weather.cpp), for one weather
/// without transitions. Values come from Fallback::Map.
namespace WeatherCalc
{
    inline constexpr std::array<std::string_view, 10> sNames{ "Clear", "Cloudy", "Foggy", "Overcast", "Rain",
        "Thunderstorm", "Ashstorm", "Blight", "Snow", "Blizzard" };

    struct State
    {
        osg::Vec4f mSkyColor, mFogColor, mAmbientColor, mSunColor, mSunDiscColor;
        float mFogDepth, mDLFogFactor, mDLFogOffset; // offset in percent, as in the engine
        std::string mCloudTexture;
        float mCloudSpeed, mNightFade;
        float mGlareView; // the sun disc and the stars are multiplied by it, 0 hides them behind the clouds
        bool mSunVisible;
        bool mNight; // the stars are only drawn at night, whatever mNightFade is
        osg::Vec3f mSunDirection; // the vector passed to RenderingManager::setSunDirection
    };

    /// \param weather index into sNames, std::out_of_range otherwise
    /// \param hour game hour, 24 is the same as 0
    State calculate(int weather, float hour);

    /// Position of the sun disc for a sun direction.
    osg::Vec3f sunDiscPosition(const osg::Vec3f& direction);

    /// Position of the directional light for a sun direction.
    osg::Vec3f sunlightPosition(const osg::Vec3f& direction, bool matchSunlightToSun);

    /// Direction of the clouds when they are not turned, MWWorld::Weather::defaultDirection in the engine.
    inline const osg::Vec3f sDefaultStormDirection(0.f, 1.f, 0.f);

    /// Direction of the clouds seen from a position. In an ashstorm or blight they move away from Red Mountain.
    /// \param weather index into sNames
    osg::Vec3f stormDirection(int weather, const osg::Vec3f& position);
}

#endif
