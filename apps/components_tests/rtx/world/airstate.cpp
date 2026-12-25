#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <string_view>

#include <gtest/gtest.h>

#include <osg/Vec2f>
#include <osg/Vec3f>

#include <components/rtx/common/index.hpp>
#include <components/rtx/shaders/nmair.h>
#include <components/rtx/world/airstate.hpp>
#include <components/rtx/world/skycontent.hpp>
#include <components/sky/airstate.hpp>

namespace Rtx
{
    namespace
    {
        using Sky::AirPatch;
        using Sky::airScalarNamed;
        using Sky::airScalarNames;
        using Sky::AirState;
        using Sky::clamped;
        using Sky::indoors;
        using Sky::patched;

        TEST(RtxAirStateTest, aFreshStateDescribesAsAllZeroBytes)
        {
            const Shaders::NmAir air = describeAir(AirState{});
            const std::array<std::byte, sizeof(Shaders::NmAir)> zero{};
            EXPECT_EQ(std::memcmp(&air, zero.data(), sizeof(air)), 0);
            EXPECT_EQ(sizeof(Shaders::NmAir), 64u);
        }

        TEST(RtxAirStateTest, clampedHoldsEveryFieldInItsRange)
        {
            AirState wild;
            wild.mFogDensity = 100.0f;
            wild.mFogLift = -3.0f;
            wild.mShaftGain = 9.0f;
            wild.mSeaHeight = 0.0f;
            wild.mSeaWavelength = 5000.0f;
            wild.mDustColour = osg::Vec3f(2.0f, -1.0f, 0.5f);
            const AirState held = clamped(wild);
            EXPECT_EQ(held.mFogDensity, 4.0f);
            EXPECT_EQ(held.mFogLift, 0.25f);
            EXPECT_EQ(held.mShaftGain, 2.0f);
            EXPECT_EQ(held.mSeaHeight, 1.0f);
            EXPECT_EQ(held.mSeaWavelength, 900.0f);
            EXPECT_EQ(held.mDustColour, osg::Vec3f(1.0f, 0.0f, 0.5f));
        }

        TEST(RtxAirStateTest, aNaNReadsAsTheNeutralValue)
        {
            AirState broken;
            broken.mFogDensity = std::numeric_limits<float>::quiet_NaN();
            broken.mWetness = std::numeric_limits<float>::quiet_NaN();
            EXPECT_EQ(clamped(broken), AirState{});
        }

        TEST(RtxAirStateTest, aNaNColourChannelReadsAsThatChannelsNeutralValue)
        {
            AirState broken;
            broken.mDustColour = osg::Vec3f(0.1f, std::numeric_limits<float>::quiet_NaN(), 0.9f);
            EXPECT_EQ(clamped(broken).mDustColour, osg::Vec3f(0.1f, 0.42f, 0.9f));
        }

        TEST(RtxAirStateTest, anInfinityLandsOnTheEndOfTheRange)
        {
            AirState wild;
            wild.mFogDensity = std::numeric_limits<float>::infinity();
            wild.mFogLift = -std::numeric_limits<float>::infinity();
            const AirState held = clamped(wild);
            EXPECT_EQ(held.mFogDensity, 4.0f);
            EXPECT_EQ(held.mFogLift, 0.25f);
        }

        /// A negative nought compares equal to nought and is not zero bytes, which is what neutral means to
        /// the frame's block.
        TEST(RtxAirStateTest, aNegativeNoughtIsHeldAsZeroBytes)
        {
            AirState state;
            state.mWetness = -0.0f;
            const Shaders::NmAir air = describeAir(clamped(state));
            const std::array<std::byte, sizeof(Shaders::NmAir)> zero{};
            EXPECT_EQ(std::memcmp(&air, zero.data(), sizeof(air)), 0);
        }

