#ifndef OPENMW_COMPONENTS_RTXVULKAN_SHADERS_LIB_NMSLAB_GLSL
#define OPENMW_COMPONENTS_RTXVULKAN_SHADERS_LIB_NMSLAB_GLSL

// NerevarMoon: the cloud deck as a slab a ray marches through (`NmAir::mCloudDepth`).
//
// **It hands back the two readings the painted deck takes, a cover and a thickness**, so what a cloud is worth in
// light stays with `cloudDeck`. Apart from `nmair.glsl`, which includes `sky.glsl`, because `sky.glsl` includes this.

#include "colour.h"
#include "look.h"
#include "nmair.h"
#include "scene.h"
#include "bindings.glsl"
#include "frame.glsl"

// Defined in `sky.glsl`, past where it includes this.
vec2 cloudUvAt(vec2 crossing, vec2 bearing);
vec4 cloudSheetAt(vec2 crossing, vec2 across, vec2 along);

/// How thick the cloud a texel paints is, from none to a cloud in full sun: `cloudDeck`'s own reading.
float cloudThickness(vec3 painted)
{
    return frame.mClouds.mMean > 0.0
        ? clamp(dot(painted, LUMINANCE_WEIGHTS) / (frame.mClouds.mMean * CLOUD_THICKNESS_MAX), 0.0, 1.0)
        : 1.0 / CLOUD_THICKNESS_MAX;
}

/// What the sun adds on the side of a cloud that faces it and takes from the other.
///
/// **Two reads on either side of the crossing**, so the average over a sheet is nought. One pair a ray: the relief of a
/// cloud is wider than a step is long.
float cloudLean(vec2 crossing, float depth)
{
    const vec3 sun = frame.mSun.mDirection;
    const float share = CLOUD_SLAB_RELIEF * depth * clamp(sun.z / CLOUD_SHADE_RISE, 0.0, 1.0);
    if (!(share > 0.0))
        return 0.0;

    const vec2 arm = sun.xy * CLOUD_SLAB_ARM;
    const vec2 across = vec2(CLOUD_SHADE_WIDTH, 0.0);
    const vec2 along = vec2(0.0, CLOUD_SHADE_WIDTH);
    const vec4 behind = cloudSheetAt(crossing - arm, across, along);
    const vec4 before = cloudSheetAt(crossing + arm, across, along);
    return share * (behind.a * cloudThickness(behind.rgb) - before.a * cloudThickness(before.rgb));
}

/// What a ray finds in the slab over the point where it meets the deck: how much of the sky it hides in `x`, and how
/// thick the cloud it shows is in `y`.
///
/// @param crossing where the ray meets the painted deck, which is the slab's base.
/// @param slope how far the ray runs sideways for each unit it rises.
/// @param across, along the footprint of the ray's cone there, as `cloudSheetAt` takes it.
/// @param draw where in each step the slab is read, in `[0, 1)`.
vec2 cloudSlab(vec2 crossing, vec2 slope, vec2 across, vec2 along, uint steps, float draw)
{
    const float depth = min(frame.mNmAir.mCloudDepth, 1.0);
    const float rise = depth * CLOUD_SLAB_HEIGHT;
    const float lean = cloudLean(crossing + slope * (0.3 * rise), depth);

    // **The field is laid out on the sheet**, so it drifts with the clouds and a wrap of the scroll does not show.
    // On a sheet that runs due north, as every weather's but a storm's does: the bearing of a storm goes back to
    // north in one frame when its weather ends, and the field would turn with it.
    const vec2 north = vec2(1.0, 0.0);
    const float noises = float(CLOUD_SLAB_NOISES);
    const float perUnit = abs(frame.mClouds.mPerTile.x) * noises;
    const float level = clamp(log2(max(length(along) * perUnit * float(FOG_FIELD_SIZE), 1.0)), 0.0, FOG_FIELD_COARSEST);
    const float push = CLOUD_SLAB_PUSH / FOG_FIELD_SPREAD * depth;

    float through = 1.0;
    float light = 0.0;
    float solid = 1.0;
    for (uint step = 0u; step < steps && through > CLOUD_SLAB_DONE; ++step)
    {
        const float low = float(step) / float(steps);
        const float high = float(step + 1u) / float(steps);
        const float at = mix(low, high, draw);
        const vec2 here = crossing + slope * (at * rise);

        const vec3 place = vec3(cloudUvAt(here, north) * noises, at * rise * perUnit);
        const vec2 field = textureLod(fogField, place, level).xy - 0.5;
        const vec4 cloud = cloudSheetAt(here + field * (push * at), across, along);
        solid = min(solid, cloud.a);

        const float cover = cloudWornCover(cloud.a, field.x, depth);
        if (!(cover > 0.0))
            continue;

        const float thickness = cloudThickness(cloud.rgb);
        const float top = cloudTop(cover, thickness, field.y, depth);
        const float column = cloudColumnDepth(cover, frame.mNmAir.mCloudThicken, depth);
        const float under = cloudColumnShare(low / top);
        const float over = cloudColumnShare(high / top);
        const float left = through * exp2(-column * (over - under));

        light += (through - left) * cloudLight(thickness, 0.5 * (under + over), column, lean, depth);
        through = left;
    }

    const float held = 1.0 - through;
    return vec2(cloudSlabCover(held, solid), light / max(held, 1.0e-5));
}

#endif
