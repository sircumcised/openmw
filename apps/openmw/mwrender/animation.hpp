#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <apps/openmw/mwworld/movementdirection.hpp>
#include <apps/openmw/mwworld/ptr.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/sceneutil/animblendrules.hpp>
#include <components/sceneutil/controller.hpp>
#include <components/sceneutil/nodecallback.hpp>
#include <components/sceneutil/textkeymap.hpp>
#include <components/sceneutil/util.hpp>

#include <osg/observer_ptr>
#include <components/vfs/pathutil.hpp>

#include "animationpriority.hpp"
#include "animblendcontroller.hpp"
#include "blendmask.hpp"
#include "bonecorrection.hpp"
#include "bonegroup.hpp"
#include "dismember.hpp"
#include "ragdollpose.hpp"

#include "../mwphysics/joltworld.hpp"

namespace osg
{
    class Matrixf;
}

namespace ESM
{
    struct MagicEffect;
}

namespace Resource
{
    class ResourceSystem;
}

namespace SceneUtil
{
    struct KeyframeHolder;
    class KeyframeController;
    class LightSource;
    class LightListCallback;
    class Skeleton;
    struct LightCommon;
}

namespace MWRender
{

    class ResetAccumRootCallback;
    class RotateController;
    class TransparencyUpdater;

    using ActiveControllersVector = std::vector<std::pair<osg::ref_ptr<osg::Node>, osg::ref_ptr<osg::Callback>>>;

    class EffectAnimationTime : public SceneUtil::ControllerSource
    {
    private:
        float mTime;

    public:
        float getValue(osg::NodeVisitor* nv) override;

        void addTime(float duration);
        void resetTime(float time);
        float getTime() const;

        EffectAnimationTime()
            : mTime(0)
        {
        }
    };

    /// @brief Detaches the node from its parent when the object goes out of scope.
    class PartHolder
    {
    public:
        void operator=(const PartHolder&) = delete;
        PartHolder(const PartHolder&) = delete;
        PartHolder(osg::ref_ptr<osg::Node> node, VFS::Path::NormalizedView model);

        ~PartHolder();

        const osg::ref_ptr<osg::Node>& getNode() const { return mNode; }

        const VFS::Path::Normalized& getModel() const { return mModel; }

    private:
        osg::ref_ptr<osg::Node> mNode;
        VFS::Path::Normalized mModel;
    };
    using PartHolderPtr = std::unique_ptr<PartHolder>;

    struct EffectParams
    {
        std::string mModelName; // Just here so we don't add the same effect twice
        std::shared_ptr<EffectAnimationTime> mAnimTime;
        float mMaxControllerLength{};
        std::string mEffectId;
        bool mLoop{};
        std::string mBoneName;
    };

    class Animation
    {
    public:
        Animation(const Animation&) = delete;
        void operator=(Animation&) = delete;
        using BlendMask = MWRender::BlendMask;
        using BoneGroup = MWRender::BoneGroup;
        using AnimPriority = MWRender::AnimPriority;

        class TextKeyListener
        {
        public:
            virtual void handleTextKey(std::string_view groupname, SceneUtil::TextKeyMap::ConstIterator key,
                const SceneUtil::TextKeyMap& map) = 0;

            virtual ~TextKeyListener() = default;
        };

        void setTextKeyListener(TextKeyListener* listener);

        virtual bool updateCarriedLeftVisible(ESM::RefId weaptype) const { return false; }

        typedef std::unordered_map<std::string, osg::ref_ptr<osg::MatrixTransform>, Misc::StringUtils::CiHash,
            Misc::StringUtils::CiEqual>
            NodeMap;

    protected:
        class AnimationTime : public SceneUtil::ControllerSource
        {
        private:
            std::shared_ptr<float> mTimePtr;

        public:
            void setTimePtr(std::shared_ptr<float> time) { mTimePtr = std::move(time); }
            std::shared_ptr<float> getTimePtr() const { return mTimePtr; }

            float getValue(osg::NodeVisitor* nv) override;
        };