        TEST(RtxAirStateTest, everyLuaNameNamesAField)
        {
            EXPECT_EQ(airScalarNames().size(), 15u);
            for (const std::string_view name : airScalarNames())
                EXPECT_TRUE(airScalarNamed(name).has_value()) << name;
            EXPECT_FALSE(airScalarNamed("dustColour").has_value());
            EXPECT_FALSE(airScalarNamed("fogdensity").has_value());
        }

        TEST(RtxAirStateTest, aLuaNameNamesItsOwnField)
        {
            EXPECT_TRUE(airScalarNamed("wetness") == &AirState::mWetness);
            EXPECT_TRUE(airScalarNamed("fogDensity") == &AirState::mFogDensity);
            EXPECT_TRUE(airScalarNamed("seaWavelength") == &AirState::mSeaWavelength);
        }

        TEST(RtxAirStateTest, aPatchChangesOnlyWhatItNamesAndIsClamped)
        {
            const AirState next = patched(AirState{}, AirPatch{ .mScalars = { { &AirState::mWetness, 7.0f } } });
            AirState expected;
            expected.mWetness = 1.0f;
            EXPECT_EQ(next, expected);
        }

        TEST(RtxAirStateTest, indoorsKeepsFogDustMotesAndTheSeaAndDropsTheRest)
        {
            AirState set;
            set.mFogDensity = 2.0f;
            set.mDustDensity = 1.0f;
            set.mMotes = 0.5f;
            set.mCloudDepth = 1.0f;
            set.mCloudDensity = 3.0f;
            set.mCloudShadow = 1.0f;
            set.mCloudRoll = 1.0f;
            set.mSeaHeight = 30.0f;
            set.mSeaWavelength = 800.0f;
            set.mWetness = 1.0f;
            set.mPuddles = 0.6f;
            AirState expected;
            expected.mFogDensity = 2.0f;
            expected.mDustDensity = 1.0f;
            expected.mMotes = 0.5f;
            expected.mSeaHeight = 30.0f;
            expected.mSeaWavelength = 800.0f;
            EXPECT_EQ(indoors(set), expected);
        }

        TEST(RtxAirStateTest, theRollIsClampedAndNamed)
        {
            AirState wild;
            wild.mCloudRoll = 3.0f;
            EXPECT_EQ(clamped(wild).mCloudRoll, 1.0f);
            wild.mCloudRoll = -1.0f;
            EXPECT_EQ(clamped(wild).mCloudRoll, 0.0f);
            wild.mCloudRoll = std::numeric_limits<float>::quiet_NaN();
            EXPECT_EQ(clamped(wild).mCloudRoll, 0.0f);
            EXPECT_TRUE(airScalarNamed("cloudRoll") == &AirState::mCloudRoll);

            AirState set;
            set.mCloudRoll = 0.5f;
            EXPECT_EQ(describeAir(set).mCloudRoll, 0.5f);
            EXPECT_EQ(describeAir(set).mCloudRollPhase, 0.0f);
        }

        /// A roll of nought is the sheet where the weather laid it, to the bit.
        TEST(RtxAirStateTest, aStillSkyDoesNotRoll)
        {
            for (const float phase : { 0.0f, 0.25f, 0.9f })
                EXPECT_EQ(Shaders::cloudRollShift(osg::Vec2f(0.3f, 0.7f), phase, 0.0f), osg::Vec2f(0.0f, 0.0f));
        }

