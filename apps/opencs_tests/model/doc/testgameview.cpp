#include "apps/opencs/model/doc/gameview.hpp"

#include "apps/opencs/model/world/cell.hpp"
#include "apps/opencs/model/world/data.hpp"
#include "apps/opencs/model/world/idcollection.hpp"
#include "apps/opencs/model/world/record.hpp"

#include <components/esm/refid.hpp>
#include <components/esm3/loadregn.hpp>
#include <components/toutf8/toutf8.hpp>

#include <gtest/gtest.h>

#include <array>
#include <filesystem>
#include <memory>
#include <ostream>
#include <string>
#include <vector>

namespace CSMDoc
{
    void PrintTo(const WeatherChoice& value, std::ostream* stream)
    {
        *stream << "{" << value.mWeather << ", " << value.mChance << "}";
    }

    namespace
    {
        const std::array<unsigned char, 10> sProbabilities{ 0, 40, 0, 10, 50, 0, 0, 0, 0, 0 };

        const std::vector<WeatherChoice> sRegionChoices{ { 4, 50 }, { 1, 40 }, { 3, 10 }, { 0, -1 }, { 2, -1 },
            { 5, -1 }, { 6, -1 }, { 7, -1 }, { 8, -1 }, { 9, -1 } };

        const std::vector<WeatherChoice> sChoicesWithoutRegion{ { 0, -1 }, { 1, -1 }, { 2, -1 }, { 3, -1 }, { 4, -1 },
            { 5, -1 }, { 6, -1 }, { 7, -1 }, { 8, -1 }, { 9, -1 } };

        TEST(CSMDocOrderWeathersTest, ordersRegionWeathersFirst)
        {
            EXPECT_EQ(orderWeathers(&sProbabilities), sRegionChoices);
        }

        TEST(CSMDocOrderWeathersTest, equalChancesKeepTheWeatherOrder)
        {
            const std::array<unsigned char, 10> probabilities{ 0, 0, 25, 0, 25, 0, 50, 0, 0, 0 };
            const std::vector<WeatherChoice> choices = orderWeathers(&probabilities);
            ASSERT_EQ(choices.size(), 10u);
            EXPECT_EQ(choices[0], (WeatherChoice{ 6, 50 }));
            EXPECT_EQ(choices[1], (WeatherChoice{ 2, 25 }));
            EXPECT_EQ(choices[2], (WeatherChoice{ 4, 25 }));
        }

        TEST(CSMDocOrderWeathersTest, noRegionListsAllWithoutChance)
        {
            EXPECT_EQ(orderWeathers(nullptr), sChoicesWithoutRegion);
        }

        // Does not load the user preferences: GameView must work without them.
        struct CSMDocGameViewTest : ::testing::Test
        {
            CSMWorld::Data mData{ ToUTF8::WINDOWS_1252, Files::PathContainer(), std::vector<std::string>(),
                std::filesystem::path() };
            GameView mGameView{ mData };
            int mParametersChanged = 0;
            std::vector<bool> mActiveChanged;

            CSMDocGameViewTest()
            {
                QObject::connect(
                    &mGameView, &GameView::parametersChanged, &mGameView, [this] { ++mParametersChanged; });
                QObject::connect(&mGameView, &GameView::activeChanged, &mGameView,
                    [this](bool active) { mActiveChanged.push_back(active); });
            }

            static ESM::Region makeRegion()
            {
                ESM::Region region;
                region.blank();
                region.mId = ESM::RefId::stringRefId("test region");
                region.mData.mProbabilities = sProbabilities;
                return region;
            }

            static CSMWorld::Cell makeCell()
            {
                CSMWorld::Cell cell;
                cell.blank();
                cell.mRegion = ESM::RefId::stringRefId("test region");
                return cell;
            }
        };

