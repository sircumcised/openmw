#ifndef OPENMW_MWRENDER_BONECORRECTION_H
#define OPENMW_MWRENDER_BONECORRECTION_H

// NerevarMoon: corrections applied to animated bones in the update traversal, after the animation controllers and
// before skinning: Lua bone overrides, pelvis drop and leg IK.

#include <memory>
#include <optional>

#include <osg/Quat>
#include <osg/Vec3f>

#include <components/sceneutil/nodecallback.hpp>

namespace osg
{
    class MatrixTransform;
}

namespace MWRender
{
    /// Turns and moves a bone on top of its animation, keeping its scale. The children are updated afterwards, so
    /// they follow in the same frame.
    /// @note The bone needs an animation controller, which rewrites its rotation every frame. A track may leave the
    /// translation out, and a blend starts from the last one, so the callback from getUndo() must stand before that
    /// controller to take the previous offset back.
    class BoneOverrideController : public SceneUtil::NodeCallback<BoneOverrideController, osg::MatrixTransform*>
    {
    public:
        /// Rotation and offset are in the space of `space`, an ancestor of the bone; null means world space.
        explicit BoneOverrideController(osg::Node* space);

        void setRotation(const osg::Quat& rotation) { mRotation = rotation; }
        void setOffset(const osg::Vec3f& offset) { mOffset = offset; }

        osg::Callback* getUndo() const { return mUndo.get(); }
        /// Takes the last offset back now, for a bone that is about to lose this controller.
        void undo(osg::MatrixTransform& node) const;

        void operator()(osg::MatrixTransform* node, osg::NodeVisitor* nv);

    private:
        struct Applied
        {
            osg::Vec3d mBefore;
            osg::Vec3d mAfter;
            bool mActive = false;
        };
        class Undo;

        osg::Node* mSpace;
        osg::Quat mRotation;
        osg::Vec3f mOffset;
        std::shared_ptr<Applied> mApplied;
        osg::ref_ptr<osg::Callback> mUndo;
    };

    /// What a script wants from one foot. Positions are of the foot bone (the ankle), in world space.
    struct FootGoal
    {
        std::optional<osg::Vec3f> mPosition; // empty: where the animation puts it, before the pelvis drop
        std::optional<float> mYaw; // heading of the toes in radians, 0 = +Y, clockwise; empty: animated
        std::optional<osg::Vec3f> mNormal; // ground normal; empty: no alignment
        float mLift = 0.f; // added to the height
        float mWeight = 0.f;
    };

    struct LegIkGoals
    {
        float mPelvisDrop = 0.f; // world units, down
        FootGoal mFeet[2]; // left, right
    };

    /// One foot as of the last update traversal, in world space.
    struct FootState
    {
        osg::Vec3f mAnimatedPosition; // before the pelvis drop and the IK
        osg::Vec3f mPosition; // as drawn
        float mYaw = 0.f; // as drawn
    };

    /// Update callback of a thigh: lets the leg animate, then solves thigh, calf and foot for the goal. Changes only
    /// rotations, which the animation controllers of the three bones rewrite every frame.
    class LegIkController : public SceneUtil::NodeCallback<LegIkController, osg::MatrixTransform*>
    {
    public:
        /// `calf` is a child of the thigh and `foot` of the calf; `objectRoot` is an ancestor of the thigh.
        LegIkController(osg::Node* objectRoot, osg::MatrixTransform* calf, osg::MatrixTransform* foot);

        /// `pelvisDrop` is what the pelvis was really lowered by; `legsYaw` the engine's turn of the lower body.
        void set(const FootGoal& goal, float pelvisDrop, float legsYaw);

        /// Empty before the first update.
        const std::optional<FootState>& getState() const { return mState; }

        void operator()(osg::MatrixTransform* thigh, osg::NodeVisitor* nv);

    private:
        // Descendants of the node that owns this callback and an ancestor of it: they outlive the callback
        osg::Node* mObjectRoot;
        osg::MatrixTransform* mCalf;
        osg::MatrixTransform* mFoot;
        FootGoal mGoal;
        float mPelvisDrop = 0.f;
        float mLegsYaw = 0.f;
        std::optional<FootState> mState;
    };
}

#endif