        TEST(RtxAirStateTest, theRollNeverPassesItsBound)
        {
            float most = 0.0f;
            for (int across = 0; across < 8; ++across)
                for (int along = 0; along < 8; ++along)
                    for (int moment = 0; moment < 16; ++moment)
                    {
                        const osg::Vec2f uv(static_cast<float>(across) / 8.0f, static_cast<float>(along) / 8.0f);
                        const osg::Vec2f shift
                            = Shaders::cloudRollShift(uv, static_cast<float>(moment) / 16.0f, 1.0f);
                        EXPECT_LE(shift.length(), Shaders::CLOUD_ROLL_MOST * 1.0001f);
                        most = std::max(most, shift.length());
                    }

            // And it does move: a roll that came to nothing everywhere would pass the bound too.
            EXPECT_GT(most, 300.0f);

            // Half the roll is half the shift.
            const osg::Vec2f uv(0.3f, 0.7f);
            const osg::Vec2f whole = Shaders::cloudRollShift(uv, 0.1f, 1.0f);
            const osg::Vec2f half = Shaders::cloudRollShift(uv, 0.1f, 0.5f);
            EXPECT_NEAR(half.x(), 0.5f * whole.x(), 1.0e-3f);
            EXPECT_NEAR(half.y(), 0.5f * whole.y(), 1.0e-3f);
        }

        /// The phase wraps at one and the sheet's coordinates wrap by whole tiles, and neither may show.
        TEST(RtxAirStateTest, theRollClosesOnItsPeriodAndItsTile)
        {
            const osg::Vec2f uv(0.3f, 0.7f);
            const osg::Vec2f start = Shaders::cloudRollShift(uv, 0.0f, 1.0f);
            for (const osg::Vec2f& same : { Shaders::cloudRollShift(uv, 1.0f, 1.0f),
                     Shaders::cloudRollShift(uv + osg::Vec2f(1.0f, 0.0f), 0.0f, 1.0f),
                     Shaders::cloudRollShift(uv + osg::Vec2f(0.0f, 1.0f), 0.0f, 1.0f) })
            {
                EXPECT_NEAR(same.x(), start.x(), 0.05f);
                EXPECT_NEAR(same.y(), start.y(), 0.05f);
            }
        }

        TEST(RtxAirStateTest, thePhaseIsAShareOfThePeriod)
        {
            EXPECT_EQ(cloudRollPhase(0.0), 0.0f);
            EXPECT_NEAR(cloudRollPhase(60.0), 0.25f, 1.0e-6f);
            EXPECT_NEAR(cloudRollPhase(240.0 * 1000.0 + 120.0), 0.5f, 1.0e-6f);
            for (const double seconds : { 239.9999999999, 240.0, 1.0e9 + 0.123, -1.0 })
            {
                EXPECT_GE(cloudRollPhase(seconds), 0.0f) << seconds;
                EXPECT_LT(cloudRollPhase(seconds), 1.0f) << seconds;
            }
        }

        TEST(RtxAirStateTest, theAirIsNeverMoreThanFourTimesTheRecord)
        {
            EXPECT_FLOAT_EQ(airExtinction(1.0e-4f, 1.0f, 0.0f), 1.0e-4f);
            EXPECT_FLOAT_EQ(airExtinction(1.0e-4f, 2.0f, 0.0f), 2.0e-4f);
            EXPECT_FLOAT_EQ(airExtinction(1.0e-4f, 1.0f, 1.0f), 2.5e-4f);
            EXPECT_FLOAT_EQ(airExtinction(1.0e-4f, 4.0f, 1.0f), 4.0e-4f);
        }

        TEST(RtxAirStateTest, describedFieldsAreOffsetsFromNeutral)
        {
            AirState set;
            set.mShaftGain = 1.5f;
            set.mCloudDensity = 2.0f;
            set.mDustHeight = 8.0f;
            set.mDustDensity = 1.0f;
            const Shaders::NmAir air = describeAir(set);
            EXPECT_FLOAT_EQ(air.mShaftLift, 0.5f);
            EXPECT_FLOAT_EQ(air.mCloudThicken, 1.0f);
            EXPECT_FLOAT_EQ(air.mDustLift, 4.0f);
            EXPECT_FLOAT_EQ(air.mDustColour.x(), 0.55f);
        }