        class NullAnimationTime : public SceneUtil::ControllerSource
        {
        public:
            float getValue(osg::NodeVisitor* nv) override { return 0.f; }
        };

        struct AnimSource;

        struct AnimState
        {
            std::shared_ptr<AnimSource> mSource;
            float mStartTime = 0;
            float mLoopStartTime = 0;
            float mLoopStopTime = 0;
            float mStopTime = 0;

            std::shared_ptr<float> mTime = std::make_shared<float>(0.0f);
            float mSpeedMult = 1;

            bool mPlaying = false;
            bool mLoopingEnabled = true;
            std::uint32_t mLoopCount = 0;

            AnimPriority mPriority{ 0 };
            std::int32_t mBlendMask = 0;
            bool mAutoDisable = true;

            std::string mGroupname;
            std::string mStartKey;
            std::string mStopKey;

            float getCompletion() const;
            float getTime() const { return *mTime; }
            void setTime(float time) { *mTime = time; }
            bool blendMaskContains(std::size_t blendMask) const { return (mBlendMask & (1 << blendMask)); }
            bool shouldLoop() const { return getTime() >= mLoopStopTime && mLoopingEnabled && mLoopCount > 0; }
        };

        typedef std::map<std::string, AnimState, std::less<>> AnimStateMap;
        AnimStateMap mStates;

        typedef std::vector<std::shared_ptr<AnimSource>> AnimSourceList;
        AnimSourceList mAnimSources;

        std::unordered_set<std::string_view> mSupportedAnimations;
        mutable std::vector<std::pair<std::string, MWWorld::MovementDirectionFlags>> mSupportedDirections;

        osg::ref_ptr<osg::Group> mInsert;
        std::map<std::int32_t, osg::NodePath> mNifRecordIndexToNodePath;

        osg::ref_ptr<osg::Group> mObjectRoot;
        SceneUtil::Skeleton* mSkeleton;

        // The node expected to accumulate movement during movement animations.
        osg::ref_ptr<osg::Node> mAccumRoot;

        // The controller animating that node.
        osg::ref_ptr<SceneUtil::KeyframeController> mAccumCtrl;

        // Used to reset the position of the accumulation root every frame - the movement should be applied to the
        // physics system
        osg::ref_ptr<ResetAccumRootCallback> mResetAccumRootCallback;

        // Keep track of controllers that we added to our scene graph.
        // We may need to rebuild these controllers when the active animation groups / sources change.
        ActiveControllersVector mActiveControllers;

        // Keep track of the animation controllers for easy access
        std::map<osg::ref_ptr<osg::Node>, osg::ref_ptr<NifAnimBlendController>> mAnimBlendControllers;
        std::map<osg::ref_ptr<osg::Node>, osg::ref_ptr<BoneAnimBlendController>> mBoneAnimBlendControllers;

        std::shared_ptr<AnimationTime> mAnimationTimePtr[sNumBlendMasks];

        mutable NodeMap mNodeMap;
        mutable bool mNodeMapCreated;

        MWWorld::Ptr mPtr;

        Resource::ResourceSystem* mResourceSystem;

        osg::Vec3f mAccumulate;

        TextKeyListener* mTextKeyListener;

        osg::ref_ptr<RotateController> mHeadController;
        osg::ref_ptr<RotateController> mSpineController;
        osg::ref_ptr<RotateController> mRootController;
        float mHeadYawRadians;
        float mHeadPitchRadians;
        float mUpperBodyYawRadians;
        float mLegsYawRadians;
        float mBodyPitchRadians;

        osg::ref_ptr<RotateController> addRotateController(std::string_view bone);

