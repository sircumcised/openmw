#include "seapacer.hpp"

#include <algorithm>
#include <cmath>

namespace Rtx
{
    namespace
    {
        /// The most a step multiplies or divides a figure by.
        constexpr float sStepMost = 1.1f;

        /// How near the asked figure is near enough, as a share of the held one.
        constexpr float sNear = 0.01f;

        /// The least the water's clock moves between two steps.
        constexpr double sSecondsBetween = 10.0;

        bool isNear(const float held, const float asked)
        {
            return std::abs(asked - held) <= sNear * held;
        }

        /// `held` moved toward `asked`, and `asked` itself where one step reaches it.
        float toward(const float held, const float asked)
        {
            return asked > held ? std::min(held * sStepMost, asked) : std::max(held / sStepMost, asked);
        }
    }

    std::optional<SeaState> SeaPacer::step(const SeaState& held, const SeaState& asked, const double seconds)
    {
        if (isNear(held.mSignificantHeight, asked.mSignificantHeight)
            && isNear(held.mPeakWavelength, asked.mPeakWavelength))
            return std::nullopt;

        if (mLastSeconds.has_value() && seconds >= *mLastSeconds && seconds - *mLastSeconds < sSecondsBetween)
            return std::nullopt;

        mLastSeconds = seconds;
        return SeaState{
            .mSignificantHeight = toward(held.mSignificantHeight, asked.mSignificantHeight),
            .mPeakWavelength = toward(held.mPeakWavelength, asked.mPeakWavelength),
            .mDepth = held.mDepth,
        };
    }
}
