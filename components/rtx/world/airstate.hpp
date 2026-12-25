#pragma once

#include <components/rtx/shaders/nmair.h>
#include <components/sky/airstate.hpp>

#include "skycontent.hpp"

namespace Rtx
{
    /// NerevarMoon: `state` as the kernels read it, each field an offset from neutral. A neutral state is all
    /// zero bytes. The fog and the sea are not in it: `airExtinction` and the wave field take theirs.
    Shaders::NmAir describeAir(const Sky::AirState& state);

    /// The extinction a script's air comes to, from the weather's own (`fogExtinction`): multiplied by
    /// `fogDensity`, and by up to two and a half as `rainHaze` runs from nought to one. **The two together
    /// never pass four times the record**, or a storm under a dense state would be a screen of fog colour.
    float airExtinction(float record, float fogDensity, float rainHaze);

    /// Where the roll of the deck stands at `skySeconds` of the sky's clock, as a share of
    /// `Shaders::CLOUD_ROLL_PERIOD` in `[0, 1)`. **Taken in double**: after a day of play a float's step across the
    /// clock is eight milliseconds, and the waves would stutter.
    float cloudRollPhase(double skySeconds);

    /// The mean cover of the deck `clouds` names, nought to one: the sheets' own (`CloudSheet::mCover`) as
    /// `describeClouds` stands them, each case of its four. Nought where there is no deck.
    float cloudCover(const CloudCrossing& clouds, const SkyContent& sky);
}