        // NerevarMoon bone corrections: Lua bone overrides, pelvis drop and leg IK. What the script asked for is kept
        // across skeleton changes, the controllers belong to the current skeleton. All of them are put in the callback
        // chains by addControllers(), after every resetActiveGroups().
        struct BoneOverride
        {
            osg::Quat mRotation;
            osg::Vec3f mOffset;
            osg::ref_ptr<BoneOverrideController> mController;
        };
        std::map<std::string, BoneOverride, std::less<>> mBoneOverrides;
        std::optional<LegIkGoals> mLegIk;
        osg::ref_ptr<BoneOverrideController> mPelvisDropController;
        osg::ref_ptr<LegIkController> mLegIkControllers[2];
        float mLegIkFade = 1.f; // 0 while a ragdoll, a getup, a fall or a locked lower body owns the legs
        void addBoneCorrections();
        bool addBoneOverrideController(
            std::string_view bone, osg::Node* space, osg::ref_ptr<BoneOverrideController>& controller);
        void dropBoneOverrideController(std::string_view bone, osg::ref_ptr<BoneOverrideController>& controller);
        void updateLegIk();
        void updateLegIkFade(float duration);
        /// False for a skeleton the corrections are not meant for (first person arms).
        virtual bool acceptsBoneCorrections() const { return true; }

        mutable std::map<std::string, osg::observer_ptr<const osg::Node>, std::less<>> mExtraNodes; // NerevarMoon

        bool mHasMagicEffects;

        osg::ref_ptr<SceneUtil::LightSource> mGlowLight;
        osg::ref_ptr<SceneUtil::GlowUpdater> mGlowUpdater;
        osg::ref_ptr<TransparencyUpdater> mTransparencyUpdater;
        osg::ref_ptr<SceneUtil::LightSource> mExtraLightSource;

        float mAlpha;
        float mActorFade;

        mutable std::map<std::string, float, std::less<>> mAnimVelocities;

        osg::ref_ptr<SceneUtil::LightListCallback> mLightListCallback;

        bool mPlayScriptedOnly;
        bool mRequiresBoneMap;

        // NerevarMoon ragdoll: bones driven by Jolt; no animation plays while set
        bool mRagdoll = false;
        std::unordered_map<std::string, osg::ref_ptr<RagdollBoneCallback>, Misc::StringUtils::CiHash,
            Misc::StringUtils::CiEqual>
            mRagdollBones;
        RagdollBoneCallback* ragdollCallback(const std::string& bone);
        // Getup: blend callbacks appended after the animation callbacks of the ragdoll bones
        std::vector<std::pair<osg::ref_ptr<osg::Node>, osg::ref_ptr<RagdollBoneCallback>>> mGetupBlends;
        void clearGetupBlends(bool onlyDone);

        // NerevarMoon dismemberment: severed pieces, bones held still (stumps, locked legs; kept last in the
        // callback chain like the getup blends) and bones scaled away (a creature's head)
        std::vector<Piece> mSevered;
        std::vector<std::pair<osg::ref_ptr<osg::Node>, osg::ref_ptr<RagdollBoneCallback>>> mBoneHolds;
        std::vector<std::pair<osg::ref_ptr<osg::Node>, osg::ref_ptr<RagdollBoneCallback>>> mLowerBodyHolds;
        std::unordered_map<std::string, float, Misc::StringUtils::CiHash, Misc::StringUtils::CiEqual> mBoneScales;
        RagdollBoneCallback* holdBone(std::string_view bone, float scale);
        /// Cap on `boneNode` facing `outwardWorld`; `boneWorldRotation` is passed in because a clone's bones are not
        /// in the scene yet. Named NM_Cap_body_<piece> (actor side) or NM_Cap_piece_<piece> (the flying piece).
        osg::ref_ptr<osg::Node> attachCap(osg::Node* boneNode, const osg::Vec3f& outwardWorld,
            const osg::Quat& boneWorldRotation, Piece piece, bool crushed, bool bodySide);
        std::vector<std::pair<Piece, osg::ref_ptr<osg::Node>>> mBodyCaps;
        osg::Quat boneWorldRotation(std::string_view bone) const;

        const NodeMap& getNodeMap() const;

        /* Sets the appropriate animations on the bone groups based on priority by finding
         * the highest priority AnimationStates and linking the appropriate controllers stored
         * in the AnimationState to the corresponding nodes.
         */
        void resetActiveGroups();

        std::size_t detectBlendMask(const osg::Node* node, const std::string& controllerName) const;

