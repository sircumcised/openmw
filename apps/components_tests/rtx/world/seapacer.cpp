#include <cstdint>
#include <optional>

#include <gtest/gtest.h>

#include <components/rtx/world/seapacer.hpp>
#include <components/rtx/world/wavespectrum.hpp>

namespace Rtx
{
    namespace
    {
        TEST(RtxSeaPacerTest, aSeaAlreadyThereIsLeftAlone)
        {
            SeaPacer pacer;
            EXPECT_FALSE(pacer.step(SeaState{}, SeaState{}, 0.0).has_value());
        }

        TEST(RtxSeaPacerTest, oneStepMovesAtMostATenth)
        {
            SeaPacer pacer;
            const SeaState held{ .mSignificantHeight = 10.0f, .mPeakWavelength = 400.0f };
            const SeaState asked{ .mSignificantHeight = 30.0f, .mPeakWavelength = 200.0f };
            const std::optional<SeaState> next = pacer.step(held, asked, 0.0);
            ASSERT_TRUE(next.has_value());
            EXPECT_FLOAT_EQ(next->mSignificantHeight, 11.0f);
            EXPECT_NEAR(next->mPeakWavelength, 400.0f / 1.1f, 1.0e-3f);
            EXPECT_EQ(next->mDepth, held.mDepth);
        }

        TEST(RtxSeaPacerTest, noSecondStepWithinTenSeconds)
        {
            SeaPacer pacer;
            const SeaState held{ .mSignificantHeight = 10.0f };
            const SeaState asked{ .mSignificantHeight = 30.0f };
            ASSERT_TRUE(pacer.step(held, asked, 100.0).has_value());
            EXPECT_FALSE(pacer.step(held, asked, 109.9).has_value());
            EXPECT_TRUE(pacer.step(held, asked, 110.0).has_value());
        }

        TEST(RtxSeaPacerTest, calmToStormArrivesInTwentyFiveSteps)
        {
            SeaPacer pacer;
            SeaState held{ .mSignificantHeight = 3.0f };
            const SeaState asked{ .mSignificantHeight = 30.0f };
            std::uint32_t steps = 0;
            for (double seconds = 0.0; seconds < 1000.0; seconds += 10.0)
                if (const std::optional<SeaState> next = pacer.step(held, asked, seconds))
                {
                    held = *next;
                    ++steps;
                }
            EXPECT_EQ(steps, 25u);
            EXPECT_FLOAT_EQ(held.mSignificantHeight, 30.0f);
        }

        TEST(RtxSeaPacerTest, aClockThatRanBackwardsStepsAtOnce)
        {
            SeaPacer pacer;
            const SeaState held{ .mSignificantHeight = 10.0f };
            const SeaState asked{ .mSignificantHeight = 30.0f };
            ASSERT_TRUE(pacer.step(held, asked, 500.0).has_value());
            EXPECT_TRUE(pacer.step(held, asked, 3.0).has_value());
        }
    }
}
