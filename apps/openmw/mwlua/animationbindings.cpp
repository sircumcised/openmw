#include "animationbindings.hpp"

#include <cmath>
#include <cstdint>
#include <optional>

#include <apps/openmw/mwbase/environment.hpp>
#include <apps/openmw/mwbase/mechanicsmanager.hpp>
#include <apps/openmw/mwbase/world.hpp>
#include <apps/openmw/mwmechanics/actorutil.hpp>
#include <apps/openmw/mwmechanics/character.hpp>
#include <apps/openmw/mwrender/npcanimation.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/utilpackage.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/finitevalues.hpp>

#include "context.hpp"
#include "luamanagerimp.hpp"

namespace MWLua
{
    namespace
    {
        using BlendMask = MWRender::Animation::BlendMask;
        using BoneGroup = MWRender::Animation::BoneGroup;
        using Priority = MWMechanics::Priority;
        using AnimationPriorities = MWRender::Animation::AnimPriority;

        const MWWorld::Ptr& getMutablePtrOrThrow(const Object& object)
        {
            const MWWorld::Ptr& ptr = object.ptr();
            if (!ptr.getRefData().isEnabled())
                throw std::runtime_error("Can't use a disabled object");

            return ptr;
        }

        MWRender::Animation* getMutableAnimationOrThrow(const Object& object)
        {
            const MWWorld::Ptr& ptr = getMutablePtrOrThrow(object);
            auto world = MWBase::Environment::get().getWorld();
            MWRender::Animation* anim = world->getAnimation(ptr);
            if (!anim)
                throw std::runtime_error("Object has no animation");
            return anim;
        }

        const MWRender::Animation* getConstAnimationOrThrow(const Object& object)
        {
            auto world = MWBase::Environment::get().getWorld();
            const MWRender::Animation* anim = world->getAnimation(object.ptr());
            if (!anim)
                throw std::runtime_error("Object has no animation");
            return anim;
        }

        AnimationPriorities getPriorityArgument(const sol::table& args)
        {
            auto asPriorityEnum = args.get<sol::optional<Priority>>("priority");
            if (asPriorityEnum)
                return asPriorityEnum.value();

            auto asTable = args.get<sol::optional<sol::table>>("priority");
            if (asTable)
            {
                auto priorities = AnimationPriorities(Priority::Priority_Default);
                for (const auto& entry : asTable.value())
                {
                    if (!entry.first.is<BoneGroup>() || !entry.second.is<Priority>())
                        throw std::runtime_error("Priority table must consist of BoneGroup-Priority pairs only");
                    auto group = entry.first.as<BoneGroup>();
                    auto priority = entry.second.as<Priority>();
                    if (group < 0 || group >= BoneGroup::Num_BoneGroups)
                        throw std::runtime_error("Invalid bonegroup: " + std::to_string(group));
                    priorities[group] = priority;
                }

                return priorities;
            }

            return Priority::Priority_Default;
        }

        // NerevarMoon: options of setBoneOverride and setLegIK
        template <class T>
        std::optional<T> getFiniteOption(const sol::table& options, std::string_view key)
        {
            const sol::object value = options.get<sol::object>(key);
            if (value.get_type() == sol::type::lua_nil)
                return std::nullopt;
            return Misc::FiniteValue<T>(LuaUtil::cast<T>(value)).mValue;
        }

        // Lua vectors are glm here, the animation code works on osg
        std::optional<osg::Vec3f> getFiniteVec3Option(const sol::table& options, std::string_view key)
        {
            const std::optional<glm::vec3> value = getFiniteOption<glm::vec3>(options, key);
            if (!value)
                return std::nullopt;
            return Misc::Convert::toOsg(*value);
        }

