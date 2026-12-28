#include <components/fallback/fallback.hpp>
#include <components/weather/fogcalc.hpp>
#include <components/weather/weathercalc.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <map>
#include <stdexcept>
#include <string>

namespace
{
    using namespace testing;

    std::map<std::string, std::string> makeFallback()
    {
        std::map<std::string, std::string> result{
            { "Weather_Sunrise_Time", "6" },
            { "Weather_Sunset_Time", "18" },
            { "Weather_Sunrise_Duration", "2" },
            { "Weather_Sunset_Duration", "2" },
        };

        for (const std::string type : { "Sky", "Fog", "Ambient", "Sun" })
        {
            result["Weather_" + type + "_Pre-Sunrise_Time"] = "0.5";
            result["Weather_" + type + "_Post-Sunrise_Time"] = "1";
            result["Weather_" + type + "_Pre-Sunset_Time"] = "1.5";
            result["Weather_" + type + "_Post-Sunset_Time"] = "0.5";
        }

        for (std::size_t i = 0; i < WeatherCalc::sNames.size(); ++i)
        {
            const std::string value = std::to_string((i + 1) * 20);
            for (const std::string type : { "Sky", "Fog", "Ambient", "Sun" })
            {
                const std::string prefix = "Weather_" + std::string(WeatherCalc::sNames[i]) + "_" + type;
                result[prefix + "_Sunrise_Color"] = value + ",0,0";
                result[prefix + "_Day_Color"] = "0," + value + ",0";
                result[prefix + "_Sunset_Color"] = "0,0," + value;
                result[prefix + "_Night_Color"] = "0,0,0";
            }
        }

        return result;
    }

    struct WeatherCalcFixture : Test
    {
        void SetUp() override
        {
            Fallback::Map::clear();
            Fallback::Map::init(makeFallback());
        }

        void TearDown() override { Fallback::Map::clear(); }
    };

    struct WeatherCalcTest : WeatherCalcFixture, WithParamInterface<int>
    {
    };

    void expectColour(const osg::Vec4f& colour, float r, float g, float b)
    {
        EXPECT_NEAR(colour.r(), r, 1e-4f);
        EXPECT_NEAR(colour.g(), g, 1e-4f);
        EXPECT_NEAR(colour.b(), b, 1e-4f);
    }

    void expectVec(const osg::Vec3f& value, const osg::Vec3f& expected)
    {
        EXPECT_NEAR(value.x(), expected.x(), 0.01f);
        EXPECT_NEAR(value.y(), expected.y(), 0.01f);
        EXPECT_NEAR(value.z(), expected.z(), 0.01f);
    }

    void expectFinite(const osg::Vec4f& colour)
    {
        for (int i = 0; i < 4; ++i)
            EXPECT_TRUE(std::isfinite(colour[i])) << "channel " << i;
    }

    constexpr osg::Vec4f WeatherCalc::State::*sColours[] = { &WeatherCalc::State::mSkyColor,
        &WeatherCalc::State::mFogColor, &WeatherCalc::State::mAmbientColor, &WeatherCalc::State::mSunColor };

    INSTANTIATE_TEST_SUITE_P(AllWeathers, WeatherCalcTest, Range(0, 10));

    TEST_P(WeatherCalcTest, coloursFollowTheEngineFormulas)
    {
        const int weather = GetParam();
        const float v = (weather + 1) * 20 / 255.f;
        for (const auto member : sColours)
        {
            const auto colour = [&](float hour) { return WeatherCalc::calculate(weather, hour).*member; };
            expectColour(colour(0), 0, 0, 0);
            expectColour(colour(6), v * 0.285714f, 0, 0); // window 5.5..9, middle 7.25
            expectColour(colour(12), 0, v, 0);
            expectColour(colour(18), 0, v * 0.25f, v * 0.75f); // window 16.5..20.5, middle 18.5
            expectColour(colour(21), 0, 0, 0);
        }
    }

