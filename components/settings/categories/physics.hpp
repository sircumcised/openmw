#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include <osg/Math>
#include <osg/Vec2f>
#include <osg/Vec3f>

#include <components/settings/sanitizerimpl.hpp>
#include <components/settings/settingvalue.hpp>

namespace Settings
{
    struct PhysicsCategory : WithIndex
    {
        using WithIndex::WithIndex;

        SettingValue<std::int32_t> mAsyncNumThreads{ mIndex, "Physics", "async num threads", makeMaxSanitizerInt(0) };
        SettingValue<std::int32_t> mLineofsightKeepInactiveCache{ mIndex, "Physics", "lineofsight keep inactive cache",
            makeMaxSanitizerInt(-1) };
        // NerevarMoon: Jolt Physics for dynamic bodies (ragdolls); false leaves Bullet alone as in stock OpenMW
        SettingValue<bool> mJolt{ mIndex, "Physics", "jolt" };
        // NerevarMoon: bipedal actors fall as Jolt ragdolls on death (needs jolt = true)
        SettingValue<bool> mRagdoll{ mIndex, "Physics", "ragdoll" };
    };
}
