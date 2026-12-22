#include "airstate.hpp"

#include <algorithm>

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
        };
    }

    float airExtinction(float record, float fogDensity, float rainHaze)
    {
        return record * std::min(fogDensity * (1.0f + 1.5f * rainHaze), 4.0f);
    }
}