    TEST_P(WeatherCalcTest, noChannelJumpsBetweenMinutes)
    {
        WeatherCalc::State previous = WeatherCalc::calculate(GetParam(), 0);
        for (int minute = 1; minute <= 1440; ++minute)
        {
            const WeatherCalc::State current = WeatherCalc::calculate(GetParam(), minute / 60.f);
            for (const auto member : sColours)
                for (int i = 0; i < 4; ++i)
                    ASSERT_LE(std::abs((current.*member)[i] - (previous.*member)[i]), 0.05f)
                        << "minute " << minute << ", channel " << i;
            previous = current;
        }
    }

    TEST_P(WeatherCalcTest, hour24EqualsHour0)
    {
        const WeatherCalc::State start = WeatherCalc::calculate(GetParam(), 0);
        const WeatherCalc::State end = WeatherCalc::calculate(GetParam(), 24);
        for (const auto member : sColours)
            EXPECT_EQ(start.*member, end.*member);
        EXPECT_EQ(start.mSunDiscColor, end.mSunDiscColor);
        EXPECT_EQ(start.mSunDirection, end.mSunDirection);
        EXPECT_EQ(start.mNightFade, end.mNightFade);
    }

    TEST_F(WeatherCalcFixture, distantFogFactorsMatchTheEngine)
    {
        const float factors[] = { 1.f, 0.9f, 0.2f, 0.7f, 0.5f, 0.5f, 0.2f, 0.2f, 0.5f, 0.16f };
        const float offsets[] = { 0.f, 0.f, 30.f, 0.f, 10.f, 20.f, 50.f, 60.f, 40.f, 70.f };
        for (int weather = 0; weather < 10; ++weather)
        {
            const WeatherCalc::State state = WeatherCalc::calculate(weather, 12);
            EXPECT_FLOAT_EQ(state.mDLFogFactor, factors[weather]) << weather;
            EXPECT_FLOAT_EQ(state.mDLFogOffset, offsets[weather]) << weather;
        }
    }

    TEST_F(WeatherCalcFixture, sunAtNoonOrbit)
    {
        expectVec(WeatherCalc::calculate(0, 13).mSunDirection, osg::Vec3f(0, 75, -100));
        expectVec(WeatherCalc::calculate(0, 6).mSunDirection, osg::Vec3f(-400, 75, -100));
    }

    TEST_F(WeatherCalcFixture, sunlightPosition)
    {
        const osg::Vec3f direction(-400, 75, -100);
        expectVec(WeatherCalc::sunlightPosition(direction, false), osg::Vec3f(400, -75, 100));
        expectVec(WeatherCalc::sunlightPosition(direction, true), osg::Vec3f(400, -75, 0));
    }

    TEST(WeatherCalcStormTest, onlyAshstormAndBlightPointAwayFromRedMountain)
    {
        const osg::Vec3f defaultDirection(0, 1, 0);
        const osg::Vec3f south(25000, 60000, 500);
        const osg::Vec3f redMountain(25000, 70000, 0);
        for (int weather = 0; weather < 10; ++weather)
        {
            SCOPED_TRACE(weather);
            const bool turns = weather == 6 || weather == 7;
            expectVec(WeatherCalc::stormDirection(weather, south), turns ? osg::Vec3f(0, -1, 0) : defaultDirection);
            expectVec(WeatherCalc::stormDirection(weather, redMountain), defaultDirection);
        }
    }

    TEST_F(WeatherCalcFixture, sunHiddenAtNight)
    {
        EXPECT_FALSE(WeatherCalc::calculate(0, 3).mSunVisible);
        EXPECT_TRUE(WeatherCalc::calculate(0, 12).mSunVisible);
        EXPECT_FALSE(WeatherCalc::calculate(0, 21).mSunVisible);
    }