        TEST(RtxAirStateTest, fieldsNeutralAtNoughtAreDescribedAsTheyAre)
        {
            AirState set;
            set.mCloudDepth = 0.1f;
            set.mCloudShadow = 0.2f;
            set.mMotes = 0.3f;
            set.mWetness = 0.4f;
            set.mPuddles = 0.5f;
            const Shaders::NmAir air = describeAir(set);
            EXPECT_EQ(air.mCloudDepth, 0.1f);
            EXPECT_EQ(air.mCloudShadow, 0.2f);
            EXPECT_EQ(air.mMotes, 0.3f);
            EXPECT_EQ(air.mWetness, 0.4f);
            EXPECT_EQ(air.mPuddles, 0.5f);
        }

        /// The mean of the shade over a sheet of `texels`, each an alpha and a luminance, whose mean and cover are
        /// taken as `CloudSheet` holds them.
        float meanShade(std::span<const std::array<float, 2>> texels)
        {
            const float share = 1.0f / static_cast<float>(texels.size());
            float cover = 0.0f;
            float light = 0.0f;
            for (const auto& [alpha, luminance] : texels)
            {
                cover += alpha * share;
                light += alpha * luminance * share;
            }

            const float mean = light / cover;
            float shade = 0.0f;
            for (const auto& [alpha, luminance] : texels)
                shade += Shaders::cloudShadeOf(alpha * luminance / mean, cover, 1.0f) * share;
            return shade;
        }

        /// The mean of `alpha * luminance / mean` over a sheet is its mean alpha, so the shade averages one: under
        /// broken cloud, and under a lid that covers the whole sky. Neither sheet holds a texel past 4/3 of the
        /// mean, where the passing light stops at nought.
        TEST(RtxAirStateTest, theCloudShadeKeepsTheMeanLight)
        {
            std::array<std::array<float, 2>, 16> broken{};
            std::array<std::array<float, 2>, 16> lid{};
            for (std::size_t i = 0; i < broken.size(); ++i)
            {
                broken[i] = { 0.25f * static_cast<float>(i % 4), 0.5f + 0.02f * static_cast<float>(i) };
                lid[i] = { 1.0f, 0.24f + 0.004f * static_cast<float>(i) };
            }
            EXPECT_NEAR(meanShade(broken), 1.0f, 1.0e-5f);
            EXPECT_NEAR(meanShade(lid), 1.0f, 1.0e-5f);
        }

        TEST(RtxAirStateTest, theCloudShadeStaysBetweenDarkAndTwice)
        {
            EXPECT_EQ(Shaders::cloudShadeOf(0.0f, 0.0f, 1.0f), 1.0f) << "a blank sheet shades nothing";
            EXPECT_EQ(Shaders::cloudShadeOf(0.7f, 0.3f, 0.0f), 1.0f) << "no share is no shade";
            EXPECT_EQ(Shaders::cloudShadeOf(5.0f, 0.5f, 1.0f), 0.0f) << "past the whole it is dark and not negative";
            EXPECT_EQ(Shaders::cloudShadeOf(0.0f, 1.0f, 1.0f), 2.0f) << "a hole in a lid is held at twice";

            // A quarter passes against the mean's 0.625, which is 0.4, and half the share stands half way to one.
            EXPECT_NEAR(Shaders::cloudShadeOf(1.0f, 0.5f, 0.5f), 0.7f, 1.0e-6f);
        }

        /// Every point on one line toward the sun meets one point of the deck, so a beam is parallel to the sun.
        TEST(RtxAirStateTest, aBeamStandsAlongTheSun)
        {
            const osg::Vec3f sun(0.6f, 0.0f, 0.8f);
            const osg::Vec3f low(100.0f, 50.0f, 0.0f);
            const osg::Vec3f high = low + sun * 1000.0f;
            const osg::Vec2f fromLow = Shaders::cloudShadeCrossing(low, sun, 35000.0f - low.z());
            const osg::Vec2f fromHigh = Shaders::cloudShadeCrossing(high, sun, 35000.0f - high.z());
            EXPECT_NEAR(fromLow.x(), 100.0f + 0.75f * 35000.0f, 0.05f);
            EXPECT_NEAR(fromLow.x(), fromHigh.x(), 0.05f);
            EXPECT_EQ(fromLow.y(), 50.0f);

            // A sun on the rim runs six heights and no further.
            const osg::Vec3f rim(0.9999f, 0.0f, 0.01f);
            EXPECT_NEAR(Shaders::cloudShadeCrossing(osg::Vec3f(), rim, 1000.0f).x(), 5999.4f, 0.1f);
        }

