#ifndef OPENMW_COMPONENTS_RTX_SHADERS_NMAIR_H
#define OPENMW_COMPONENTS_RTX_SHADERS_NMAIR_H

#include "hosttypes.h"
#include "portable.h"

// NerevarMoon: what a script says the air is like, over what the weather records. **Every member is an
// offset from neutral**, so a block of zero bytes is the picture the weather alone draws.
// `Rtx::describeAir` fills it from a `Sky::AirState`.

#ifdef RTX_HOST

namespace Rtx::Shaders
{
#endif

    struct NmAir
    {
        /// How much more than their own the sun and the moons put into the air: the gain less one.
        float mShaftLift RTX_ZERO;

        /// How deep the cloud deck is, from the flat sheet at nought to the full slab at one.
        float mCloudDepth RTX_ZERO;

        /// How much more than its own the slab's extinction is: the multiple less one.
        float mCloudThicken RTX_ZERO;

        /// How much of the clouds' shadow falls, from none of it to all.
        float mCloudShadow RTX_ZERO;

        /// The dust's extinction, as a share of clear weather's fog.
        float mDustDensity RTX_ZERO;

        /// The dust's scale height against `FOG_HEIGHT`, less the neutral four.
        float mDustLift RTX_ZERO;

        /// What the dust scatters, a linear albedo. Nought while `mDustDensity` is nought.
        vec3 mDustColour RTX_ZERO;

        /// How many motes drift in the lit air near the eye, from none to all.
        float mMotes RTX_ZERO;

        /// How much water films the surfaces open to the sky, and the share of flat ground under puddles.
        float mWetness RTX_ZERO;
        float mPuddles RTX_ZERO;
    };

    // Pinned for the reason `scene.h` gives: the side that writes these bytes and the side that
    // reads them are different compilers.
#ifdef RTX_HOST
    static_assert(sizeof(NmAir) == 48, "NmAir must be scalar-packed on every side");
}
#endif

#endif