        /* Updates the position of the accum root node for the given time, and
         * returns the wanted movement vector from the previous time. */
        void updatePosition(float oldtime, float newtime, osg::Vec3f& position);

        /* Resets the animation to the time of the specified start marker, without
         * moving anything, and set the end time to the specified stop marker. If
         * the marker is not found, or if the markers are the same, it returns
         * false.
         */
        bool reset(AnimState& state, const SceneUtil::TextKeyMap& keys, std::string_view groupname,
            std::string_view start, std::string_view stop, float startpoint, bool loopfallback);

        void handleTextKey(AnimState& state, std::string_view groupname, SceneUtil::TextKeyMap::ConstIterator key,
            const SceneUtil::TextKeyMap& map);

        /** Sets the root model of the object.
         *
         * Note that you must make sure all animation sources are cleared before resetting the object
         * root. All nodes previously retrieved with getNode will also become invalidated.
         * @param forceskeleton Wrap the object root in a Skeleton, even if it contains no skinned parts. Use this if
         * you intend to add skinned parts manually.
         * @param baseonly If true, then any meshes or particle systems in the model are ignored
         *      (useful for NPCs, where only the skeleton is needed for the root, and the actual NPC parts are then
         * assembled from separate files).
         */
        void setObjectRoot(const std::string& model, bool forceskeleton, bool baseonly, bool isCreature);

        void loadAdditionalAnimations(VFS::Path::NormalizedView model, const std::string& baseModel);

        /** Adds the keyframe controllers in the specified model as a new animation source.
         * @note Later added animation sources have the highest priority when it comes to finding a particular
         * animation.
         * @param kfname The file to add the keyframes for. Note that the .nif file extension will be replaced with .kf.
         * @param baseModel The filename of the mObjectRoot, only used for error messages.
         */
        void addAnimSource(std::string_view model, const std::string& baseModel);
        std::shared_ptr<AnimSource> addSingleAnimSource(VFS::Path::NormalizedView kfname, const std::string& baseModel);

        /** Adds an additional light to the given node using the specified ESM record. */
        void addExtraLight(const osg::ref_ptr<osg::Group>& parent, const SceneUtil::LightCommon& light);

        void clearAnimSources();

        /**
         * Provided to allow derived classes adding their own controllers. Note, the controllers must be added to
         * mActiveControllers so they get cleaned up properly on the next controller rebuild. A controller rebuild may
         * be necessary to ensure correct ordering.
         */
        virtual void addControllers();

        void removeFromSceneImpl();

        template <typename ControllerType>
        inline osg::Callback* handleBlendTransform(const osg::ref_ptr<osg::Node>& node,
            const osg::ref_ptr<SceneUtil::KeyframeController>& keyframeController,
            std::map<osg::ref_ptr<osg::Node>, osg::ref_ptr<ControllerType>>& blendControllers,
            const AnimBlendStateData& stateData, const std::shared_ptr<const SceneUtil::AnimBlendRules>& blendRules,
            const AnimState& active);

        void animationEnded(AnimState& state) const;

    public:
        Animation(
            const MWWorld::Ptr& ptr, osg::ref_ptr<osg::Group> parentNode, Resource::ResourceSystem* resourceSystem);

        /// Must be thread safe
        virtual ~Animation();

        MWWorld::ConstPtr getPtr() const { return mPtr; }

        MWWorld::Ptr getPtr() { return mPtr; }

        /// Set active flag on the object skeleton, if one exists.
        /// @see SceneUtil::Skeleton::setActive
        /// 0 = Inactive, 1 = Active in place, 2 = Active
        void setActive(std::int32_t active);

        osg::Group* getOrCreateObjectRoot();

        osg::Group* getObjectRoot();

