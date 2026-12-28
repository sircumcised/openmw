#ifndef CSM_DOC_GAMEVIEW_H
#define CSM_DOC_GAMEVIEW_H

#include <array>
#include <vector>

#include <QObject>

namespace CSMWorld
{
    struct Cell;
    class Data;
}

namespace CSMDoc
{
    struct WeatherChoice
    {
        int mWeather; // index into WeatherCalc::sNames
        int mChance; // per cent, -1: the weather does not happen in the region

        friend bool operator==(const WeatherChoice&, const WeatherChoice&) = default;
    };

    /// All ten weathers: first those of the region, most likely first, then the others.
    /// \param probabilities chances of the region, nullptr if there is no region
    std::vector<WeatherChoice> orderWeathers(const std::array<unsigned char, 10>* probabilities);

    /// State of the "Game" lighting mode, shared by all the 3D views of a document.
    /// Does not touch the records or the undo stack.
    class GameView : public QObject
    {
        Q_OBJECT

        CSMWorld::Data& mData;
        bool mActive = false;
        float mHour = 12.f;
        int mWeather = 0;
        int mDistance = 5;
        bool mUseGameFog = true;
        bool mUsePreferences = false;
        bool mUnsavedPreferences = false;

        void parametersModified();

        void savePreferences();

    public:
        explicit GameView(CSMWorld::Data& data, QObject* parent = nullptr);

        ~GameView() override;

        /// Takes the parameters from the user preferences and from now on writes every change back to them.
        /// Without this call the preferences are not used at all.
        void usePreferences();

        bool isActive() const { return mActive; }

        /// 0 to 24
        float getHour() const { return mHour; }

        /// Index into WeatherCalc::sNames
        int getWeather() const { return mWeather; }

        /// In cells, 0 to 50
        int getDistance() const { return mDistance; }

        bool useGameFog() const { return mUseGameFog; }

        /// The weathers to offer for \a cell. A null pointer stands for an exterior cell without a record.
        std::vector<WeatherChoice> getWeatherChoices(const CSMWorld::Cell* cell) const;

        /// Switches the shaders of the document, which reloads the open cells, then emits activeChanged.
        void setActive(bool active);

        void setHour(float hour);

        void setWeather(int weather);

        void setDistance(int distance);

        void setUseGameFog(bool useGameFog);

    signals:

        void activeChanged(bool active);

        void parametersChanged();
    };
}

#endif
