#ifndef OPENMW_COMPONENTS_RTX_SHADERS_NMAIR_H
#define OPENMW_COMPONENTS_RTX_SHADERS_NMAIR_H

#include "hosttypes.h"
#include "look.h"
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

        /// The mean cover of the deck overhead (`Rtx::cloudCover`), which the clouds' shadow is set against so the
        /// average light stays the weather's. Nought while `mCloudShadow` is nought.
        float mCloudCover RTX_ZERO;

        /// Keeps the block a multiple of eight, which `VisibilityConstants::mTables` needs.
        uint mPadding RTX_ZERO;
    };

    /// What a cloud of the sheet's mean thickness keeps from the ground: the rest of `CLOUD_TRANSMISSION`.
    const float CLOUD_SHADE = 1.0f - CLOUD_TRANSMISSION;

    /// The most a gap between clouds brightens past the weather's own light.
    const float CLOUD_SHADE_MOST = 2.0f;

    /// How many deck heights the way to the crossing runs at most, a sun at 9.6 degrees. Past it a shadow would
    /// race over the ground as the sun sets.
    const float CLOUD_SHADE_SLANT = 6.0f;

    /// The height of a direction at which a source's cloud shadow is whole, 2.9 degrees. It comes in from nought at
    /// the horizon, so a sunrise makes no step.
    const float CLOUD_SHADE_RISE = 0.05f;

    /// The width of sheet one read averages, in world units: a sixty-fourth of a tile.
    const float CLOUD_SHADE_WIDTH = 768.0f;

    /// The share of the light a cloud of `body` lets by, where one is a cloud of the sheet's mean thickness.
    RTX_SHADER float cloudPassing(float body)
    {
        return max(1.0f - CLOUD_SHADE * body, 0.0f);
    }

    /// What the light through a cloud of `body` is multiplied by, under a deck whose mean body is `cover`. **One on
    /// average**, because the weather's record already holds the light a sky like it lets through. `cover` is at
    /// most one, so the divisor is at least `CLOUD_TRANSMISSION`.
    RTX_SHADER float cloudShadeOf(float body, float cover, float share)
    {
        return mix(1.0f, min(cloudPassing(body) / cloudPassing(cover), CLOUD_SHADE_MOST), share);
    }

    /// Where the way from `at` toward `towards` meets a deck `height` over it. **A flat layer**, though the painted
    /// deck is curved: only a flat one keeps every beam parallel to the sun. `towards` points up.
    RTX_SHADER vec2 cloudShadeCrossing(vec3 at, vec3 towards, float height)
    {
        const float run = height * min(1.0f / towards[2], CLOUD_SHADE_SLANT);
        return vec2(at[0] + towards[0] * run, at[1] + towards[1] * run);
    }

    // Pinned for the reason `scene.h` gives: the side that writes these bytes and the side that
    // reads them are different compilers.
#ifdef RTX_HOST
    static_assert(sizeof(NmAir) == 56, "NmAir must be scalar-packed on every side");
}
#endif

#endif
