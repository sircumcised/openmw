#pragma once

#include <optional>

#include "wavespectrum.hpp"

namespace Rtx
{
    /// NerevarMoon: carries the drawn sea to the one the air asks for. Drawing a sea computes its spectrum on the CPU,
    /// then submits the upload and waits for it (`WavePass::describe`), so a storm comes up in small steps spread
    /// over minutes and never by every change a script makes. **A jump in what is asked is drawn whole**: a script
    /// moves the sea smoothly, so a large change between two frames is a load, a new game or a reset, and walking
    /// there would show the last world's sea in this one.
    class SeaPacer
    {
    public:
        /// The sea to draw now, or nothing. Nothing while `asked` is within 1% of `held` in height and in
        /// wavelength.
        ///
        /// On the first call, and where `asked` differs from the last call's by more than a factor of 1.25 in height
        /// or in wavelength, it is `asked` at once, however recent the last return. Otherwise it is `held` moved
        /// toward `asked` by at most a factor of 1.1 in each, and nothing within 10 seconds of the last return; a
        /// clock that ran backwards does not wait. The depth is `held`'s either way.
        std::optional<SeaState> step(const SeaState& held, const SeaState& asked, double seconds);

    private:
        /// The clock at the last return, or nothing before the first.
        std::optional<double> mLastSeconds;

        /// What the last call asked for, whatever it returned, or nothing before the first.
        std::optional<SeaState> mLastAsked;
    };
}
