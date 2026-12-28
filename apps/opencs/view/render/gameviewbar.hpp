#ifndef OPENCS_VIEW_GAMEVIEWBAR_H
#define OPENCS_VIEW_GAMEVIEWBAR_H

#include <vector>

#include <QWidget>

#include <apps/opencs/model/doc/gameview.hpp>

class QCheckBox;
class QComboBox;
class QLabel;
class QSlider;

namespace CSMWorld
{
    struct Cell;
}

namespace CSVRender
{
    /// Controls of the "Game" lighting mode. Visible only while the mode is active.
    class GameViewBar : public QWidget
    {
        Q_OBJECT

        CSMDoc::GameView& mGameView;
        QSlider* mTime;
        QLabel* mTimeLabel;
        QComboBox* mWeather;
        std::vector<CSMDoc::WeatherChoice> mWeatherChoices;
        QSlider* mDistance;
        QLabel* mDistanceLabel;
        QCheckBox* mGameFog;

        void updateControls();

    public:
        GameViewBar(CSMDoc::GameView& gameView, QWidget* parent);

    public slots:

        /// \param cell the cell under the camera or the open interior, a null pointer for an exterior cell without a
        /// record. Only used during the call.
        void setCell(const CSMWorld::Cell* cell);
    };
}

#endif