        MWRender::FootGoal getFootGoal(const sol::table& options, std::string_view side)
        {
            MWRender::FootGoal goal;
            const sol::object value = options.get<sol::object>(side);
            if (value.get_type() == sol::type::lua_nil)
                return goal;
            const sol::table foot = LuaUtil::cast<sol::table>(value);
            goal.mPosition = getFiniteVec3Option(foot, "position");
            goal.mYaw = getFiniteOption<float>(foot, "yaw");
            goal.mNormal = getFiniteVec3Option(foot, "normal");
            goal.mLift = getFiniteOption<float>(foot, "lift").value_or(0.f);
            goal.mWeight = getFiniteOption<float>(foot, "weight").value_or(1.f);
            return goal;
        }
    }

    sol::table initAnimationPackage(const Context& context)
    {
        using Misc::FiniteFloat;

        auto view = context.sol();
        auto mechanics = MWBase::Environment::get().getMechanicsManager();

        sol::table api(view, sol::create);

        api["PRIORITY"]
            = LuaUtil::makeStrictReadOnly(LuaUtil::tableFromPairs<std::string_view, MWMechanics::Priority>(view,
                {
                    { "Default", MWMechanics::Priority::Priority_Default },
                    { "WeaponLowerBody", MWMechanics::Priority::Priority_WeaponLowerBody },
                    { "SneakIdleLowerBody", MWMechanics::Priority::Priority_SneakIdleLowerBody },
                    { "SwimIdle", MWMechanics::Priority::Priority_SwimIdle },
                    { "Jump", MWMechanics::Priority::Priority_Jump },
                    { "Movement", MWMechanics::Priority::Priority_Movement },
                    { "Hit", MWMechanics::Priority::Priority_Hit },
                    { "Weapon", MWMechanics::Priority::Priority_Weapon },
                    { "Block", MWMechanics::Priority::Priority_Block },
                    { "Knockdown", MWMechanics::Priority::Priority_Knockdown },
                    { "Torch", MWMechanics::Priority::Priority_Torch },
                    { "Storm", MWMechanics::Priority::Priority_Storm },
                    { "Death", MWMechanics::Priority::Priority_Death },
                    { "Scripted", MWMechanics::Priority::Priority_Scripted },
                }));

        api["BLEND_MASK"] = LuaUtil::makeStrictReadOnly(LuaUtil::tableFromPairs<std::string_view, BlendMask>(view,
            {
                { "LowerBody", BlendMask::BlendMask_LowerBody },
                { "Torso", BlendMask::BlendMask_Torso },
                { "LeftArm", BlendMask::BlendMask_LeftArm },
                { "RightArm", BlendMask::BlendMask_RightArm },
                { "UpperBody", BlendMask::BlendMask_UpperBody },
                { "All", BlendMask::BlendMask_All },
            }));

        api["BONE_GROUP"] = LuaUtil::makeStrictReadOnly(LuaUtil::tableFromPairs<std::string_view, BoneGroup>(view,
            {
                { "LowerBody", BoneGroup::BoneGroup_LowerBody },
                { "Torso", BoneGroup::BoneGroup_Torso },
                { "LeftArm", BoneGroup::BoneGroup_LeftArm },
                { "RightArm", BoneGroup::BoneGroup_RightArm },
            }));

        api["hasAnimation"] = [](const LObject& object) -> bool {
            return MWBase::Environment::get().getWorld()->getAnimation(object.ptr()) != nullptr;
        };

        // equivalent to MWScript's SkipAnim
        api["skipAnimationThisFrame"] = [mechanics](const SelfObject& object) {
            const MWWorld::Ptr& ptr = getMutablePtrOrThrow(object);
            // This sets a flag that is only used during the update pass, so
            // there's no need to queue
            mechanics->skipAnimation(ptr);
        };

        api["getTextKeyTime"] = [](const LObject& object, std::string_view key) -> sol::optional<float> {
            float time = getConstAnimationOrThrow(object)->getTextKeyTime(key);
            if (time >= 0.f)
                return time;
            return sol::nullopt;
        };
        api["isPlaying"] = [](const LObject& object, std::string_view groupname) {
            return getConstAnimationOrThrow(object)->isPlaying(groupname);
        };
        api["getCurrentTime"] = [](const LObject& object, std::string_view groupname) -> sol::optional<float> {
            float time = getConstAnimationOrThrow(object)->getCurrentTime(groupname);
            if (time >= 0.f)
                return time;
            return sol::nullopt;
        };
        api["isLoopingAnimation"] = [](const LObject& object, std::string_view groupname) {
            return getConstAnimationOrThrow(object)->isLoopingAnimation(groupname);
        };
        api["cancel"] = [](const SelfObject& object, std::string_view groupname) {
            return getMutableAnimationOrThrow(object)->disable(groupname);
        };
        api["setLoopingEnabled"] = [](const SelfObject& object, std::string_view groupname, bool enabled) {
            return getMutableAnimationOrThrow(object)->setLoopingEnabled(groupname, enabled);
        };
        // MWRender::Animation::getInfo can also return the current speed multiplier, but this is never used.
        api["getCompletion"] = [](const LObject& object, std::string_view groupname) -> sol::optional<float> {
            float completion = 0.f;
            if (getConstAnimationOrThrow(object)->getInfo(groupname, &completion))
                return completion;
            return sol::nullopt;
        };
        api["getLoopCount"] = [](const LObject& object, const std::string& groupname) -> sol::optional<std::uint32_t> {
            std::uint32_t loops = 0;
            if (getConstAnimationOrThrow(object)->getInfo(groupname, nullptr, nullptr, &loops))
                return loops;
            return sol::nullopt;
        };
        api["getSpeed"] = [](const LObject& object, const std::string& groupname) -> sol::optional<float> {
            float speed = 0.f;
            if (getConstAnimationOrThrow(object)->getInfo(groupname, nullptr, &speed, nullptr))
                return speed;
            return sol::nullopt;
        };
        api["setSpeed"] = [](const SelfObject& object, const std::string& groupname, const FiniteFloat speed) {
            getMutableAnimationOrThrow(object)->adjustSpeedMult(groupname, speed);
        };
        api["getActiveGroup"] = [](const LObject& object, MWRender::BoneGroup boneGroup) -> std::string_view {
            if (boneGroup < 0 || boneGroup >= BoneGroup::Num_BoneGroups)
                throw std::runtime_error("Invalid bonegroup: " + std::to_string(boneGroup));
            return getConstAnimationOrThrow(object)->getActiveGroup(boneGroup);
        };

        // Clears out the animation queue, and cancel any animation currently playing from the queue
        api["clearAnimationQueue"] = [mechanics](const SelfObject& object, bool clearScripted) {
            const MWWorld::Ptr& ptr = getMutablePtrOrThrow(object);
            mechanics->clearAnimationQueue(ptr, clearScripted);
        };

        // Extended variant of MWScript's PlayGroup and LoopGroup
        api["playQueued"] = sol::overload(
            [mechanics](const SelfObject& object, const std::string& groupname, const sol::table& options) {
                std::uint32_t numberOfLoops = options.get_or("loops", std::numeric_limits<std::uint32_t>::max());
                float speed = options.get_or("speed", 1.f);
                std::string startKey = options.get_or<std::string>("startKey", "start");
                std::string stopKey = options.get_or<std::string>("stopKey", "stop");
                bool forceLoop = options.get_or("forceLoop", false);

                const MWWorld::Ptr& ptr = getMutablePtrOrThrow(object);
                mechanics->playAnimationGroupLua(ptr, groupname, numberOfLoops, speed, startKey, stopKey, forceLoop);
            },
            [mechanics](const SelfObject& object, const std::string& groupname) {
                const MWWorld::Ptr& ptr = getMutablePtrOrThrow(object);
                mechanics->playAnimationGroupLua(
                    ptr, groupname, std::numeric_limits<std::int32_t>::max(), 1, "start", "stop", false);
            });

        api["playBlended"] = [](const SelfObject& object, std::string_view groupName, const sol::table& options) {
            std::uint32_t loops = options.get_or("loops", 0u);
            MWRender::Animation::AnimPriority priority = getPriorityArgument(options);
            BlendMask blendMask = options.get_or("blendMask", BlendMask::BlendMask_All);
            bool autoDisable = options.get_or("autoDisable", true);
            float speed = options.get_or("speed", 1.0f);
            std::string start = options.get_or<std::string>("startKey", "start");
            std::string stop = options.get_or<std::string>("stopKey", "stop");
            float startPoint = options.get_or("startPoint", 0.0f);
            bool forceLoop = options.get_or("forceLoop", false);

            const std::string lowerGroup = Misc::StringUtils::lowerCase(groupName);

            auto animation = getMutableAnimationOrThrow(object);
            animation->play(lowerGroup, priority, blendMask, autoDisable, speed, start, stop, startPoint, loops,
                forceLoop || animation->isLoopingAnimation(lowerGroup));
        };

        api["hasGroup"] = [](const LObject& object, std::string_view groupname) -> bool {
            const MWRender::Animation* anim = getConstAnimationOrThrow(object);
            return anim->hasAnimation(groupname);
        };

        // Note: This checks the nodemap, and does not read the scene graph itself, and so should be thread safe.
        api["hasBone"] = [](const LObject& object, std::string_view bonename) -> bool {
            const MWRender::Animation* anim = getConstAnimationOrThrow(object);
            return anim->getNode(bonename) != nullptr;
        };

        api["addGlow"] = [context](const SelfObject& object, const sol::table& options) {
            auto color = options.get<Misc::Color>("color");
            auto duration = options.get<Misc::FiniteFloat>("duration");
            context.mLuaManager->addAction(
                [object = Object(object), color = color.toVec(), duration = duration] {
                    MWRender::Animation* anim = getMutableAnimationOrThrow(object);
                    anim->addSpellCastGlow(color, duration);
                },
                "addGlowAction");
        };
        // NerevarMoon: is the node (skeleton, attached weapon or worn part) driven by the bone physics solver
        api["hasBonePhysics"] = [](const LObject& object, std::string_view bonename) -> bool {
            return getConstAnimationOrThrow(object)->hasBonePhysics(bonename);
        };

        // NerevarMoon: world transform of a bone, nil when the bone or the model is missing
        api["getBoneTransform"]
            = [](const LObject& object, std::string_view bonename) -> sol::optional<LuaUtil::TransformM> {
            const MWRender::Animation* anim = MWBase::Environment::get().getWorld()->getAnimation(object.ptr());
            if (!anim)
                return sol::nullopt;
            std::optional<osg::Matrixf> m = anim->getBoneWorldTransform(bonename);
            if (!m)
                return sol::nullopt;
            return LuaUtil::asTransform(Misc::Convert::toGlm(*m));
        };

        // NerevarMoon: a turn and an offset on top of a bone's animation, marked by animation.boneOverride
        api["boneOverride"] = true;
        api["setBoneOverride"] = [context](const SelfObject& object, std::string_view bonename,
                                     sol::optional<sol::table> options) {
            std::optional<std::pair<osg::Quat, osg::Vec3f>> change;
            if (options)
            {
                change.emplace();
                const sol::object rotation = options->get<sol::object>("rotation");
                if (rotation.is<LuaUtil::TransformQ>())
                    change->first = Misc::Convert::toOsg(rotation.as<LuaUtil::TransformQ>().mQ);
                else if (rotation.get_type() != sol::type::lua_nil)
                    change->first = Misc::Convert::toOsg(LuaUtil::cast<LuaUtil::TransformM>(rotation).mM).getRotate();
                for (int i = 0; i < 4; ++i)
                    if (!std::isfinite(change->first[i]))
                        throw std::runtime_error("rotation must be finite");
                change->second = getFiniteVec3Option(*options, "offset").value_or(osg::Vec3f());
            }
            context.mLuaManager->addAction(
                [object = Object(object), bone = std::string(bonename), change] {
                    MWRender::Animation* anim = getMutableAnimationOrThrow(object);
                    if (change)
                        anim->setBoneOverride(bone, change->first, change->second);
                    else
                        anim->clearBoneOverride(bone);
                },
                "setBoneOverrideAction");
        };
        api["clearBoneOverrides"] = [context](const SelfObject& object) {
            context.mLuaManager->addAction(
                [object = Object(object)] { getMutableAnimationOrThrow(object)->clearBoneOverrides(); },
                "clearBoneOverridesAction");
        };

        // NerevarMoon: leg IK and pelvis drop, marked by animation.legIK
        api["legIK"] = true;
        api["setLegIK"] = [context](const SelfObject& object, sol::optional<sol::table> options) {
            std::optional<MWRender::LegIkGoals> goals;
            if (options)
            {
                goals.emplace();
                goals->mPelvisDrop = getFiniteOption<float>(*options, "pelvisDrop").value_or(0.f);
                goals->mFeet[0] = getFootGoal(*options, "left");
                goals->mFeet[1] = getFootGoal(*options, "right");
            }
            context.mLuaManager->addAction(
                [object = Object(object), goals] { getMutableAnimationOrThrow(object)->setLegIk(goals); },
                "setLegIKAction");
        };
        api["getLegIK"] = [](sol::this_state thisState, const LObject& object) -> sol::optional<sol::table> {
            const MWRender::Animation* anim = MWBase::Environment::get().getWorld()->getAnimation(object.ptr());
            if (!anim)
                return sol::nullopt;
            sol::table result(thisState, sol::create);
            constexpr std::string_view sides[2] = { "left", "right" };
            bool solved = false;
            for (int side = 0; side < 2; ++side)
            {
                const std::optional<MWRender::FootState> state = anim->getFootState(side);
                if (!state)
                    continue;
                solved = true;
                sol::table foot(thisState, sol::create);
                foot["animatedPosition"] = Misc::Convert::toGlm(state->mAnimatedPosition);
                foot["position"] = Misc::Convert::toGlm(state->mPosition);
                foot["yaw"] = state->mYaw;
                result[sides[side]] = foot;
            }
            if (!solved)
                return sol::nullopt;
            return result;
        };

        // NerevarMoon: player head, hair and helmet hidden from the main camera (Bodyview), marked by
        // animation.bodyview
        api["bodyview"] = true;
        api["setHeadHidden"] = [context](const SelfObject& object, bool hidden) {
            if (object.ptr() != MWMechanics::getPlayer())
                throw std::runtime_error("setHeadHidden is only available for the player");
            context.mLuaManager->addAction(
                [object = Object(object), hidden] {
                    if (auto* anim = dynamic_cast<MWRender::NpcAnimation*>(getMutableAnimationOrThrow(object)))
                        anim->setHeadHidden(hidden);
                },
                "setHeadHiddenAction");
        };

        api["vfxOffset"] = true;
        api["addVfx"] = [context](const SelfObject& object, std::string_view model, sol::optional<sol::table> options) {
            if (options)
            {
                sol::object transformObject = options->get<sol::object>("transform");
                std::optional<osg::Matrix> transform;
                if (transformObject.is<LuaUtil::TransformM>())
                    transform = Misc::Convert::toOsg(LuaUtil::cast<LuaUtil::TransformM>(transformObject).mM);
                else if (transformObject.is<LuaUtil::TransformQ>())
                    transform
                        = Misc::Convert::toOsg(glm::mat4_cast(LuaUtil::cast<LuaUtil::TransformQ>(transformObject).mQ));
                if (transform.has_value() && !transform->valid())
                    throw std::runtime_error("Transform provided for 'addVfx' is invalid");
                // NerevarMoon: options.offset places the model in the bone's space, marked by animation.vfxOffset
                sol::object offsetObj = (*options)["offset"];
                if (offsetObj.is<LuaUtil::TransformQ>())
                    transform = Misc::Convert::toOsg(glm::mat4_cast(offsetObj.as<LuaUtil::TransformQ>().mQ));
                else if (offsetObj.get_type() != sol::type::lua_nil)
                    transform = Misc::Convert::toOsg(LuaUtil::cast<LuaUtil::TransformM>(offsetObj).mM);

                context.mLuaManager->addAction(
                    [object = Object(object), model = std::string(model),
                        effectId = options->get_or<std::string>("vfxId", ""), loop = options->get_or("loop", false),
                        boneName = options->get_or<std::string>("boneName", ""),
                        particleTexture = options->get_or<std::string>("particleTextureOverride", ""),
                        useAmbientLight = options->get_or("useAmbientLight", true),
                        autoTransform = options->get_or("autoTransform", true), transform] {
                        MWRender::Animation* anim = getMutableAnimationOrThrow(object);

                        anim->addEffect(model, effectId, loop, boneName, particleTexture, useAmbientLight,
                            autoTransform, transform);
                    },
                    "addVfxAction");
            }
            else
            {
                context.mLuaManager->addAction(
                    [object = Object(object), model = std::string(model)] {
                        MWRender::Animation* anim = getMutableAnimationOrThrow(object);
                        anim->addEffect(model, "");
                    },
                    "addVfxAction");
            }
        };

        api["removeVfx"] = [context](const SelfObject& object, std::string_view effectId) {
            context.mLuaManager->addAction(
                [object = Object(object), effectId = std::string(effectId)] {
                    MWRender::Animation* anim = getMutableAnimationOrThrow(object);
                    anim->removeEffect(effectId);
                },
                "removeVfxAction");
        };

        api["removeAllVfx"] = [context](const SelfObject& object) {
            context.mLuaManager->addAction(
                [object = Object(object)] {
                    MWRender::Animation* anim = getMutableAnimationOrThrow(object);
                    anim->removeEffects();
                },
                "removeVfxAction");
        };

        return LuaUtil::makeReadOnly(api);
    }