        /**
         * @brief Add an effect mesh attached to a bone or the insert scene node
         * @param model
         * @param effectId An ID for this effect by which you can identify it later. If this is not wanted, set to -1.
         * @param loop Loop the effect. If false, it is removed automatically after it finishes playing. If true,
         *              you need to remove it manually using removeEffect when the effect should end.
         * @param bonename Bone to attach to, or empty string to use the scene node instead
         * @param texture override the texture specified in the model's materials - if empty, do not override
         * @param useAmbientLight attach white ambient light to the root VFX node of the scenegraph (Morrowind default)
         * @param autoTransform auto-calculate vfx transform
         * @param transform apply a relative transform
         * @note Will not add an effect twice.
         */
        void addEffect(std::string_view model, std::string_view effectId, bool loop = false,
            std::string_view bonename = {}, std::string_view texture = {}, bool useAmbientLight = true,
            bool autoTransform = true, const std::optional<osg::Matrix>& transform = std::nullopt);

        void removeEffect(std::string_view effectId);
        void removeEffects();
        std::vector<std::string_view> getLoopingEffects() const;

        // Add a spell casting glow to an object. From measuring video taken from the original engine,
        // the glow seems to be about 1.5 seconds except for telekinesis, which is 1 second.
        void addSpellCastGlow(const osg::Vec4f& color, float glowDuration = 1.5);

        virtual void updatePtr(const MWWorld::Ptr& ptr);

        bool hasAnimation(std::string_view anim) const;

        bool isLoopingAnimation(std::string_view group) const;

        // Specifies the axis' to accumulate on. Non-accumulated axis will just
        // move visually, but not affect the actual movement. Each x/y/z value
        // should be on the scale of 0 to 1.
        void setAccumulation(const osg::Vec3f& accum);

        /** Plays an animation.
         * Creates or updates AnimationStates to represent and manage animation playback.
         * \param groupname Name of the animation group to play.
         * \param priority Priority of the animation. The animation will play on
         *                 bone groups that don't have another animation set of a
         *                 higher priority.
         * \param blendMask Bone groups to play the animation on.
         * \param autodisable Automatically disable the animation when it stops
         *                    playing.
         * \param speedmult Speed multiplier for the animation.
         * \param start Key marker from which to start.
         * \param stop Key marker to stop at.
         * \param startpoint How far in between the two markers to start. 0 starts
         *                   at the start marker, 1 starts at the stop marker.
         * \param loops How many times to loop the animation. This will use the
         *              "loop start" and "loop stop" markers if they exist,
         *              otherwise it may fall back to "start" and "stop", but only if
         *              the \a loopFallback parameter is true.
         * \param loopFallback Allow looping an animation that has no loop keys, i.e. fall back to use
         *                     the "start" and "stop" keys for looping?
         */
        void play(std::string_view groupname, const AnimPriority& priority, std::int32_t blendMask, bool autodisable,
            float speedmult, std::string_view start, std::string_view stop, float startpoint, std::uint32_t loops,
            bool loopfallback = false);

        /** Adjust the speed multiplier of an already playing animation.
         */
        void adjustSpeedMult(const std::string& groupname, float speedmult);

        /** Returns true if the named animation group is playing. */
        bool isPlaying(std::string_view groupname) const;

        /// Returns true if no important animations are currently playing on the upper body.
        bool upperBodyReady() const;

        /** Gets info about the given animation group.
         * \param groupname Animation group to check.
         * \param complete Stores completion amount (0 = at start key, 0.5 = half way between start and stop keys), etc.
         * \param speedmult Stores the animation speed multiplier
         * \return True if the animation is active, false otherwise.
         */
        bool getInfo(std::string_view groupname, float* complete = nullptr, float* speedmult = nullptr,
            std::uint32_t* loopcount = nullptr) const;

        /// Returns the group name of the animation currently active on that bone group.
        std::string_view getActiveGroup(BoneGroup boneGroup) const;

        /// Get the absolute position in the animation track of the first text key with the given group.
        float getStartTime(const std::string& groupname) const;

        /// Get the absolute position in the animation track of the text key
        float getTextKeyTime(std::string_view textKey) const;

        void getTextKeyMaps(std::vector<const SceneUtil::TextKeyMap*>& out) const;

        /// Get the current absolute position in the animation track for the animation that is currently playing from
        /// the given group.
        float getCurrentTime(std::string_view groupname) const;

