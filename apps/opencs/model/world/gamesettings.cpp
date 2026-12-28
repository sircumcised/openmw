#include "gamesettings.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <fstream>
#include <limits>
#include <optional>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>

#include <components/debug/debuglog.hpp>
#include <components/files/conversion.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/conversion.hpp>
#include <components/settings/categories.hpp>
#include <components/settings/parser.hpp>

namespace CSMWorld
{
    namespace
    {
        // The values of files/settings-default.cfg
        GameSettings makeDefaultGameSettings()
        {
            return GameSettings{
                .mFog = {
                    .mUseDistantFog = false,
                    .mLandStart = 16384,
                    .mLandEnd = 40960,
                    .mInteriorStart = 0,
                    .mInteriorEnd = 16384,
                    .mViewDistance = 7168,
                },
                .mRadialFog = false,
                .mExponentialFog = false,
                .mForcePerPixelLighting = false,
                .mClampLighting = true,
                .mApplyLightingToEnvironmentMaps = false,
                .mClassicFalloff = false,
                .mMatchSunlightToSun = false,
                .mMinimumInteriorBrightness = 0.08f,
                .mMaxLights = 8,
                .mMaximumLightDistance = 8192,
                .mLightFadeStart = 0.85f,
                .mLightBoundsMultiplier = 1.65f,
                .mAutoUseObjectNormalMaps = false,
                .mAutoUseObjectSpecularMaps = false,
                .mAutoUseTerrainNormalMaps = false,
                .mAutoUseTerrainSpecularMaps = false,
                .mNormalMapPattern = "_n",
                .mNormalHeightMapPattern = "_nh",
                .mSpecularMapPattern = "_spec",
                .mTerrainSpecularMapPattern = "_diffusespec",
                .mSkyAtmosphere = "meshes/sky_atmosphere.nif",
                .mSkyClouds = "meshes/sky_clouds_01.nif",
                .mSkyNight01 = "meshes/sky_night_01.nif",
                .mSkyNight02 = "meshes/sky_night_02.nif",
            };
        }

        /// Copies the values present in one file. An absent or malformed value leaves the output unchanged.
        class ValueReader
        {
        public:
            ValueReader(const Settings::CategorySettingValueMap& values, const std::filesystem::path& file)
                : mValues(values)
                , mFile(file)
            {
            }

            void readString(std::string_view category, std::string_view name, std::string& value) const
            {
                if (const std::string* text = find(category, name))
                    value = *text;
            }

            // Like Settings::Manager::getBool: anything but "true" is false.
            void readBool(std::string_view category, std::string_view name, bool& value) const
            {
                if (const std::string* text = find(category, name))
                    value = Misc::StringUtils::ciEqual(*text, "true");
            }

            template <class T>
            void readNumber(std::string_view category, std::string_view name, T& value,
                std::type_identity_t<T> min = std::numeric_limits<T>::lowest(),
                std::type_identity_t<T> max = std::numeric_limits<T>::max()) const
            {
                const std::string* text = find(category, name);
                if (text == nullptr)
                    return;

                const std::optional<T> number = Misc::StringUtils::toNumeric<T>(*text);
                // The comparisons are false for NaN and exclude the infinities.
                if (!number.has_value()
                    || !(*number >= std::numeric_limits<T>::lowest() && *number <= std::numeric_limits<T>::max()))
                {
                    Log(Debug::Warning) << "Ignoring invalid number \"" << *text << "\" for [" << category << "] "
                                        << name << " in " << Files::pathToUnicodeString(mFile);
                    return;
                }

                value = std::clamp<T>(*number, min, max);
            }

        private:
            const std::string* find(std::string_view category, std::string_view name) const
            {
                const auto it = mValues.find(std::make_pair(category, name));
                return it == mValues.end() ? nullptr : &it->second;
            }

            const Settings::CategorySettingValueMap& mValues;
            const std::filesystem::path& mFile;
        };

