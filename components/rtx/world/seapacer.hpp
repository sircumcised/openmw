#pragma once

#include <optional>

#include "wavespectrum.hpp"

namespace Rtx
{
    /// NerevarMoon: carries the drawn sea to the one the air asks for. Drawing a sea's amplitudes stops the frame
    /// (`WavePass::describe`), so a storm comes up in small steps spread over minutes and never by every change
    /// a script makes.
    class SeaPacer
    {
    public:
        /// The sea to draw now, or nothing. Nothing while `asked` is within 1% of `held` in height and in
        /// wavelength, and nothing within 10 seconds of the last step. Otherwise `held` moved toward `asked`
        /// by at most a factor of 1.1 in height and in wavelength; the depth is `held`'s. A clock that ran
        /// backwards (a load) counts as a first call.
        std::optional<SeaState> step(const SeaState& held, const SeaState& asked, double seconds);

    private:
        /// The clock at the last step, or nothing before the first.
        std::optional<double> mLastSeconds;
    };
}
