#ifndef OPENMW_COMPONENTS_WEATHER_FOGCALC_H
#define OPENMW_COMPONENTS_WEATHER_FOGCALC_H

#include <osg/Vec4f>

#include "weathercalc.hpp"

/// Fog and interior ambient light as the game computes them (mwrender/fogmanager.cpp and
/// RenderingManager::configureAmbient). Underwater fog is not included.
namespace WeatherCalc
{
    struct FogSettings
    {
        bool mUseDistantFog;
        float mLandStart, mLandEnd, mInteriorStart, mInteriorEnd, mViewDistance;
    };

    struct Fog
    {
        float mStart, mEnd;
        osg::Vec4f mColor;
    };

    Fog exteriorFog(const State& state, const FogSettings& settings);

    Fog interiorFog(float density, const osg::Vec4f& color, const FogSettings& settings);

    /// Moves the fog end to distance (at least one cell, 8192) and keeps the start in proportion.
    Fog stretchFog(const Fog& fog, float distance);

    osg::Vec4f interiorAmbient(osg::Vec4f ambient, bool classicFalloff, float minimumBrightness);
}

#endif