        /// The four cases of the deck itself (`describeClouds`): both sheets cross, either stands alone, or none.
        TEST(RtxAirStateTest, theCoverFollowsTheDeck)
        {
            SkyContent sky;
            sky.mSheets.push_back(
                CloudSheet{ .mName = "a", .mTexture = TextureIndex(3), .mMean = 0.4f, .mCover = 0.8f });
            sky.mSheets.push_back(
                CloudSheet{ .mName = "b", .mTexture = TextureIndex(5), .mMean = 0.2f, .mCover = 0.4f });
            sky.mSheets.push_back(CloudSheet{ .mName = "lost", .mTexture = sNoRow, .mMean = 0.2f, .mCover = 0.9f });
            sky.mShell.mTiles = osg::Vec2f(0.75f, -0.75f);

            const auto cover = [&](std::uint32_t sheet, std::uint32_t next, float blend) {
                return cloudCover(CloudCrossing{ .mSheet = sheet, .mNext = next, .mBlend = blend }, sky);
            };
            EXPECT_NEAR(cover(0, 1, 0.25f), 0.7f, 1.0e-6f);
            EXPECT_NEAR(cover(0, sNoSheet, 0.25f), 0.8f, 1.0e-6f);
            EXPECT_NEAR(cover(sNoSheet, 1, 0.25f), 0.1f, 1.0e-6f);
            EXPECT_EQ(cover(sNoSheet, sNoSheet, 0.25f), 0.0f);
            EXPECT_EQ(cover(2, 2, 0.0f), 0.0f) << "a sheet that did not open covers nothing";

            sky.mShell.mTiles = osg::Vec2f();
            EXPECT_EQ(cover(0, 1, 0.25f), 0.0f) << "a mesh that gave up no shape is no deck";
        }

        /// What `cloudSlab` (`nmslab.glsl`) makes of one column that no noise and no sun touches: its cover, and the
        /// share of the light it shows.
        osg::Vec2f marchStill(float cover, float thickness, int steps)
        {
            const float top = Shaders::cloudTop(cover, thickness, 0.0f, 1.0f);
            const float column = Shaders::cloudColumnDepth(cover, 0.0f, 1.0f);
            const float count = static_cast<float>(steps);

            float through = 1.0f;
            float light = 0.0f;
            for (int step = 0; step < steps && through > Shaders::CLOUD_SLAB_DONE; ++step)
            {
                const float at = static_cast<float>(step);
                const float under = Shaders::cloudColumnShare(at / count / top);
                const float over = Shaders::cloudColumnShare((at + 1.0f) / count / top);
                const float left = through * std::exp2(-column * (over - under));
                light += (through - left) * Shaders::cloudLight(thickness, 0.5f * (under + over), column, 0.0f, 1.0f);
                through = left;
            }

            const float held = 1.0f - through;
            return osg::Vec2f(Shaders::cloudSlabCover(held, cover), light / held);
        }

        /// A still column gives back the sheet's own cover and thickness, however many steps it is cut into.
        TEST(RtxAirStateTest, aStillColumnIsTheFlatSheet)
        {
            for (const int steps : { 6, 24 })
                for (const float cover : { 0.02f, 0.3f, 0.571f, 0.9f, 1.0f })
                    for (const float thickness : { 0.0f, 0.25f, 0.5f, 0.7f })
                    {
                        const osg::Vec2f seen = marchStill(cover, thickness, steps);
                        EXPECT_NEAR(seen.x(), cover, 1.0e-5f) << steps << " steps, thickness " << thickness;
                        EXPECT_NEAR(seen.y(), thickness, 0.015f) << steps << " steps, cover " << cover;
                    }
        }