        /** Disables the specified animation group;
         * \param groupname Animation group to disable.
         */
        void disable(std::string_view groupname);

        /** Retrieves the velocity (in units per second) that the animation will move. */
        float getVelocity(std::string_view groupname) const;

        virtual osg::Vec3f runAnimation(float duration);

        void setLoopingEnabled(std::string_view groupname, bool enabled);

        /// This is typically called as part of runAnimation, but may be called manually if needed.
        void updateEffects();

        /// Return a node with the specified name, or nullptr if not existing.
        /// @note The matching is case-insensitive.
        const osg::Node* getNode(std::string_view name) const;

        bool hasNode(std::string_view name) const { return getNode(name) != nullptr; }

        /// Return the world transform of the node with the specified name, or nothing if not existing.
        std::optional<osg::Matrixf> getNodeWorldTransform(std::string_view name) const;

        /// Return the world transform of the head: the "Head" node if there is one, otherwise "Bip01 Head".
        std::optional<osg::Matrixf> getHeadWorldTransform() const;
        /// NerevarMoon: a node by name: the skeleton map first, then the whole object root (attached weapons,
        /// worn parts). Cached per name; the cache is re-checked when the node is gone.
        const osg::Node* findNodeAnywhere(std::string_view name) const;
        /// NerevarMoon: is the node driven by the bone physics solver.
        bool hasBonePhysics(std::string_view bone) const;
        /// NerevarMoon: world transform of a bone as left by the last update traversal.
        /// Reads only node matrices, so it is safe from the Lua thread while the frame is being drawn.
        std::optional<osg::Matrixf> getBoneWorldTransform(std::string_view bone) const;

        /// NerevarMoon: rotation and offset on top of the animation of a bone, in the actor's local space (+Y forward).
        /// Kept until cleared, across animation and skeleton changes. No effect while the bone has no animation.
        void setBoneOverride(std::string_view bone, const osg::Quat& rotation, const osg::Vec3f& offset);
        void clearBoneOverride(std::string_view bone);
        void clearBoneOverrides();
        /// NerevarMoon: leg IK and pelvis drop, solved in every update traversal; nullopt switches them off.
        void setLegIk(const std::optional<LegIkGoals>& goals);
        /// Left (0) or right (1) foot; nullopt while the leg IK is off or not solved yet.
        std::optional<FootState> getFootState(int side) const;

        MWWorld::MovementDirectionFlags getSupportedMovementDirections(
            std::span<const std::string_view> prefixes) const;

        bool getPlayScriptedOnly() const { return mPlayScriptedOnly; }

        /// NerevarMoon ragdoll. The Bip01 bones a ragdoll can use, with their world transforms now (mWorldPrev is
        /// the same: the bones' own motion is not tracked). Empty without a skeleton.
        std::vector<MWPhysics::RagdollBone> getRagdollBones() const;
        /// Puts the listed bones at these transforms relative to the actor's base node from now on, and stops every
        /// animation of this actor.
        void setRagdollPose(const std::vector<std::pair<std::string, osg::Matrixf>>& relativeToBase);
        /// Back to normal animation (resurrection, new skeleton).
        void clearRagdoll();
        bool isRagdoll() const { return mRagdoll; }
        /// NerevarMoon getup. Point (0..1 between the group's start and stop keys) where `group` rises from the
        /// ground: last low point of the Bip01 Pelvis track (see findGetupStart); 0.6 without a pelvis track.
        float getupStart(std::string_view group) const;
        /// Leaves ragdoll mode, plays `group` from `startPoint` with knockdown priority and blends every ragdoll bone
        /// from its last physics pose into the animation over `blend` seconds.
        void startGetup(std::string_view group, float startPoint, float blend);
        bool isGettingUp() const { return !mGetupBlends.empty(); }

