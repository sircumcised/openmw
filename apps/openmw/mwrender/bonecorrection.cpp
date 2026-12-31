#include "bonecorrection.hpp"

#include <algorithm>
#include <cmath>

#include <osg/MatrixTransform>
#include <osg/NodeVisitor>
#include <osgAnimation/Bone>

#include <components/sceneutil/legik.hpp>

namespace MWRender
{
    namespace
    {
        // Ancestors of the node being updated, root first. They already have this frame's matrices.
        osg::NodePath ancestors(const osg::Node* node, const osg::NodeVisitor* nv)
        {
            osg::NodePath path = nv->getNodePath();
            if (!path.empty() && path.back() == node)
                path.pop_back();
            return path;
        }

        osg::Quat rotationOf(const osg::Matrixd& matrix)
        {
            osg::Matrixd unscaled; // getRotate() expects a matrix without scale
            unscaled.orthoNormalize(matrix);
            return unscaled.getRotate();
        }

        // `local` turned by `rotation`, which is given in the space `parent` maps to. Scale and translation stay.
        osg::Matrixd turned(const osg::Matrixd& local, const osg::Quat& rotation, const osg::Matrixd& parent)
        {
            const osg::Quat parentRotation = rotationOf(parent);
            osg::Matrixd result = local;
            result.setTrans(0.0, 0.0, 0.0);
            result.postMultRotate(parentRotation * rotation * parentRotation.inverse());
            result.setTrans(local.getTrans());
            return result;
        }

        // Heading of a direction, 0 = +Y, clockwise; empty when it is vertical
        std::optional<double> heading(const osg::Vec3d& direction)
        {
            if (direction.x() * direction.x() + direction.y() * direction.y() < 1e-4 * direction.length2())
                return std::nullopt;
            return std::atan2(direction.x(), direction.y());
        }

        // The toes of the Bip01 skeletons (human and beast) are on the +Y side of the foot bone
        osg::Vec3d toes(const osg::Matrixd& foot)
        {
            return osg::Matrixd::transform3x3(osg::Vec3d(0, 1, 0), foot);
        }
    }

    class BoneOverrideController::Undo : public SceneUtil::NodeCallback<Undo, osg::MatrixTransform*>
    {
    public:
        explicit Undo(std::shared_ptr<Applied> applied)
            : mApplied(std::move(applied))
        {
        }

        static void undo(Applied& applied, osg::MatrixTransform& node)
        {
            // Something else moved the bone since: leave it alone
            if (applied.mActive && node.getMatrix().getTrans() == applied.mAfter)
            {
                osg::Matrixd matrix = node.getMatrix();
                matrix.setTrans(applied.mBefore);
                node.setMatrix(matrix);
            }
            applied.mActive = false;
        }

        void operator()(osg::MatrixTransform* node, osg::NodeVisitor* nv)
        {
            undo(*mApplied, *node);
            traverse(node, nv);
        }

    private:
        std::shared_ptr<Applied> mApplied;
    };

    BoneOverrideController::BoneOverrideController(osg::Node* space)
        : mSpace(space)
        , mApplied(std::make_shared<Applied>())
        , mUndo(new Undo(mApplied))
    {
    }

    void BoneOverrideController::undo(osg::MatrixTransform& node) const
    {
        Undo::undo(*mApplied, node);
    }

    void BoneOverrideController::operator()(osg::MatrixTransform* node, osg::NodeVisitor* nv)
    {
        if (mRotation.zeroRotation() && mOffset == osg::Vec3f())
        {
            traverse(node, nv);
            return;
        }

        osg::NodePath path = ancestors(node, nv);
        if (mSpace)
        {
            const auto space = std::find(path.begin(), path.end(), mSpace);
            if (space != path.end())
                path.erase(path.begin(), space + 1);
        }
        const osg::Matrixd parent = osg::computeLocalToWorld(path);

        const osg::Matrixd animated = node->getMatrix();
        osg::Matrixd matrix = turned(animated, mRotation, parent);
        if (mOffset != osg::Vec3f())
        {
            const osg::Vec3d offset
                = osg::Matrixd::transform3x3(osg::Vec3d(mOffset), osg::Matrixd::inverse(parent));
            matrix.setTrans(animated.getTrans() + offset);
            *mApplied = Applied{ animated.getTrans(), matrix.getTrans(), true };
        }
        node->setMatrix(matrix);

        // Bones of osgAnimation skeletons keep a second matrix (same as in RotateController)
        if (auto* bone = dynamic_cast<osgAnimation::Bone*>(node))
        {
            if (const osgAnimation::Bone* boneParent = bone->getBoneParent())
                matrix *= boneParent->getMatrixInSkeletonSpace();
            bone->setMatrixInSkeletonSpace(matrix);
        }

        traverse(node, nv);
    }