        /// The slab grows out of the painted deck, so a weather that turns the depth on makes no step.
        TEST(RtxAirStateTest, aSlabOfNoDepthIsTheFlatSheet)
        {
            EXPECT_EQ(Shaders::cloudWornCover(0.4f, 0.3f, 0.0f), 0.4f);
            EXPECT_EQ(Shaders::cloudTop(0.4f, 0.5f, 0.3f, 0.0f), Shaders::cloudTop(0.4f, 0.5f, 0.0f, 0.0f));
            EXPECT_EQ(Shaders::cloudLight(0.4f, 0.9f, 2.0f, 0.0f, 0.0f), 0.4f);
            EXPECT_EQ(Shaders::cloudColumnDepth(0.4f, 3.0f, 0.0f), Shaders::cloudColumnDepth(0.4f, 0.0f, 0.0f))
                << "a density the script asks for comes in with the depth";
        }

        /// A cloud is lighter toward its top, and the wear takes a little more than it gives.
        TEST(RtxAirStateTest, aCloudIsLightestAtItsTop)
        {
            const float low = Shaders::cloudLight(0.4f, 0.1f, 2.0f, 0.0f, 1.0f);
            EXPECT_GT(Shaders::cloudLight(0.4f, 0.9f, 2.0f, 0.0f, 1.0f), low);
            EXPECT_LT(Shaders::cloudWornCover(0.5f, 0.0f, 1.0f), 0.5f);
        }

        TEST(RtxAirStateTest, wearLeavesClearAndClosedSkyAlone)
        {
            for (const float field : { -0.5f, 0.0f, 0.5f })
            {
                EXPECT_EQ(Shaders::cloudWornCover(0.0f, field, 1.0f), 0.0f);
                EXPECT_EQ(Shaders::cloudWornCover(1.0f, field, 1.0f), 1.0f);
            }
        }

        /// One per cent of the sun's disc is still a white disc, so a sheet with no gap leaves nothing.
        TEST(RtxAirStateTest, aClosedSheetHidesWhatIsBehindIt)
        {
            EXPECT_EQ(Shaders::cloudSlabCover(0.9f, 1.0f), 1.0f);
            for (int i = 0; i <= 100; ++i)
            {
                const float alpha = static_cast<float>(i) / 100.0f;
                EXPECT_NEAR(Shaders::cloudSlabCover(alpha * Shaders::CLOUD_SLAB_CLOSE, alpha), alpha, 1.0e-3f);
            }
        }

        TEST(RtxAirStateTest, theColumnStaysFinite)
        {
            EXPECT_NEAR(Shaders::cloudColumnDepth(1.0f, 3.0f, 1.0f), 22.576f, 0.01f);
            EXPECT_EQ(Shaders::cloudColumnDepth(0.0f, 3.0f, 1.0f), 0.0f);
            EXPECT_EQ(Shaders::cloudSeenShare(0.0f), 0.5f);
            EXPECT_NEAR(Shaders::cloudSeenShare(0.0720f), Shaders::cloudSeenShare(0.0723f), 1.0e-3f);
            EXPECT_GE(Shaders::cloudTop(0.0f, 0.0f, -0.5f, 1.0f), 0.05f);
            EXPECT_EQ(Shaders::cloudLight(1.0f, 1.0f, 5.6f, 0.9f, 1.0f), 1.0f);
            EXPECT_EQ(Shaders::cloudLight(0.0f, 0.0f, 5.6f, -0.9f, 1.0f), 0.0f);
        }
    }
}
