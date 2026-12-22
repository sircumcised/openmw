#include "seapacer.hpp"

#include <algorithm>
#include <cmath>

namespace Rtx
{
    namespace
    {
        /// The most a step multiplies or divides a figure by.
        constexpr float sStepMost = 1.1f;

        /// The most the asked figure is multiplied or divided by between two calls without it being a jump.
        constexpr float sJumpPast = 1.25f;

        /// How near the asked figure is near enough, as a share of the held one.
        constexpr float sNear = 0.01f;

        /// The least the water's clock moves between two steps.
        constexpr double sSecondsBetween = 10.0;

        bool isNear(const float held, const float asked)
        {
            return std::abs(asked - held) <= sNear * held;
        }

        /// Whether the asked figure went from `before` to `now` by more than `sJumpPast`, either way. By a product and
        /// not a quotient, with the smaller held at nought or over, so two equal figures are never a jump.
        bool isJump(const float before, const float now)
        {
            return std::max(before, now) > std::max(std::min(before, now), 0.0f) * sJumpPast;
        }

        /// `held` moved toward `asked`, and `asked` itself where one step reaches it.
        float toward(const float held, const float asked)
        {
            return asked > held ? std::min(held * sStepMost, asked) : std::max(held / sStepMost, asked);
        }
    }

    std::optional<SeaState> SeaPacer::step(const SeaState& held, const SeaState& asked, const double seconds)
    {
        const bool jumped = !mLastAsked.has_value() || isJump(mLastAsked->mSignificantHeight, asked.mSignificantHeight)
            || isJump(mLastAsked->mPeakWavelength, asked.mPeakWavelength);
        mLastAsked = asked;

        if (isNear(held.mSignificantHeight, asked.mSignificantHeight)
            && isNear(held.mPeakWavelength, asked.mPeakWavelength))
            return std::nullopt;

        if (!jumped && mLastSeconds.has_value() && seconds >= *mLastSeconds
            && seconds - *mLastSeconds < sSecondsBetween)
            return std::nullopt;

        mLastSeconds = seconds;
        if (jumped)
            return SeaState{
                .mSignificantHeight = asked.mSignificantHeight,
                .mPeakWavelength = asked.mPeakWavelength,
                .mDepth = held.mDepth,
            };

        return SeaState{
            .mSignificantHeight = toward(held.mSignificantHeight, asked.mSignificantHeight),
            .mPeakWavelength = toward(held.mPeakWavelength, asked.mPeakWavelength),
            .mDepth = held.mDepth,
        };
    }
}
