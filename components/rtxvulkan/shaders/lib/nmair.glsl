#ifndef OPENMW_COMPONENTS_RTXVULKAN_SHADERS_LIB_NMAIR_GLSL
#define OPENMW_COMPONENTS_RTXVULKAN_SHADERS_LIB_NMAIR_GLSL

// NerevarMoon: the shadow the clouds throw on what stands under them (`NmAir::mCloudShadow`).
//
// **It multiplies a source's light and never a ray's answer.** A surface's shadow is one drawn bit, which cannot pass
// one and which the denoiser would have to clean; the light carries the same product with no noise in it.

#include "colour.h"
#include "look.h"
#include "nmair.h"
#include "bindings.glsl"
#include "frame.glsl"
#include "sky.glsl"

/// What the deck between `at` and a source toward `towards` multiplies that source's light by: one where no shadow is
/// asked for, where no deck hangs over the point, and on average over a sheet (`cloudShadeOf`).
float cloudShadeToward(vec3 at, vec3 towards)
{
    const float share = frame.mNmAir.mCloudShadow * clamp(towards.z / CLOUD_SHADE_RISE, 0.0, 1.0);
    if (!(share > 0.0) || frame.mNoSkyShadows != 0u)
        return 1.0;

    const float height = deckOver(at);
    if (!(height > 0.0))
        return 1.0;

    // One read over a fixed width of sheet, so a texel finer than that makes no thin beam and no crawling edge.
    // Rolled as the deck an eye sees is (`cloudRolled`), so a lobe and its shadow move together.
    const vec4 cloud = cloudSheetAt(cloudRolled(cloudShadeCrossing(at, towards, height)), vec2(CLOUD_SHADE_WIDTH, 0.0),
        vec2(0.0, CLOUD_SHADE_WIDTH));

    // A brighter texel is a thicker cloud, as `cloudDeck` reads the sheet. A sheet with no mean has no shape to give.
    const float thickness
        = frame.mClouds.mMean > 0.0 ? dot(cloud.rgb, LUMINANCE_WEIGHTS) / frame.mClouds.mMean : 1.0;

    return cloudShadeOf(cloud.a * frame.mClouds.mOpacity * thickness, frame.mNmAir.mCloudCover, share);
}

#endif