        /// NerevarMoon dismemberment. `mClone` shows the piece only, frozen as it is now, in the space of the
        /// actor's base node (`mRootWorld` at the cut); null for creatures and when no clone was asked.
        struct SeverResult
        {
            osg::ref_ptr<osg::Node> mClone;
            osg::Matrixf mRootWorld;
            osg::Vec3f mCentre; // world, game units
            osg::Quat mRotation; // world: +y from the cut along the piece
            float mRadius = 0.f;
            float mHalfHeight = 0.f;
        };
        /// Hides the piece and caps the stump. Creatures: the head only, no clone. nullopt when the piece or a
        /// piece holding it is already severed, or the skeleton lacks the cut bone.
        virtual std::optional<SeverResult> sever(Piece piece, bool crushed, bool makeClone);
        /// The piece alone, frozen in the current pose, in the base node's space (`mRootWorld`), with its cap;
        /// works for a piece already severed (reload). Null for creatures.
        virtual osg::ref_ptr<osg::Node> clonePiece(Piece piece, bool crushed) { return nullptr; }
        /// Cut bone position, axis and capsule size of a piece from the current pose; false without the cut bone.
        bool fillSeverGeometry(Piece piece, SeverResult& result) const;
        bool isSevered(Piece piece) const;
        const std::vector<Piece>& getSevered() const { return mSevered; }
        /// Legs keep their current pose; the upper body still animates.
        void setLowerBodyLocked(bool locked);
        void setPlayScriptedOnly(bool playScriptedOnly) { mPlayScriptedOnly = playScriptedOnly; }

        virtual bool useShieldAnimations() const { return false; }
        virtual bool getWeaponsShown() const { return false; }
        virtual void showWeapons(bool showWeapon) {}
        virtual bool getCarriedLeftShown() const { return false; }
        virtual void showCarriedLeft(bool show) {}
        virtual void setWeaponGroup(const std::string& group, bool relativeDuration) {}
        virtual void setVampire(bool vampire) {}
        void setAlpha(float actorFade, float alpha);
        virtual void setPitchFactor(float factor) {}
        virtual void attachArrow() {}
        virtual void detachArrow() {}
        virtual void releaseArrow(float attackStrength, float attackWindUp) {}
        virtual void enableHeadAnimation(bool enable) {}
        // TODO: move outside of this class
        /// Makes this object glow, by placing a Light in its center.
        /// @param effect Controls the radius and intensity of the light.
        virtual void setLightEffect(float effect);

        virtual void setHeadPitch(float pitchRadians);
        virtual void setHeadYaw(float yawRadians);
        virtual float getHeadPitch() const;
        virtual float getHeadYaw() const;

        virtual void setUpperBodyYawRadians(float v) { mUpperBodyYawRadians = v; }
        virtual void setLegsYawRadians(float v) { mLegsYawRadians = v; }
        virtual float getUpperBodyYawRadians() const { return mUpperBodyYawRadians; }
        virtual float getLegsYawRadians() const { return mLegsYawRadians; }
        virtual void setBodyPitchRadians(float v) { mBodyPitchRadians = v; }
        virtual float getBodyPitchRadians() const { return mBodyPitchRadians; }

        virtual void setAccurateAiming(bool enabled) {}
        virtual bool canBeHarvested() const { return false; }
        virtual void harvest(const MWWorld::Ptr& ptr) {}

        virtual void removeFromScene();

        std::optional<osg::Matrixf> getNodeTransformRelativeToBase(std::int32_t nifRecordIndex);

    private:
    };

    class ObjectAnimation : public Animation
    {
    public:
        ObjectAnimation(const MWWorld::Ptr& ptr, const std::string& model, Resource::ResourceSystem* resourceSystem,
            bool animated, bool allowLight);

        bool canBeHarvested() const override;
        void harvest(const MWWorld::Ptr& ptr) override;
    };

    class UpdateVfxCallback : public SceneUtil::NodeCallback<UpdateVfxCallback>
    {
    public:
        explicit UpdateVfxCallback(EffectParams& params)
            : mFinished(false)
            , mParams(params)
            , mStartingTime(0)
        {
        }

        bool mFinished;
        EffectParams mParams;

        void operator()(osg::Node* node, osg::NodeVisitor* nv);

    private:
        double mStartingTime;
    };
}