        // The limits are the ones of components/settings/categories
        void applyValues(const ValueReader& reader, GameSettings& settings)
        {
            reader.readBool("Fog", "use distant fog", settings.mFog.mUseDistantFog);
            reader.readNumber("Fog", "distant land fog start", settings.mFog.mLandStart);
            reader.readNumber("Fog", "distant land fog end", settings.mFog.mLandEnd);
            reader.readNumber("Fog", "distant interior fog start", settings.mFog.mInteriorStart);
            reader.readNumber("Fog", "distant interior fog end", settings.mFog.mInteriorEnd);
            reader.readNumber("Camera", "viewing distance", settings.mFog.mViewDistance, std::nextafter(0.f, 1.f));
            reader.readBool("Fog", "radial fog", settings.mRadialFog);
            reader.readBool("Fog", "exponential fog", settings.mExponentialFog);

            reader.readBool("Shaders", "force per pixel lighting", settings.mForcePerPixelLighting);
            reader.readBool("Shaders", "clamp lighting", settings.mClampLighting);
            reader.readBool("Shaders", "apply lighting to environment maps", settings.mApplyLightingToEnvironmentMaps);
            reader.readBool("Shaders", "classic falloff", settings.mClassicFalloff);
            reader.readBool("Shaders", "match sunlight to sun", settings.mMatchSunlightToSun);
            reader.readNumber("Shaders", "minimum interior brightness", settings.mMinimumInteriorBrightness, 0.f, 1.f);
            reader.readNumber("Shaders", "max lights", settings.mMaxLights, 2, 64);
            reader.readNumber("Shaders", "maximum light distance", settings.mMaximumLightDistance, 0.f);
            reader.readNumber("Shaders", "light fade start", settings.mLightFadeStart, 0.f, 1.f);
            reader.readNumber("Shaders", "light bounds multiplier", settings.mLightBoundsMultiplier, 0.f, 5.f);

            reader.readBool("Shaders", "auto use object normal maps", settings.mAutoUseObjectNormalMaps);
            reader.readBool("Shaders", "auto use object specular maps", settings.mAutoUseObjectSpecularMaps);
            reader.readBool("Shaders", "auto use terrain normal maps", settings.mAutoUseTerrainNormalMaps);
            reader.readBool("Shaders", "auto use terrain specular maps", settings.mAutoUseTerrainSpecularMaps);
            reader.readString("Shaders", "normal map pattern", settings.mNormalMapPattern);
            reader.readString("Shaders", "normal height map pattern", settings.mNormalHeightMapPattern);
            reader.readString("Shaders", "specular map pattern", settings.mSpecularMapPattern);
            reader.readString("Shaders", "terrain specular map pattern", settings.mTerrainSpecularMapPattern);

            reader.readString("Models", "skyatmosphere", settings.mSkyAtmosphere);
            reader.readString("Models", "skyclouds", settings.mSkyClouds);
            reader.readString("Models", "skynight01", settings.mSkyNight01);
            reader.readString("Models", "skynight02", settings.mSkyNight02);
        }

        /// \return Does the file exist?
        bool applyFile(const std::filesystem::path& file, bool defaults, GameSettings& settings)
        {
            std::error_code error;
            if (!std::filesystem::exists(file, error))
                return false;

            // The parser treats a file it can not open as an empty one.
            if (!std::ifstream(file).is_open())
            {
                Log(Debug::Warning) << "Can not open game settings file " << Files::pathToUnicodeString(file);
                return true;
            }

            // One map per file, so that a malformed value does not hide the one of the previous file.
            Settings::CategorySettingValueMap values;
            try
            {
                Settings::SettingsFileParser parser;
                parser.loadSettingsFile(file, values, defaults, !defaults);
            }
            catch (const std::exception& e)
            {
                Log(Debug::Warning) << "Ignoring game settings file: " << e.what();
                return true;
            }

            applyValues(ValueReader(values, file), settings);
            return true;
        }
    }

    GameSettings loadGameSettings(const std::vector<std::filesystem::path>& configPaths)
    {
        GameSettings settings = makeDefaultGameSettings();

        if (configPaths.empty())
            return settings;

        const std::filesystem::path defaults = configPaths.front() / "defaults.bin";
        if (!applyFile(defaults, true, settings))
            Log(Debug::Warning) << "Game settings file " << Files::pathToUnicodeString(defaults)
                                << " not found, using built-in defaults";

        bool found = false;
        for (const std::filesystem::path& path : configPaths)
            found = applyFile(path / "settings.cfg", false, settings) || found;
        if (!found)
            Log(Debug::Warning) << "No settings.cfg found, using the default game settings";

        return settings;
    }
}
