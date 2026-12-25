#include "airstate.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace Sky
{
    namespace
    {
        /// A scalar field: what Lua calls it, where it is, and the range it is held to.
        struct AirScalar
        {
            std::string_view mName;
            float AirState::* mField;
            float mLow;
            float mHigh;
        };

        constexpr std::array sScalars{
            AirScalar{ "fogDensity", &AirState::mFogDensity, 0.25f, 4.0f },
            AirScalar{ "fogLift", &AirState::mFogLift, 0.25f, 4.0f },
            AirScalar{ "fogEven", &AirState::mFogEven, 0.0f, 1.0f },
            AirScalar{ "shaftGain", &AirState::mShaftGain, 0.5f, 2.0f },
            AirScalar{ "cloudDepth", &AirState::mCloudDepth, 0.0f, 1.0f },
            AirScalar{ "cloudDensity", &AirState::mCloudDensity, 0.25f, 4.0f },
            AirScalar{ "cloudShadow", &AirState::mCloudShadow, 0.0f, 1.0f },
            AirScalar{ "cloudRoll", &AirState::mCloudRoll, 0.0f, 1.0f },
            AirScalar{ "dustDensity", &AirState::mDustDensity, 0.0f, 4.0f },
            AirScalar{ "dustHeight", &AirState::mDustHeight, 0.5f, 16.0f },
            AirScalar{ "motes", &AirState::mMotes, 0.0f, 1.0f },
            AirScalar{ "seaHeight", &AirState::mSeaHeight, 1.0f, 40.0f },
            AirScalar{ "seaWavelength", &AirState::mSeaWavelength, 150.0f, 900.0f },
            AirScalar{ "wetness", &AirState::mWetness, 0.0f, 1.0f },
            AirScalar{ "puddles", &AirState::mPuddles, 0.0f, 1.0f },
        };

        constexpr std::array<std::string_view, sScalars.size()> sNames = [] {
            std::array<std::string_view, sScalars.size()> names{};
            for (std::size_t at = 0; at < names.size(); ++at)
                names[at] = sScalars[at].mName;
            return names;
        }();

        /// `value` within `low` and `high`, or `neutral` for a NaN, which `std::clamp` would hand on. Adding
        /// nought turns a negative nought, which clamping keeps, into the zero bytes a neutral block has.
        float held(float value, float neutral, float low, float high)
        {
            return std::isnan(value) ? neutral : std::clamp(value, low, high) + 0.0f;
        }
    }

    std::span<const std::string_view> airScalarNames()
    {
        return sNames;
    }

    std::optional<float AirState::*> airScalarNamed(std::string_view name)
    {
        for (const AirScalar& scalar : sScalars)
            if (scalar.mName == name)
                return scalar.mField;
        return std::nullopt;
    }

    AirState clamped(const AirState& state)
    {
        const AirState neutral{};
        AirState result = state;
        for (const AirScalar& scalar : sScalars)
            result.*scalar.mField = held(state.*scalar.mField, neutral.*scalar.mField, scalar.mLow, scalar.mHigh);

        result.mDustColour = osg::Vec3f(held(state.mDustColour.x(), neutral.mDustColour.x(), 0.0f, 1.0f),
            held(state.mDustColour.y(), neutral.mDustColour.y(), 0.0f, 1.0f),
            held(state.mDustColour.z(), neutral.mDustColour.z(), 0.0f, 1.0f));
        return result;
    }

    AirState patched(const AirState& state, const AirPatch& patch)
    {
        AirState result = state;
        for (const auto& [field, value] : patch.mScalars)
            result.*field = value;
        if (patch.mDustColour.has_value())
            result.mDustColour = *patch.mDustColour;
        return clamped(result);
    }

    AirState indoors(const AirState& state)
    {
        const AirState neutral{};
        AirState result = state;
        result.mCloudDepth = neutral.mCloudDepth;
        result.mCloudDensity = neutral.mCloudDensity;
        result.mCloudShadow = neutral.mCloudShadow;
        result.mCloudRoll = neutral.mCloudRoll;
        result.mWetness = neutral.mWetness;
        result.mPuddles = neutral.mPuddles;
        return result;
    }
}
