#include "airstate.hpp"

#include <algorithm>
#include <cmath>

#include <osg/Vec3f>

namespace Rtx
{
    Shaders::NmAir describeAir(const Sky::AirState& state)
    {
        const Sky::AirState neutral{};
        return Shaders::NmAir{
            .mShaftLift = state.mShaftGain - neutral.mShaftGain,
            .mCloudDepth = state.mCloudDepth,
            .mCloudThicken = state.mCloudDensity - neutral.mCloudDensity,
            .mCloudShadow = state.mCloudShadow,
            .mDustDensity = state.mDustDensity,
            .mDustLift = state.mDustHeight - neutral.mDustHeight,

            // The neutral colour is not nought, and a state with no dust has to be.
            .mDustColour = state.mDustDensity > 0.0f ? state.mDustColour : osg::Vec3f(),
            .mMotes = state.mMotes,
            .mWetness = state.mWetness,
            .mPuddles = state.mPuddles,
            .mCloudRoll = state.mCloudRoll,
        };
    }

    float airExtinction(float record, float fogDensity, float rainHaze)
    {
        return record * std::min(fogDensity * (1.0f + 1.5f * rainHaze), 4.0f);
    }

    float cloudRollPhase(const double skySeconds)
    {
        const double period = double{ Shaders::CLOUD_ROLL_PERIOD };
        const double share = std::fmod(skySeconds, period) / period;

        // A clock that ran backwards leaves a negative remainder, and a share just under one can round up to it.
        const float phase = static_cast<float>(share < 0.0 ? share + 1.0 : share);
        return phase < 1.0f ? phase : 0.0f;
    }

    float cloudCover(const CloudCrossing& clouds, const SkyContent& sky)
    {
        if (!(sky.mShell.mTiles.x() > 0.0f))
            return 0.0f;

        const CloudSheet* const near = sky.drawable(clouds.mSheet);
        const CloudSheet* const ahead = sky.drawable(clouds.mNext);
        if (near == nullptr)
            return ahead != nullptr ? ahead->mCover * clouds.mBlend : 0.0f;
        if (ahead == nullptr)
            return near->mCover;
        return near->mCover * (1.0f - clouds.mBlend) + ahead->mCover * clouds.mBlend;
    }
}
