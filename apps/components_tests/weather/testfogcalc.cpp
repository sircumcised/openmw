#include <components/weather/fogcalc.hpp>

#include <gtest/gtest.h>

#include <limits>

namespace
{
    constexpr WeatherCalc::FogSettings sSettings{ true, 16384, 40960, 0, 16384, 35840 };

    WeatherCalc::State makeState(float factor, float offset, float depth)
    {
        WeatherCalc::State state{};
        state.mDLFogFactor = factor;
        state.mDLFogOffset = offset;
        state.mFogDepth = depth;
        state.mFogColor = osg::Vec4f(0.1f, 0.2f, 0.3f, 1.f);
        return state;
    }

    void expectFog(const WeatherCalc::Fog& fog, float start, float end)
    {
        EXPECT_NEAR(fog.mStart, start, 0.01f);
        EXPECT_NEAR(fog.mEnd, end, 0.01f);
    }

    TEST(FogCalcTest, exteriorDistantFog)
    {
        const WeatherCalc::Fog fog = WeatherCalc::exteriorFog(makeState(1, 0, 0.69f), sSettings);
        expectFog(fog, 16384, 40960);
        EXPECT_EQ(fog.mColor, osg::Vec4f(0.1f, 0.2f, 0.3f, 1.f));
        expectFog(WeatherCalc::exteriorFog(makeState(0.2f, 30, 0.69f), sSettings), 819.2f, 5734.4f);
    }

    TEST(FogCalcTest, exteriorDepthFog)
    {
        WeatherCalc::FogSettings settings = sSettings;
        settings.mUseDistantFog = false;
        expectFog(WeatherCalc::exteriorFog(makeState(1, 0, 0.69f), settings), 11110.4f, 35840);

        const WeatherCalc::Fog none = WeatherCalc::exteriorFog(makeState(1, 0, 0), settings);
        EXPECT_EQ(none.mStart, 0.f);
        EXPECT_EQ(none.mEnd, std::numeric_limits<float>::max());
    }

    TEST(FogCalcTest, interiorFog)
    {
        const osg::Vec4f color(0.4f, 0.5f, 0.6f, 1.f);
        const WeatherCalc::Fog fog = WeatherCalc::interiorFog(0.5f, color, sSettings);
        expectFog(fog, 8192, 16384);
        EXPECT_EQ(fog.mColor, color);
        expectFog(WeatherCalc::interiorFog(0, color, sSettings), 13107.2f, 16384);
    }

    TEST(FogCalcTest, stretchFogKeepsTheProportion)
    {
        const WeatherCalc::Fog fog = WeatherCalc::exteriorFog(makeState(1, 0, 0), sSettings);
        expectFog(WeatherCalc::stretchFog(fog, 98304), 39321.6f, 98304);
        expectFog(WeatherCalc::stretchFog(fog, 0), 3276.8f, 8192);
    }

    TEST(FogCalcTest, stretchFogWithoutFog)
    {
        const WeatherCalc::Fog none{ 0, std::numeric_limits<float>::max(), osg::Vec4f() };
        expectFog(WeatherCalc::stretchFog(none, 98304), 0, 98304);
    }

    TEST(FogCalcTest, interiorAmbient)
    {
        const osg::Vec4f black(0, 0, 0, 1);
        EXPECT_EQ(WeatherCalc::interiorAmbient(black, false, 0.08f), osg::Vec4f(0.08f, 0.08f, 0.08f, 1));
        EXPECT_EQ(WeatherCalc::interiorAmbient(black, true, 0.08f), black);

        const osg::Vec4f dim = WeatherCalc::interiorAmbient(osg::Vec4f(0.02f, 0.02f, 0.02f, 1), false, 0.08f);
        EXPECT_NEAR(dim.r(), 0.08f, 1e-4f);
        EXPECT_NEAR(dim.g(), 0.08f, 1e-4f);
        EXPECT_NEAR(dim.b(), 0.08f, 1e-4f);

        const osg::Vec4f bright(0.5f, 0.5f, 0.5f, 1);
        EXPECT_EQ(WeatherCalc::interiorAmbient(bright, false, 0.08f), bright);
    }
}