    TEST_F(WeatherCalcFixture, starsFogDepthDiscAndClouds)
    {
        // The four transition times of the stars are all different: 2, 3 - 2 = 1, 0.5, 3 - 0.5 = 2.5
        Fallback::Map::init({
            { "Weather_Stars_Pre-Sunrise_Finish", "2" },
            { "Weather_Stars_Post-Sunset_Start", "0.5" },
            { "Weather_Stars_Fading_Duration", "3" },
            { "Weather_Clear_Land_Fog_Day_Depth", "0.7" },
            { "Weather_Clear_Land_Fog_Night_Depth", "0.3" },
            { "Weather_Clear_Sun_Disc_Sunset_Color", "102,51,153" }, // 0.4, 0.2, 0.6
            { "Weather_Clear_Cloud_Texture", "tx_sky_clear.tga" },
            { "Weather_Clear_Cloud_Speed", "1.25" },
            { "Weather_Clear_Glare_View", "0.25" },
        });

        struct Expected
        {
            float mHour, mNightFade, mFogDepth;
            osg::Vec4f mSunDiscColor;
        };

        const Expected expected[] = {
            // stars: window 4..9, middle 6.5, (6.5 - 5) / 5 * 2
            { 5.f, 0.6f, 0.3f, osg::Vec4f(1, 1, 1, 1) },
            // disc: half way through its fade in; fog: window 5.5..9, middle 7.25, 3/7 of the way to night
            { 6.5f, 0.f, 0.5285714f, osg::Vec4f(1, 1, 1, 0.5f) },
            // disc: half way from white, then times 1 + ambient (0, 0.0490196, 0.0294118)
            { 17.25f, 0.f, 0.7f, osg::Vec4f(0.7f, 0.6294118f, 0.8235294f, 1) },
            // fog: window 16.5..20.5, middle 18.5, a quarter of the way to night; disc alpha: 1 - 0.5 * 0.5
            { 19.f, 0.f, 0.6f, osg::Vec4f(0.4f, 0.2f, 0.6352941f, 0.75f) },
            // stars: window 17.5..22.5, middle 20, (21 - 20) / 5 * 2
            { 21.f, 0.4f, 0.3f, osg::Vec4f(0.4f, 0.2f, 0.6f, 0) },
        };

        for (const Expected& value : expected)
        {
            SCOPED_TRACE("hour " + std::to_string(value.mHour));
            const WeatherCalc::State state = WeatherCalc::calculate(0, value.mHour);
            EXPECT_NEAR(state.mNightFade, value.mNightFade, 1e-4f);
            EXPECT_NEAR(state.mFogDepth, value.mFogDepth, 1e-4f);
            expectColour(
                state.mSunDiscColor, value.mSunDiscColor.r(), value.mSunDiscColor.g(), value.mSunDiscColor.b());
            EXPECT_NEAR(state.mSunDiscColor.a(), value.mSunDiscColor.a(), 1e-4f);
            EXPECT_EQ(state.mCloudTexture, "tx_sky_clear.tga");
            EXPECT_FLOAT_EQ(state.mCloudSpeed, 1.25f);
            EXPECT_FLOAT_EQ(state.mGlareView, 0.25f);
            // night: before 6 or after 20 + 0.5 - 3 = 17.5
            EXPECT_EQ(state.mNight, value.mHour < 6.f || value.mHour > 17.5f);
        }
    }

    TEST_F(WeatherCalcFixture, missingFallbackGivesFiniteValues)
    {
        Fallback::Map::clear();
        const WeatherCalc::FogSettings settings{ false, 0, 0, 0, 0, 7168 };
        for (int weather = 0; weather < 10; ++weather)
        {
            for (const float hour : { 0.f, 6.f, 12.f, 18.f, 24.f })
            {
                SCOPED_TRACE("weather " + std::to_string(weather) + ", hour " + std::to_string(hour));
                const WeatherCalc::State state = WeatherCalc::calculate(weather, hour);
                for (const auto member : sColours)
                    expectFinite(state.*member);
                expectFinite(state.mSunDiscColor);
                for (const float value : { state.mFogDepth, state.mDLFogFactor, state.mDLFogOffset,
                         state.mCloudSpeed, state.mNightFade, state.mGlareView, state.mSunDirection.x(),
                         state.mSunDirection.y(), state.mSunDirection.z() })
                    EXPECT_TRUE(std::isfinite(value));
                const WeatherCalc::Fog fog = WeatherCalc::exteriorFog(state, settings);
                EXPECT_TRUE(std::isfinite(fog.mStart));
                EXPECT_TRUE(std::isfinite(fog.mEnd));
            }
        }
    }

    TEST_F(WeatherCalcFixture, invalidWeatherThrows)
    {
        EXPECT_THROW(WeatherCalc::calculate(-1, 12), std::out_of_range);
        EXPECT_THROW(WeatherCalc::calculate(10, 12), std::out_of_range);
    }
}