    sol::table initWorldVfxBindings(const Context& context)
    {
        sol::table api(context.mLua->unsafeState(), sol::create);

        api["remove"] = [context](std::string vfxId) {
            context.mLuaManager->addAction(
                [vfxId = std::move(vfxId)] { MWBase::Environment::get().getWorld()->removeEffect(vfxId); },
                "openmw.vfx.remove");
        };

        api["spawn"]
            = [context](std::string_view model, const glm::vec3& worldPosIn, sol::optional<sol::table> options) {
                  const osg::Vec3f worldPos = Misc::Convert::toOsg(worldPosIn);
                  if (options)
                  {
                      bool magicVfx = options->get_or("mwMagicVfx", true);
                      std::string texture = options->get_or<std::string>("particleTextureOverride", "");
                      float scale = options->get_or("scale", 1.f);
                      std::string vfxId = options->get_or<std::string>("vfxId", "");
                      bool loop = options->get_or("loop", false);
                      bool useAmbientLight = options->get_or("useAmbientLight", true);
                      context.mLuaManager->addAction(
                          [model = VFS::Path::Normalized(model), texture = std::move(texture), worldPos, scale,
                              magicVfx, useAmbientLight, vfxId = std::move(vfxId), loop]() {
                              MWBase::Environment::get().getWorld()->spawnEffect(
                                  model, texture, worldPos, scale, magicVfx, useAmbientLight, vfxId, loop);
                          },
                          "openmw.vfx.spawn");
                  }
                  else
                  {
                      context.mLuaManager->addAction(
                          [model = VFS::Path::Normalized(model), worldPos]() {
                              MWBase::Environment::get().getWorld()->spawnEffect(model, "", worldPos, 1.f);
                          },
                          "openmw.vfx.spawn");
                  }
              };

        return api;
    }
}
