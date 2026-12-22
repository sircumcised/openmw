#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

#include <gtest/gtest.h>

#include <components/rtx/world/seapacer.hpp>
#include <components/rtx/world/wavespectrum.hpp>

namespace Rtx
{
    namespace
    {
        /// Asks `pacer` for every sea from `from` to `to`, a factor of 1.2 a call, each with that sea already drawn: it
        /// returns nothing, and `to` is then no jump from what was last asked.
        void ramp(SeaPacer& pacer, const SeaState& from, const SeaState& to)
        {
            const auto nearer = [](const float at, const float end) {
                return end > at ? std::min(at * 1.2f, end) : std::max(at / 1.2f, end);
            };

            SeaState asked = from;
            ASSERT_FALSE(pacer.step(asked, asked, 0.0).has_value());
            while (asked.mSignificantHeight != to.mSignificantHeight || asked.mPeakWavelength != to.mPeakWavelength)
            {
                asked.mSignificantHeight = nearer(asked.mSignificantHeight, to.mSignificantHeight);
                asked.mPeakWavelength = nearer(asked.mPeakWavelength, to.mPeakWavelength);
                ASSERT_FALSE(pacer.step(asked, asked, 0.0).has_value());
            }
        }

        TEST(RtxSeaPacerTest, aSeaAlreadyThereIsLeftAlone)
        {
            SeaPacer pacer;
            EXPECT_FALSE(pacer.step(SeaState{}, SeaState{}, 0.0).has_value());
        }

        TEST(RtxSeaPacerTest, aDifferenceWithinOnePercentIsLeftAlone)
        {
            SeaPacer pacer;
            const SeaState held{ .mSignificantHeight = 10.0f };
            const SeaState asked{ .mSignificantHeight = 10.05f };
            EXPECT_FALSE(pacer.step(held, asked, 0.0).has_value()) << "on the first call";
            EXPECT_FALSE(pacer.step(held, asked, 20.0).has_value()) << "on a paced one";
        }

        TEST(RtxSeaPacerTest, theFirstCallLandsOnTheAskedSea)
        {
            SeaPacer pacer;
            const SeaState held{ .mSignificantHeight = 3.0f, .mPeakWavelength = 420.0f, .mDepth = 300.0f };
            const SeaState asked{ .mSignificantHeight = 30.0f, .mPeakWavelength = 800.0f, .mDepth = 100.0f };
            const std::optional<SeaState> next = pacer.step(held, asked, 0.0);
            ASSERT_TRUE(next.has_value());
            EXPECT_EQ(next->mSignificantHeight, 30.0f);
            EXPECT_EQ(next->mPeakWavelength, 800.0f);
            EXPECT_EQ(next->mDepth, 300.0f);
        }

        TEST(RtxSeaPacerTest, aJumpInWhatIsAskedLandsAtOnce)
        {
            const SeaState held{ .mSignificantHeight = 10.0f, .mPeakWavelength = 400.0f };
            const std::array<SeaState, 4> jumps{
                SeaState{ .mSignificantHeight = 30.0f, .mPeakWavelength = 400.0f },
                SeaState{ .mSignificantHeight = 3.0f, .mPeakWavelength = 400.0f },
                SeaState{ .mSignificantHeight = 10.0f, .mPeakWavelength = 800.0f },
                SeaState{ .mSignificantHeight = 10.0f, .mPeakWavelength = 200.0f },
            };
            for (const SeaState& asked : jumps)
            {
                SeaPacer pacer;
                ASSERT_FALSE(pacer.step(held, held, 100.0).has_value());
                const std::optional<SeaState> next = pacer.step(held, asked, 100.1);
                ASSERT_TRUE(next.has_value());
                EXPECT_EQ(next->mSignificantHeight, asked.mSignificantHeight);
                EXPECT_EQ(next->mPeakWavelength, asked.mPeakWavelength);
            }
        }

        TEST(RtxSeaPacerTest, aJumpLandsWithinTenSecondsOfAStep)
        {
            SeaPacer pacer;
            const SeaState held{ .mSignificantHeight = 10.0f };
            const SeaState storm{ .mSignificantHeight = 30.0f };
            ramp(pacer, held, storm);
            const std::optional<SeaState> stepped = pacer.step(held, storm, 100.0);
            ASSERT_TRUE(stepped.has_value());
            EXPECT_FLOAT_EQ(stepped->mSignificantHeight, 11.0f);

            const std::optional<SeaState> landed = pacer.step(*stepped, SeaState{ .mSignificantHeight = 3.0f }, 100.1);
            ASSERT_TRUE(landed.has_value());
            EXPECT_EQ(landed->mSignificantHeight, 3.0f);
        }

