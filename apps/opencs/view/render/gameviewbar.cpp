#include "gameviewbar.hpp"

#include <cmath>
#include <string_view>
#include <utility>

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QSlider>
#include <QString>

#include <apps/opencs/model/world/cell.hpp>

#include <components/esm3/loadcell.hpp>
#include <components/weather/weathercalc.hpp>

namespace
{
    constexpr int sMinutesPerHour = 60;

    QSlider* makeSlider(int maximum, int singleStep, int pageStep, QWidget* parent)
    {
        QSlider* slider = new QSlider(Qt::Horizontal, parent);
        slider->setRange(0, maximum);
        slider->setSingleStep(singleStep);
        slider->setPageStep(pageStep);
        return slider;
    }

    QString getTimeText(int minutes)
    {
        return QString("%1:%2")
            .arg(minutes / sMinutesPerHour, 2, 10, QChar('0'))
            .arg(minutes % sMinutesPerHour, 2, 10, QChar('0'));
    }

    QString getDistanceText(int cells)
    {
        return cells == 1 ? QString("1 cell") : QString("%1 cells").arg(cells);
    }

    QString getWeatherText(const CSMDoc::WeatherChoice& choice)
    {
        const std::string_view name = WeatherCalc::sNames[choice.mWeather];
        const QString text = QString::fromUtf8(name.data(), static_cast<int>(name.size()));
        return choice.mChance < 0 ? text : QString("%1 (%2%)").arg(text).arg(choice.mChance);
    }
}

CSVRender::GameViewBar::GameViewBar(CSMDoc::GameView& gameView, QWidget* parent)
    : QWidget(parent)
    , mGameView(gameView)
    , mTime(makeSlider(24 * sMinutesPerHour, 15, sMinutesPerHour, this))
    , mTimeLabel(new QLabel(this))
    , mWeather(new QComboBox(this))
    , mDistance(makeSlider(50, 1, 5, this))
    , mDistanceLabel(new QLabel(this))
    , mGameFog(new QCheckBox("Game fog", this))
{
    mDistance->setToolTip("Distance of the far terrain. Without the game fog, the fog ends here.");
    mGameFog->setToolTip("Use the fog distance of the game instead of the chosen distance.");

    // Wide enough for every value, so that the sliders keep their size.
    mTimeLabel->setMinimumWidth(mTimeLabel->fontMetrics().horizontalAdvance(getTimeText(0)));
    mDistanceLabel->setMinimumWidth(mDistanceLabel->fontMetrics().horizontalAdvance(getDistanceText(50)));
    mWeather->setSizeAdjustPolicy(QComboBox::AdjustToContents);

    QHBoxLayout* layout = new QHBoxLayout(this);
    layout->setContentsMargins(4, 2, 4, 2);
    layout->addWidget(new QLabel("Time", this));
    layout->addWidget(mTime, 2);
    layout->addWidget(mTimeLabel);
    layout->addWidget(new QLabel("Weather", this));
    layout->addWidget(mWeather);
    layout->addWidget(new QLabel("Distance", this));
    layout->addWidget(mDistance, 1);
    layout->addWidget(mDistanceLabel);
    layout->addWidget(mGameFog);

    setCell(nullptr);
    updateControls();
    setVisible(mGameView.isActive());

    connect(mTime, &QSlider::valueChanged, this,
        [this](int minutes) { mGameView.setHour(minutes / static_cast<float>(sMinutesPerHour)); });
    connect(mWeather, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
        if (index >= 0)
            mGameView.setWeather(mWeather->itemData(index).toInt());
    });
    connect(mDistance, &QSlider::valueChanged, this, [this](int distance) { mGameView.setDistance(distance); });
    connect(mGameFog, &QCheckBox::toggled, this, [this](bool checked) { mGameView.setUseGameFog(checked); });

    connect(&mGameView, &CSMDoc::GameView::parametersChanged, this, &GameViewBar::updateControls);
    connect(&mGameView, &CSMDoc::GameView::activeChanged, this, &GameViewBar::setVisible);
}

void CSVRender::GameViewBar::updateControls()
{
    // Another view of the document may have made the change: do not send it back.
    const QSignalBlocker timeBlocker(mTime);
    const QSignalBlocker weatherBlocker(mWeather);
    const QSignalBlocker distanceBlocker(mDistance);
    const QSignalBlocker gameFogBlocker(mGameFog);

    const int minutes = static_cast<int>(std::lround(mGameView.getHour() * sMinutesPerHour));
    mTime->setValue(minutes);
    mTimeLabel->setText(getTimeText(minutes));
    mWeather->setCurrentIndex(mWeather->findData(mGameView.getWeather()));
    mDistance->setValue(mGameView.getDistance());
    mDistanceLabel->setText(getDistanceText(mGameView.getDistance()));
    mGameFog->setChecked(mGameView.useGameFog());
}

void CSVRender::GameViewBar::setCell(const CSMWorld::Cell* cell)
{
    const bool exterior = cell == nullptr || cell->isExterior();
    const bool hasWeather = exterior || (cell->mData.mFlags & ESM::Cell::QuasiEx) != 0;

    mTime->setEnabled(hasWeather);
    mWeather->setEnabled(hasWeather);
    mDistance->setEnabled(exterior);
    mGameFog->setEnabled(hasWeather);

    std::vector<CSMDoc::WeatherChoice> choices = mGameView.getWeatherChoices(cell);
    if (choices == mWeatherChoices)
        return;

    mWeatherChoices = std::move(choices);

    const QSignalBlocker blocker(mWeather);
    mWeather->clear();
    for (const CSMDoc::WeatherChoice& choice : mWeatherChoices)
        mWeather->addItem(getWeatherText(choice), choice.mWeather);
    mWeather->setCurrentIndex(mWeather->findData(mGameView.getWeather()));
}
