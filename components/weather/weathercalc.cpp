#include "weathercalc.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include <components/fallback/fallback.hpp>

namespace WeatherCalc
{
    namespace
    {
        // Distant land fog factor and offset, from the WeatherManager constructor (the MGE XE defaults).
        constexpr std::array<float, 10> sDLFogFactor{ 1.f, 0.9f, 0.2f, 0.7f, 0.5f, 0.5f, 0.2f, 0.2f, 0.5f, 0.16f };
        constexpr std::array<float, 10> sDLFogOffset{ 0.f, 0.f, 30.f, 0.f, 10.f, 20.f, 50.f, 60.f, 40.f, 70.f };

        struct Times
        {
            float mNightStart, mNightEnd, mDayStart, mDayEnd;
        };

        struct Transition
        {
            float mPreSunrise, mPostSunrise, mPreSunset, mPostSunset;
        };

        Transition readTransition(const std::string& type)
        {
            const std::string prefix = "Weather_" + type;
            return { Fallback::Map::getFloat(prefix + "_Pre-Sunrise_Time"),
                Fallback::Map::getFloat(prefix + "_Post-Sunrise_Time"),
                Fallback::Map::getFloat(prefix + "_Pre-Sunset_Time"),
                Fallback::Map::getFloat(prefix + "_Post-Sunset_Time") };
        }

        template <class T>
        T mix(const T& x, const T& y, float factor)
        {
            return x * (1 - factor) + y * factor;
        }

        // Fades from "before" to "peak" in the first half of [begin, end] and from "peak" to "after" in the second.
        template <class T>
        T ramp(float hour, float begin, float end, const T& before, const T& peak, const T& after)
        {
            const float duration = end - begin;
            const float middle = begin + duration / 2.f;

            if (hour <= middle)
                return mix(peak, before, duration > 0 ? (middle - hour) / duration * 2 : 0.f);

            return mix(peak, after, duration > 0 ? (hour - middle) / duration * 2 : 1.f);
        }

        // TimeOfDayInterpolator::getValue
        template <class T>
        T interpolate(float hour, const Times& times, const Transition& transition, const T& sunrise, const T& day,
            const T& sunset, const T& night)
        {
            const float sunriseBegin = times.mNightEnd - transition.mPreSunrise;
            const float sunriseEnd = times.mDayStart + transition.mPostSunrise;
            const float sunsetBegin = times.mDayEnd - transition.mPreSunset;
            const float sunsetEnd = times.mNightStart + transition.mPostSunset;

            if (hour < sunriseBegin || hour > sunsetEnd)
                return night;
            if (hour <= sunriseEnd)
                return ramp(hour, sunriseBegin, sunriseEnd, night, sunrise, day);
            if (hour < sunsetBegin)
                return day;
            return ramp(hour, sunsetBegin, sunsetEnd, day, sunset, night);
        }

        osg::Vec4f interpolateColour(
            const std::string& weather, const std::string& type, float hour, const Times& times)
        {
            const std::string prefix = "Weather_" + weather + "_" + type;
            return interpolate(hour, times, readTransition(type), Fallback::Map::getColour(prefix + "_Sunrise_Color"),
                Fallback::Map::getColour(prefix + "_Day_Color"), Fallback::Map::getColour(prefix + "_Sunset_Color"),
                Fallback::Map::getColour(prefix + "_Night_Color"));
        }
    }