        /// The state is neutral in the first frame after a load, and the script's own in one soon after.
        TEST(RtxSeaPacerTest, aLoadLandsTwiceAndIsThenPaced)
        {
            SeaPacer pacer;
            const SeaState storm{ .mSignificantHeight = 30.0f, .mPeakWavelength = 800.0f };
            ASSERT_FALSE(pacer.step(storm, storm, 500.0).has_value());

            const std::optional<SeaState> neutral = pacer.step(storm, SeaState{}, 500.1);
            ASSERT_TRUE(neutral.has_value());
            EXPECT_EQ(*neutral, SeaState{});

            const SeaState loaded{ .mSignificantHeight = 20.0f, .mPeakWavelength = 600.0f };
            const std::optional<SeaState> landed = pacer.step(*neutral, loaded, 500.2);
            ASSERT_TRUE(landed.has_value());
            EXPECT_EQ(*landed, loaded);

            const SeaState rising{ .mSignificantHeight = 24.0f, .mPeakWavelength = 600.0f };
            EXPECT_FALSE(pacer.step(*landed, rising, 500.3).has_value());
            const std::optional<SeaState> paced = pacer.step(*landed, rising, 511.0);
            ASSERT_TRUE(paced.has_value());
            EXPECT_FLOAT_EQ(paced->mSignificantHeight, 22.0f);
        }

        TEST(RtxSeaPacerTest, aChangeOfAQuarterIsStillPaced)
        {
            SeaPacer pacer;
            const SeaState held{ .mSignificantHeight = 10.0f };
            ASSERT_FALSE(pacer.step(held, held, 0.0).has_value());
            const std::optional<SeaState> next = pacer.step(held, SeaState{ .mSignificantHeight = 12.5f }, 0.1);
            ASSERT_TRUE(next.has_value());
            EXPECT_FLOAT_EQ(next->mSignificantHeight, 11.0f);
        }

        /// Under what the air's state is held to, where a quotient of the two asked figures would be none.
        TEST(RtxSeaPacerTest, aFlatSeaIsAJumpOnce)
        {
            SeaPacer pacer;
            const SeaState held{ .mSignificantHeight = 10.0f };
            const SeaState flat{ .mSignificantHeight = 0.0f };
            ASSERT_FALSE(pacer.step(held, held, 0.0).has_value());
            const std::optional<SeaState> next = pacer.step(held, flat, 0.1);
            ASSERT_TRUE(next.has_value());
            EXPECT_EQ(next->mSignificantHeight, 0.0f);
            EXPECT_FALSE(pacer.step(held, flat, 0.2).has_value()) << "asked again is no second jump";
        }

        TEST(RtxSeaPacerTest, oneStepMovesAtMostATenth)
        {
            SeaPacer pacer;
            const SeaState held{ .mSignificantHeight = 10.0f, .mPeakWavelength = 400.0f, .mDepth = 300.0f };
            const SeaState asked{ .mSignificantHeight = 30.0f, .mPeakWavelength = 200.0f, .mDepth = 100.0f };
            ramp(pacer, held, asked);
            const std::optional<SeaState> next = pacer.step(held, asked, 0.0);
            ASSERT_TRUE(next.has_value());
            EXPECT_FLOAT_EQ(next->mSignificantHeight, 11.0f);
            EXPECT_NEAR(next->mPeakWavelength, 400.0f / 1.1f, 1.0e-3f);
            EXPECT_EQ(next->mDepth, 300.0f);
        }

        TEST(RtxSeaPacerTest, aWavelengthAloneIsPacedToo)
        {
            SeaPacer pacer;
            const SeaState held{ .mSignificantHeight = 10.0f, .mPeakWavelength = 400.0f };
            const SeaState asked{ .mSignificantHeight = 10.0f, .mPeakWavelength = 800.0f };
            ramp(pacer, held, asked);
            const std::optional<SeaState> next = pacer.step(held, asked, 0.0);
            ASSERT_TRUE(next.has_value());
            EXPECT_EQ(next->mSignificantHeight, 10.0f);
            EXPECT_FLOAT_EQ(next->mPeakWavelength, 440.0f);
        }

        TEST(RtxSeaPacerTest, noSecondStepWithinTenSeconds)
        {
            SeaPacer pacer;
            const SeaState held{ .mSignificantHeight = 10.0f };
            const SeaState asked{ .mSignificantHeight = 30.0f };
            ramp(pacer, held, asked);
            ASSERT_TRUE(pacer.step(held, asked, 100.0).has_value());
            EXPECT_FALSE(pacer.step(held, asked, 109.9).has_value());
            EXPECT_TRUE(pacer.step(held, asked, 110.0).has_value());
        }

        TEST(RtxSeaPacerTest, calmToStormArrivesInTwentyFiveSteps)
        {
            SeaPacer pacer;
            SeaState held{ .mSignificantHeight = 3.0f };
            const SeaState asked{ .mSignificantHeight = 30.0f };
            ramp(pacer, held, asked);
            std::uint32_t steps = 0;
            for (double seconds = 0.0; seconds < 1000.0; seconds += 10.0)
                if (const std::optional<SeaState> next = pacer.step(held, asked, seconds))
                {
                    held = *next;
                    ++steps;
                }
            EXPECT_EQ(steps, 25u);
            EXPECT_EQ(held.mSignificantHeight, 30.0f);
        }

        TEST(RtxSeaPacerTest, aClockThatRanBackwardsStepsAtOnce)
        {
            SeaPacer pacer;
            const SeaState held{ .mSignificantHeight = 10.0f };
            const SeaState asked{ .mSignificantHeight = 30.0f };
            ramp(pacer, held, asked);
            ASSERT_TRUE(pacer.step(held, asked, 500.0).has_value());
            const std::optional<SeaState> next = pacer.step(held, asked, 3.0);
            ASSERT_TRUE(next.has_value());
            EXPECT_FLOAT_EQ(next->mSignificantHeight, 11.0f);
        }
    }
}
