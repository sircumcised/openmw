#include "gameview.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <string>

#include <apps/opencs/model/prefs/category.hpp>
#include <apps/opencs/model/prefs/setting.hpp>
#include <apps/opencs/model/prefs/state.hpp>
#include <apps/opencs/model/world/cell.hpp>
#include <apps/opencs/model/world/data.hpp>
#include <apps/opencs/model/world/idcollection.hpp>
#include <apps/opencs/model/world/record.hpp>

#include <components/debug/debuglog.hpp>
#include <components/esm3/loadregn.hpp>

namespace
{
    template <class T>
    void storePreference(const std::string& key, const T& value)
    {
        auto& setting = dynamic_cast<CSMPrefs::TypedSetting<T>&>(CSMPrefs::get()["Rendering"][key]);
        if (setting.getValue() == value)
            return;
        setting.setValue(value);
        setting.updateWidget();
    }
}

std::vector<CSMDoc::WeatherChoice> CSMDoc::orderWeathers(const std::array<unsigned char, 10>* probabilities)
{
    std::vector<WeatherChoice> result;
    for (int weather = 0; weather < 10; ++weather)
    {
        const int chance = probabilities == nullptr ? 0 : (*probabilities)[weather];
        result.push_back({ weather, chance > 0 ? chance : -1 });
    }

    std::stable_sort(result.begin(), result.end(),
        [](const WeatherChoice& left, const WeatherChoice& right) { return left.mChance > right.mChance; });

    return result;
}

CSMDoc::GameView::GameView(CSMWorld::Data& data, QObject* parent)
    : QObject(parent)
    , mData(data)
{
}

CSMDoc::GameView::~GameView()
{
    // The shaders stay as they are: the data is about to be destroyed too.
    savePreferences();
}

void CSMDoc::GameView::usePreferences()
{
    CSMPrefs::Category& preferences = CSMPrefs::get()["Rendering"];

    setHour(static_cast<float>(preferences["game-view-hour"].toDouble()));
    setWeather(preferences["game-view-weather"].toInt());
    setDistance(preferences["game-view-distance"].toInt());
    setUseGameFog(preferences["game-view-fog"].isTrue());

    mUsePreferences = true;
}

void CSMDoc::GameView::parametersModified()
{
    if (mUsePreferences)
    {
        storePreference<double>("game-view-hour", mHour);
        storePreference<int>("game-view-weather", mWeather);
        storePreference<int>("game-view-distance", mDistance);
        storePreference<bool>("game-view-fog", mUseGameFog);
        mUnsavedPreferences = true;
    }

    emit parametersChanged();
}

void CSMDoc::GameView::savePreferences()
{
    // The preferences are otherwise written to disk only when the user closes the settings window.
    if (!mUnsavedPreferences)
        return;

    mUnsavedPreferences = false;

    try
    {
        CSMPrefs::State::get().save();
    }
    catch (const std::exception& e)
    {
        Log(Debug::Error) << "Failed to save the parameters of the game view: " << e.what();
    }
}

std::vector<CSMDoc::WeatherChoice> CSMDoc::GameView::getWeatherChoices(const CSMWorld::Cell* cell) const
{
    if (cell == nullptr || cell->mRegion.empty())
        return orderWeathers(nullptr);

    const CSMWorld::IdCollection<ESM::Region>& regions = mData.getRegions();
    const int index = regions.searchId(cell->mRegion);

    if (index == -1 || regions.getRecord(index).isDeleted())
        return orderWeathers(nullptr);

    return orderWeathers(&regions.getRecord(index).get().mData.mProbabilities);
}

void CSMDoc::GameView::setActive(bool active)
{
    if (mActive == active)
        return;

    mData.setUseGameShaders(active);
    mActive = active;

    if (!active)
        savePreferences();

    emit activeChanged(active);
}

void CSMDoc::GameView::setHour(float hour)
{
    if (!std::isfinite(hour))
        return;

    hour = std::clamp(hour, 0.f, 24.f);
    if (mHour == hour)
        return;

    mHour = hour;
    parametersModified();
}

void CSMDoc::GameView::setWeather(int weather)
{
    weather = std::clamp(weather, 0, 9);
    if (mWeather == weather)
        return;

    mWeather = weather;
    parametersModified();
}

void CSMDoc::GameView::setDistance(int distance)
{
    distance = std::clamp(distance, 0, 50);
    if (mDistance == distance)
        return;

    mDistance = distance;
    parametersModified();
}

void CSMDoc::GameView::setUseGameFog(bool useGameFog)
{
    if (mUseGameFog == useGameFog)
        return;

    mUseGameFog = useGameFog;
    parametersModified();
}
