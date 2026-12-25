#pragma once

#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include <osg/Vec3f>

namespace Sky
{
    /// NerevarMoon: what a script says the air, the clouds, the sea and the ground's wetness are like, over
    /// what the weather records. The defaults are neutral: a fresh state leaves the picture the weather's
    /// own. The range beside each member is what `clamped` holds it to.
    struct AirState
    {
        /// Multiples of the weather's own fog: how dense it is and how deep it stands.
        float mFogDensity = 1.0f; // 0.25 to 4
        float mFogLift = 1.0f; // 0.25 to 4

        /// How much of the fog is even rather than banked, over what the weather makes it.
        float mFogEven = 0.0f; // 0 to 1

        /// A multiple of what the sun and the moons put into the air.
        float mShaftGain = 1.0f; // 0.5 to 2

        /// How deep the deck is, from the flat sheet to the full slab, a multiple of the slab's extinction,
        /// and how much of its shadow falls.
        float mCloudDepth = 0.0f; // 0 to 1
        float mCloudDensity = 1.0f; // 0.25 to 4
        float mCloudShadow = 0.0f; // 0 to 1

        /// How much the deck rolls: slow waves that shift where the sheet is read (`Shaders::cloudRollShift`).
        float mCloudRoll = 0.0f; // 0 to 1

        /// The dust's extinction as a share of clear weather's fog, its scale height against `FOG_HEIGHT`,
        /// and the linear albedo it scatters.
        float mDustDensity = 0.0f; // 0 to 4
        float mDustHeight = 4.0f; // 0.5 to 16
        osg::Vec3f mDustColour{ 0.55f, 0.42f, 0.30f }; // each channel 0 to 1

        /// Motes in the lit air near the eye.
        float mMotes = 0.0f; // 0 to 1

        /// The significant wave height and the peak wavelength, in world units.
        float mSeaHeight = 9.4f; // 1 to 40
        float mSeaWavelength = 420.0f; // 150 to 900

        /// The water film on surfaces open to the sky, and the share of flat ground standing under water.
        float mWetness = 0.0f; // 0 to 1
        float mPuddles = 0.0f; // 0 to 1

        bool operator==(const AirState&) const = default;
    };

    /// The scalar fields by their Lua names: "fogDensity", "fogLift", "fogEven", "shaftGain", "cloudDepth",
    /// "cloudDensity", "cloudShadow", "cloudRoll", "dustDensity", "dustHeight", "motes", "seaHeight", "seaWavelength",
    /// "wetness", "puddles". "dustColour" is not a scalar.
    std::span<const std::string_view> airScalarNames();

    /// The field `name` names, by its exact spelling, or nothing.
    std::optional<float AirState::*> airScalarNamed(std::string_view name);

    /// The fields a script sets in one call. What it does not name stays as it was.
    struct AirPatch
    {
        std::vector<std::pair<float AirState::*, float>> mScalars{};
        std::optional<osg::Vec3f> mDustColour{};
    };

    /// `state` with every field held in its range. A NaN reads as the field's neutral value.
    AirState clamped(const AirState& state);

    /// `state` with `patch` written over it, and then clamped.
    AirState patched(const AirState& state, const AirPatch& patch);

    /// `state` as a room has it: the cloud, wetness and puddle fields neutral, the rest kept. The sea is kept
    /// because it takes minutes to draw another (`Rtx::SeaPacer`), and a door would send it to calm and back.
    AirState indoors(const AirState& state);
}