        TEST_F(CSMDocGameViewTest, startsInactiveWithTheFirstRunValues)
        {
            EXPECT_FALSE(mGameView.isActive());
            EXPECT_EQ(mGameView.getHour(), 12.f);
            EXPECT_EQ(mGameView.getWeather(), 0);
            EXPECT_EQ(mGameView.getDistance(), 5);
            EXPECT_TRUE(mGameView.useGameFog());
        }

        TEST_F(CSMDocGameViewTest, settersClamp)
        {
            mGameView.setHour(30);
            mGameView.setDistance(90);
            mGameView.setWeather(12);
            EXPECT_EQ(mGameView.getHour(), 24.f);
            EXPECT_EQ(mGameView.getDistance(), 50);
            EXPECT_EQ(mGameView.getWeather(), 9);

            mGameView.setHour(-1);
            mGameView.setDistance(-1);
            mGameView.setWeather(-1);
            EXPECT_EQ(mGameView.getHour(), 0.f);
            EXPECT_EQ(mGameView.getDistance(), 0);
            EXPECT_EQ(mGameView.getWeather(), 0);

            EXPECT_EQ(mParametersChanged, 6);
        }

        TEST_F(CSMDocGameViewTest, unchangedValueEmitsNothing)
        {
            mGameView.setHour(13);
            EXPECT_EQ(mParametersChanged, 1);
            mGameView.setHour(12);
            EXPECT_EQ(mParametersChanged, 2);
            mGameView.setHour(12);
            mGameView.setWeather(0);
            mGameView.setDistance(5);
            mGameView.setUseGameFog(true);
            EXPECT_EQ(mParametersChanged, 2);

            mGameView.setDistance(50);
            mGameView.setDistance(90);
            EXPECT_EQ(mParametersChanged, 3);

            mGameView.setUseGameFog(false);
            EXPECT_FALSE(mGameView.useGameFog());
            EXPECT_EQ(mParametersChanged, 4);
            EXPECT_TRUE(mActiveChanged.empty());
        }

        TEST_F(CSMDocGameViewTest, toggleOrder)
        {
            std::vector<std::string> events;
            QObject::connect(&mData, &CSMWorld::Data::assetTablesChanged, &mData, [&] { events.push_back("reload"); });
            QObject::connect(&mGameView, &GameView::activeChanged, &mGameView, [&](bool active) {
                EXPECT_EQ(mData.usesGameShaders(), active);
                EXPECT_EQ(mGameView.isActive(), active);
                events.push_back(active ? "active" : "inactive");
            });

            mGameView.setActive(false);
            mGameView.setActive(true);
            mGameView.setActive(true);
            mGameView.setActive(false);

            EXPECT_EQ(events, (std::vector<std::string>{ "reload", "active", "reload", "inactive" }));
            EXPECT_EQ(mParametersChanged, 0);
        }

        TEST_F(CSMDocGameViewTest, weatherChoicesFollowTheRegionOfTheCell)
        {
            mData.getRegions().add(makeRegion());
            const CSMWorld::Cell cell = makeCell();
            EXPECT_EQ(mGameView.getWeatherChoices(&cell), sRegionChoices);
        }

        TEST_F(CSMDocGameViewTest, weatherChoicesWithoutAUsableRegion)
        {
            EXPECT_EQ(mGameView.getWeatherChoices(nullptr), sChoicesWithoutRegion);

            CSMWorld::Cell cell = makeCell();
            EXPECT_EQ(mGameView.getWeatherChoices(&cell), sChoicesWithoutRegion) << "missing region";

            const ESM::Region region = makeRegion();
            mData.getRegions().add(region);
            mData.getRegions().replace(mData.getRegions().searchId(region.mId),
                std::make_unique<CSMWorld::Record<ESM::Region>>(CSMWorld::RecordBase::State_Deleted, &region));
            EXPECT_EQ(mGameView.getWeatherChoices(&cell), sChoicesWithoutRegion) << "deleted region";

            cell.mRegion = ESM::RefId();
            EXPECT_EQ(mGameView.getWeatherChoices(&cell), sChoicesWithoutRegion) << "no region";
        }
    }
}
