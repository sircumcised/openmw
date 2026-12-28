#include "fogcalc.hpp"

#include <algorithm>
#include <limits>

namespace WeatherCalc
{
    namespace
    {
        // FogManager::configure without distant fog
        Fog depthFog(float depth, const osg::Vec4f& color, float viewDistance)
        {
            if (depth == 0.f)
                return { 0.f, std::numeric_limits<float>::max(), color };
            return { viewDistance * (1 - depth), viewDistance, color };
        }
    }

    Fog exteriorFog(const State& state, const FogSettings& settings)
    {
        if (!settings.mUseDistantFog)
            return depthFog(state.mFogDepth, state.mFogColor, settings.mViewDistance);

        const float factor = state.mDLFogFactor;
        const float offset = state.mDLFogOffset / 100.f;
        return { factor * (settings.mLandStart - offset * settings.mLandEnd),
            factor * (1.f - offset) * settings.mLandEnd, state.mFogColor };
    }

    Fog interiorFog(float density, const osg::Vec4f& color, const FogSettings& settings)
    {
        if (!settings.mUseDistantFog)
            return depthFog(density, color, settings.mViewDistance);

        const float clamped = std::max(0.2f, density);
        return { settings.mInteriorEnd * (1.f - clamped) + settings.mInteriorStart * clamped, settings.mInteriorEnd,
            color };
    }

    Fog stretchFog(const Fog& fog, float distance)
    {
        const float end = std::max(distance, 8192.f);
        const float ratio = fog.mEnd > 0 ? fog.mStart / fog.mEnd : 0.f;
        return { ratio * end, end, fog.mColor };
    }

    osg::Vec4f interiorAmbient(osg::Vec4f ambient, bool classicFalloff, float minimumBrightness)
    {
        if (classicFalloff)
            return ambient;

        // Colours are already linear RGB, so the luminosity function needs no conversion.
        const float luminance = 0.2126f * ambient.r() + 0.7152f * ambient.g() + 0.0722f * ambient.b();
        if (luminance < minimumBrightness)
        {
            if (ambient.r() == 0.f && ambient.g() == 0.f && ambient.b() == 0.f)
                ambient = osg::Vec4f(minimumBrightness, minimumBrightness, minimumBrightness, ambient.a());
            else
                ambient *= minimumBrightness / luminance;
        }
        return ambient;
    }
}
