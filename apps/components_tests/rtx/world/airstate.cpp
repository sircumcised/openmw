#include <array>
#include <cstddef>
#include <cstring>
#include <limits>
#include <string_view>

#include <gtest/gtest.h>

#include <osg/Vec3f>

#include <components/rtx/shaders/nmair.h>
#include <components/rtx/world/airstate.hpp>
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
            EXPECT_EQ(sizeof(Shaders::NmAir), 48u);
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
            EXPECT_EQ(airScalarNames().size(), 14u);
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
    }
}
