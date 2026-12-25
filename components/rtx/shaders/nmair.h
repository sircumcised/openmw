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

        /// How much the deck rolls, from a still sheet to the whole of `cloudRollShift`.
        float mCloudRoll RTX_ZERO;

        /// Where the roll's waves stand, as a share of `CLOUD_ROLL_PERIOD` (`Rtx::cloudRollPhase`). Nought while
        /// `mCloudRoll` is nought.
        float mCloudRollPhase RTX_ZERO;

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

    /// How many steps a ray takes through the slab the deck becomes under a `mCloudDepth`: an eye ray, and a ray a
    /// mirror or the water sends up. A diffuse bounce reads the glow and takes none.
    const uint CLOUD_SLAB_STEPS = 24u;
    const uint CLOUD_SLAB_MIRROR_STEPS = 6u;

    /// How thick the slab is at a depth of one, in world units: sixty metres. **As thick as the puffs the sheets paint
    /// are wide**, sixty to a hundred and ten metres: a thicker slab draws each of them out into a streak.
    const float CLOUD_SLAB_HEIGHT = 4200.0f;

    /// The share of the light an opaque texel's column holds back. Short of one, because the column that holds all of
    /// it back is infinitely deep; `cloudSlabCover` divides it out again.
    const float CLOUD_SLAB_CLOSE = 0.98f;

    /// The light left at which a march stops: what `CLOUD_SLAB_CLOSE` leaves.
    const float CLOUD_SLAB_DONE = 0.02f;

    /// How many tiles of the fog's field lie along a tile of the sheet. **A whole number, which its type holds**: the
    /// scroll and the anchor wrap by whole tiles of the sheet, and a part of a tile would jump there.
    const uint CLOUD_SLAB_NOISES = 4u;

    /// How far the field pushes the sheet's read sideways at the top of the slab, in world units for one standard
    /// deviation. What keeps a cloud's side from being its outline drawn straight up.
    const float CLOUD_SLAB_PUSH = 1500.0f;

    /// What the wear takes on average, as a share of the cover. A deck seen at a slant hides more than one seen from
    /// under it, and this gives that back. Set on the Clear and the Cloudy sheet, whose mean cover it holds within
    /// 0.04.
    const float CLOUD_SLAB_WEAR = 0.12f;

    /// How high the thinnest cloud stands, as a share of the slab.
    const float CLOUD_SLAB_LOW = 0.35f;

    /// How much lighter the top of a cloud is than its base, as a share of its own light.
    const float CLOUD_SLAB_GRADIENT = 0.8f;

    /// How strong the lit and the dark side of a cloud are, and how far from the crossing each of the two reads that
    /// find them stands, in world units under a sun on the horizon.
    const float CLOUD_SLAB_RELIEF = 0.9f;
    const float CLOUD_SLAB_ARM = 3000.0f;

    /// The sheet's `cover` with its edges worn by `field`, the fog's field less its mean. Clear sky and a closed sheet
    /// have no edge and are left alone.
    RTX_SHADER float cloudWornCover(float cover, float field, float depth)
    {
        return clamp(cover + depth * (field - CLOUD_SLAB_WEAR * cover) * 4.0f * cover * (1.0f - cover), 0.0f, 1.0f);
    }

    /// Where the top of a cloud stands, as a share of the slab: higher where it is thick, down at its edges.
    RTX_SHADER float cloudTop(float cover, float thickness, float field, float depth)
    {
        return clamp(mix(CLOUD_SLAB_LOW, 1.0f, thickness) * sqrt(cover) * (1.0f + 2.0f * depth * field), 0.05f, 1.0f);
    }

    /// The extinction of a whole column, as a power of two: what leaves the sheet's `cover` of what is behind hidden,
    /// for a ray straight up. `thicken` is `NmAir::mCloudThicken`, **which comes in with the depth**: a slab of no
    /// depth is the painted deck, whatever density a script asks for.
    RTX_SHADER float cloudColumnDepth(float cover, float thicken, float depth)
    {
        return -log2(1.0f - cover * CLOUD_SLAB_CLOSE) * (1.0f + thicken * depth);
    }

    /// The share of a column under `height`, where one is its top: a flat base and a rounded top. **A curve in closed
    /// form**, so the steps of a march add up to the column whatever their number.
    RTX_SHADER float cloudColumnShare(float height)
    {
        const float at = min(height, 1.0f);
        return 1.25f * at - 0.25f * at * at * at * at * at;
    }

    /// How far up its column an eye under a cloud sees on average, as a share of the column: half way through a thin
    /// one and near the base of a deep one. The mean of `u` under `exp(-t u)`, whose two terms cancel near nought,
    /// where its series stands in.
    RTX_SHADER float cloudSeenShare(float column)
    {
        const float natural = column * 0.69314718f;
        return natural < 0.05f ? 0.5f - natural / 12.0f : 1.0f / natural - 1.0f / (exp2(column) - 1.0f);
    }

    /// How far from the shadowed colour to the lit one a point of a cloud is, `inside` its column. **Set against what
    /// an eye under it sees**, so a still column shows the thickness the flat deck would. `lean` is what the sun's
    /// side adds.
    RTX_SHADER float cloudLight(float thickness, float inside, float column, float lean, float depth)
    {
        const float height = CLOUD_SLAB_GRADIENT * depth * (inside - cloudSeenShare(column));
        return clamp(thickness * (1.0f + height) + lean, 0.0f, 1.0f);
    }

    /// How much of the sky a march that `held` back so much light hides. `solid` is the least alpha it read. **A sheet
    /// with no gap hides all of it**: the march leaves up to a hundredth open, and the sun's disc
    /// (`MAX_SUN_RADIANCE`) is white through a hundredth.
    RTX_SHADER float cloudSlabCover(float held, float solid)
    {
        const float closed = clamp((solid - 0.96f) / 0.04f, 0.0f, 1.0f);
        return max(min(held / CLOUD_SLAB_CLOSE, 1.0f), closed * closed * (3.0f - 2.0f * closed));
    }

    /// How long the roll takes to come back to where it began, in seconds of the sky's clock. **Every wave of
    /// `cloudRollShift` turns a whole number of times in it**, so the phase wraps with no step.
    const float CLOUD_ROLL_PERIOD = 240.0f;

    /// The farthest a roll of one shifts a read of the sheet, in world units: the sum of the five waves.
    const float CLOUD_ROLL_MOST = 1500.0f;

    /// One wave of the roll: `amplitude` at the crest, `turns` counted in whole turns.
    RTX_SHADER float cloudRollWave(float turns, float amplitude)
    {
        return amplitude * sin(6.28318531f * turns);
    }

    /// How far, in world units along the sheet's own two axes, a `roll` shifts the point at which the sheet is read
    /// (`cloudRolled` turns it to the world's). `sheetUv` is that point in the
    /// sheet's own coordinates (`cloudUvAt` on the sheet's bearing), and `phase` a share of `CLOUD_ROLL_PERIOD`.
    ///
    /// **Two long waves that push along their own way and three short ones that push across theirs**: the long ones
    /// crowd the lobes together and draw them apart, which reads as a swell that travels, and the short ones make
    /// each lobe swing. **Whole waves to a tile and whole turns to a period**, so neither the scroll's wrap nor the
    /// phase's shows.
    RTX_SHADER vec2 cloudRollShift(vec2 sheetUv, float phase, float roll)
    {
        const float u = sheetUv[0];
        const float v = sheetUv[1];

        // Along (2, 1) and along (1, -2), each over its length.
        const float swell = cloudRollWave(2.0f * u + v + 4.0f * phase, 500.0f);
        const float counter = cloudRollWave(u - 2.0f * v + 5.0f * phase, 400.0f);

        // Across (5, 3), (-4, 6) and (7, -2): each wave's own direction turned a quarter.
        const float first = cloudRollWave(5.0f * u + 3.0f * v + 12.0f * phase, 200.0f);
        const float second = cloudRollWave(-4.0f * u + 6.0f * v + 15.0f * phase, 200.0f);
        const float third = cloudRollWave(7.0f * u - 2.0f * v + 20.0f * phase, 200.0f);

        const float east = 0.894427f * swell + 0.447214f * counter - 0.514496f * first - 0.832050f * second
            + 0.274721f * third;
        const float north = 0.447214f * swell - 0.894427f * counter + 0.857493f * first - 0.554700f * second
            + 0.961524f * third;
        return vec2(east * roll, north * roll);
    }

    // Pinned for the reason `scene.h` gives: the side that writes these bytes and the side that
    // reads them are different compilers.
#ifdef RTX_HOST
    static_assert(sizeof(NmAir) == 64, "NmAir must be scalar-packed on every side");
}
#endif

#endif