    LegIkController::LegIkController(osg::Node* objectRoot, osg::MatrixTransform* calf, osg::MatrixTransform* foot)
        : mObjectRoot(objectRoot)
        , mCalf(calf)
        , mFoot(foot)
    {
    }

    void LegIkController::set(const FootGoal& goal, float pelvisDrop, float legsYaw)
    {
        mGoal = goal;
        mPelvisDrop = pelvisDrop;
        mLegsYaw = legsYaw;
    }

    void LegIkController::operator()(osg::MatrixTransform* thigh, osg::NodeVisitor* nv)
    {
        namespace LegIk = SceneUtil::LegIk;

        const osg::NodePath path = ancestors(thigh, nv);
        traverse(thigh, nv); // the animation of the three bones

        const auto root = std::find(path.begin(), path.end(), mObjectRoot);
        if (root == path.end())
            return;
        // Object space: the bones are rigid there. The actor's scale above it (race height and weight) is uneven.
        const osg::Matrixd objectToWorld = osg::computeLocalToWorld(osg::NodePath(path.begin(), root + 1));
        const osg::Matrixd worldToObject = osg::Matrixd::inverse(objectToWorld);
        const osg::Matrixd parent = osg::computeLocalToWorld(osg::NodePath(root + 1, path.end()));

        const osg::Matrixd thighObject = thigh->getMatrix() * parent;
        const osg::Matrixd calfObject = mCalf->getMatrix() * thighObject;
        const osg::Matrixd footObject = mFoot->getMatrix() * calfObject;
        const LegIk::Leg leg{ thighObject.getTrans(), calfObject.getTrans(), footObject.getTrans() };

        const osg::Vec3d animated = leg.mAnkle * objectToWorld + osg::Vec3d(0, 0, mPelvisDrop);
        const osg::Vec3d animatedToes = osg::Matrixd::transform3x3(toes(footObject), objectToWorld);
        const std::optional<double> animatedYaw = heading(animatedToes);
        FootState state{ animated, leg.mAnkle * objectToWorld, static_cast<float>(animatedYaw.value_or(0.0)) };

        osg::Vec3d wanted = mGoal.mPosition ? osg::Vec3d(*mGoal.mPosition) : animated;
        wanted.z() += mGoal.mLift;
        wanted = wanted * worldToObject;
        const double weight = std::clamp(mGoal.mWeight, 0.f, 1.f) * LegIk::goalConfidence(leg, wanted);
        if (weight <= 0.0)
        {
            mState = state;
            return;
        }

        const osg::Vec3d legsForward = osg::Quat(mLegsYaw, osg::Vec3d(0, 0, 1)) * osg::Vec3d(0, 1, 0);
        const osg::Vec3d forward = toes(footObject) + legsForward * 0.25;
        const LegIk::Solution solution = LegIk::solve(leg, leg.mAnkle + (wanted - leg.mAnkle) * weight, forward);

        // The foot keeps its animated orientation, then turns to the wanted heading and to the ground
        osg::Quat footTurn;
        if (mGoal.mYaw && animatedYaw)
            footTurn = osg::Quat(-LegIk::limitTwist(*mGoal.mYaw - *animatedYaw) * weight, osg::Vec3d(0, 0, 1));
        if (mGoal.mNormal)
            // A normal goes from world to object space with the transposed matrix
            footTurn = footTurn
                * LegIk::alignToGround(
                    osg::Matrixd::transform3x3(objectToWorld, osg::Vec3d(*mGoal.mNormal)), weight);

        thigh->setMatrix(turned(thigh->getMatrix(), solution.mThigh, parent));
        const osg::Matrixd newThigh = thigh->getMatrix() * parent;
        // The calf and the foot turn from their animated orientation, not from the one the new parent gives them
        const osg::Quat thighBack = solution.mThigh.inverse();
        mCalf->setMatrix(turned(mCalf->getMatrix(), thighBack * solution.mCalf, newThigh));
        const osg::Matrixd newCalf = mCalf->getMatrix() * newThigh;
        const osg::Quat calfBack = solution.mCalf.inverse();
        mFoot->setMatrix(turned(mFoot->getMatrix(), calfBack * footTurn, newCalf));
        const osg::Matrixd newFoot = mFoot->getMatrix() * newCalf;

        state.mPosition = newFoot.getTrans() * objectToWorld;
        if (const std::optional<double> yaw
            = heading(osg::Matrixd::transform3x3(toes(newFoot), objectToWorld)))
            state.mYaw = static_cast<float>(*yaw);
        mState = state;
    }
}