    State calculate(int weather, float hour)
    {
        if (weather < 0 || weather >= static_cast<int>(sNames.size()))
            throw std::out_of_range("Invalid weather index: " + std::to_string(weather));

        hour = std::fmod(hour, 24.f);

        const std::string name(sNames[weather]);
        const std::string prefix = "Weather_" + name;

        const float sunriseTime = Fallback::Map::getFloat("Weather_Sunrise_Time");
        const float sunsetTime = Fallback::Map::getFloat("Weather_Sunset_Time");
        const float sunriseDuration = Fallback::Map::getFloat("Weather_Sunrise_Duration");
        const float sunsetDuration = Fallback::Map::getFloat("Weather_Sunset_Duration");
        const Times times{ sunsetTime + sunsetDuration, sunriseTime, sunriseTime + sunriseDuration, sunsetTime };

        State state;
        state.mSkyColor = interpolateColour(name, "Sky", hour, times);
        state.mFogColor = interpolateColour(name, "Fog", hour, times);
        state.mAmbientColor = interpolateColour(name, "Ambient", hour, times);
        state.mSunColor = interpolateColour(name, "Sun", hour, times);

        const float fogDayDepth = Fallback::Map::getFloat(prefix + "_Land_Fog_Day_Depth");
        state.mFogDepth = interpolate(hour, times, readTransition("Fog"), fogDayDepth, fogDayDepth, fogDayDepth,
            Fallback::Map::getFloat(prefix + "_Land_Fog_Night_Depth"));
        state.mDLFogFactor = sDLFogFactor[weather];
        state.mDLFogOffset = sDLFogOffset[weather];
        state.mCloudTexture = Fallback::Map::getString(prefix + "_Cloud_Texture");
        state.mCloudSpeed = Fallback::Map::getFloat(prefix + "_Cloud_Speed");
        state.mGlareView = Fallback::Map::getFloat(prefix + "_Glare_View");

        // Stars use their own settings for the transition times.
        const float starsPostSunsetStart = Fallback::Map::getFloat("Weather_Stars_Post-Sunset_Start");
        const float starsPreSunriseFinish = Fallback::Map::getFloat("Weather_Stars_Pre-Sunrise_Finish");
        const float starsFadingDuration = Fallback::Map::getFloat("Weather_Stars_Fading_Duration");
        const Transition stars{ starsPreSunriseFinish, starsFadingDuration - starsPreSunriseFinish,
            starsPostSunsetStart, starsFadingDuration - starsPostSunsetStart };
        state.mNightFade = interpolate(hour, times, stars, 0.f, 0.f, 0.f, 1.f);
        state.mNight = hour < sunriseTime || hour > times.mNightStart + starsPostSunsetStart - starsFadingDuration;

        const float preSunsetTime = readTransition("Sun").mPreSunset;
        state.mSunDiscColor = osg::Vec4f(1, 1, 1, 1);
        if (hour >= times.mDayEnd - preSunsetTime)
        {
            float factor = 1.f;
            if (preSunsetTime > 0)
                factor = (hour - (times.mDayEnd - preSunsetTime)) / preSunsetTime;
            factor = std::min(1.f, factor);
            state.mSunDiscColor = mix(
                osg::Vec4f(1, 1, 1, 1), Fallback::Map::getColour(prefix + "_Sun_Disc_Sunset_Color"), factor);
            // The engine adds the ambient term and clamps, to match what Morrowind shows on screen.
            state.mSunDiscColor
                = state.mSunDiscColor + osg::componentMultiply(state.mSunDiscColor, state.mAmbientColor);
            for (int i = 0; i < 3; ++i)
                state.mSunDiscColor[i] = std::min(1.f, state.mSunDiscColor[i]);
        }

        if (hour >= times.mDayEnd)
        {
            const float duration = times.mNightStart - times.mDayEnd;
            const float fade = duration > 0 ? std::min(1.f, (hour - times.mDayEnd) / duration) : 1.f;
            state.mSunDiscColor.a() = 1.f - fade * fade;
        }
        else if (hour >= times.mNightEnd && hour <= times.mNightEnd + sunriseDuration / 2.f)
            state.mSunDiscColor.a() = hour - times.mNightEnd;
        else
            state.mSunDiscColor.a() = 1;

        state.mSunVisible = hour > sunriseTime && hour < times.mNightStart;

        // The sun runs east to west at a fixed angle from overhead. Day and night may differ in length.
        float adjustedHour = hour;
        float adjustedNightStart = times.mNightStart;
        if (hour < sunriseTime)
            adjustedHour += 24.f;
        if (times.mNightStart < sunriseTime)
            adjustedNightStart += 24.f;

        const float dayDuration = adjustedNightStart - sunriseTime;
        const float nightDuration = 24.f - dayDuration;

        float orbit = 0.f;
        if (adjustedHour < adjustedNightStart)
        {
            if (dayDuration > 0)
                orbit = 1.f - 2.f * ((adjustedHour - sunriseTime) / dayDuration);
        }
        else if (nightDuration > 0)
            orbit = 2.f * ((adjustedHour - adjustedNightStart) / nightDuration) - 1.f;

        // Hardcoded constant from Morrowind
        state.mSunDirection = osg::Vec3f(-400.f * orbit, 75.f, -100.f);

        return state;
    }

    osg::Vec3f sunDiscPosition(const osg::Vec3f& direction)
    {
        osg::Vec3f position = -direction;
        // Based on the exterior sun orbit, see RenderingManager::setSunDirection
        position.z() = 400.f - std::abs(position.x());
        return position;
    }

    osg::Vec3f sunlightPosition(const osg::Vec3f& direction, bool matchSunlightToSun)
    {
        return matchSunlightToSun ? sunDiscPosition(direction) : -direction;
    }

    osg::Vec3f stormDirection(int weather, const osg::Vec3f& position)
    {
        constexpr int ashstorm = 6;
        constexpr int blight = 7;

        if (weather != ashstorm && weather != blight)
            return sDefaultStormDirection;

        // Position of Red Mountain, hardcoded in the engine too
        osg::Vec3f direction(position.x() - 25000.f, position.y() - 70000.f, 0.f);
        if (direction.normalize() == 0.f)
            return sDefaultStormDirection;

        return direction;
    }
}
