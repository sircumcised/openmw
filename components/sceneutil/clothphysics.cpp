#include "clothphysics.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>

#include <osg/MatrixTransform>
#include <osg/NodeVisitor>
#include <osg/UserDataContainer>
#include <osg/observer_ptr>

#include <components/debug/debuglog.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/vfs/manager.hpp>

#include "bonephysics.hpp"
#include "clothsolver.hpp"
#include "clothworn.hpp"
#include "nodecallback.hpp"
#include "skeleton.hpp"
#include "workqueue.hpp"

namespace SceneUtil::Cloth
{
    namespace
    {
        constexpr double sUnits = 70; // game units in a metre
        // Most of a frame that counts: after a stall the cloth goes on, it does not catch up.
        constexpr double sMost = 0.05;
        // Metres the actor goes in one frame when it was put somewhere else.
        constexpr double sHop = 3;
        // Metres from the origin of the solver at which it is moved along: its numbers are floats.
        constexpr double sWide = 16;
        // Fits kept for actors who wear the same.
        constexpr std::size_t sMostFits = 256;
        const std::string sParent = "Bip01"; // of the bones of the cloth

        /// The document of a cloak, kept in its user data. Copies share it.
        class ClothCarrier : public osg::Object
        {
        public:
            ClothCarrier() = default;
            ClothCarrier(std::shared_ptr<const Document> document)
                : mDocument(std::move(document))
            {
            }
            ClothCarrier(const ClothCarrier& copy, const osg::CopyOp& copyop)
                : osg::Object(copy, copyop)
                , mDocument(copy.mDocument)
            {
            }
            META_Object(SceneUtil, ClothCarrier)

            std::shared_ptr<const Document> mDocument;
        };

        /// Fits the capsules to what is worn: takes about 7 ms.
        class Fit : public WorkItem
        {
        public:
            explicit Fit(Hair::Outfit&& outfit)
                : mOutfit(std::move(outfit))
            {
            }

            void doWork() override
            {
                try
                {
                    mCapsules = fitCapsules(mOutfit.mMesh, mOutfit.mRest);
                }
                catch (const std::exception& e)
                {
                    Log(Debug::Error) << "Error: a cloak could not be fitted: " << e.what();
                    mCapsules.clear();
                }
                mOutfit = {};
            }

            std::vector<Hair::BodySpec> mCapsules; // read them when the work is done

        private:
            Hair::Outfit mOutfit;
        };

        /// Main thread only.
        std::shared_ptr<Fit> fitFor(Hair::Outfit&& outfit)
        {
            static std::map<std::uint64_t, std::shared_ptr<Fit>> fits;
            const std::uint64_t key = outfit.mHash;
            if (const auto found = fits.find(key); found != fits.end())
                return found->second;
            if (fits.size() >= sMostFits)
                fits.clear(); // actors hold on to their own
            std::shared_ptr<Fit> fit = std::make_shared<Fit>(std::move(outfit));
            fits.emplace(key, fit);
            if (const std::shared_ptr<WorkQueue>& queue = Hair::getWorkQueue())
                queue->addWorkItem(fit, true);
            else
            {
                fit->doWork();
                fit->signalDone();
            }
            return fit;
        }

        /// From 12 numbers, row by row, for columns.
        template <class T>
        osg::Matrixd matrixOf(const T* m)
        {
            return osg::Matrixd(
                m[0], m[4], m[8], 0, m[1], m[5], m[9], 0, m[2], m[6], m[10], 0, m[3], m[7], m[11], 1);
        }

        class ClothController : public NodeCallback<ClothController, Skeleton*>
        {
        public:
            explicit ClothController(std::shared_ptr<const Document> document)
                : mDocument(document)
                , mCloak(std::in_place, document)
            {
            }
            // A copy of an actor is a picture of it: its cloak stays as it is.
            ClothController(const ClothController& copy, const osg::CopyOp& copyop)
                : NodeCallback(copy, copyop)
                , mBroken(true)
            {
            }
            META_Object(SceneUtil, ClothController)
            ClothController()
                : mBroken(true)
            {
            }

            void setWorn(Skeleton& skeleton, const std::vector<Hair::Part>& parts)
            {
                if (mBroken)
                    return;
                Hair::Outfit outfit;
                if (!Hair::readOutfit(skeleton, parts, outfit))
                {
                    Log(Debug::Warning) << "Warning: a cloak on a skeleton without a file or without Bip01 Head";
                    return;
                }
                std::shared_ptr<Fit> fit = fitFor(std::move(outfit));
                if (fit == mFit)
                    return;
                mFit = std::move(fit);
                mTaken = false;
            }

            void operator()(Skeleton* skeleton, osg::NodeVisitor* nv)
            {
                traverse(skeleton, nv);
                if (mBroken || nv->getFrameStamp() == nullptr || skeleton->skipsUpdate(nv->getTraversalNumber()))
                    return;
                try
                {
                    update(*skeleton, *nv);
                }
                catch (const std::exception& e)
                {
                    Log(Debug::Error) << "Error: a cloak stops: " << e.what();
                    mBroken = true;
                }
            }

        private:
            struct Capsule
            {
                Bone* mFrom;
                Bone* mTo;
                osg::Vec3d mA;
                osg::Vec3d mB;
                float mRadiusA;
                float mRadiusB;
            };

            static Bone* boneOf(Skeleton& skeleton, const std::string& name)
            {
                Bone* const bone = skeleton.getBone(name);
                if (bone == nullptr)
                    throw std::runtime_error("no bone " + name);
                return bone;
            }

            void resolve(Skeleton& skeleton)
            {
                for (const std::string& name : mDocument->mBodyBones)
                    mBody.push_back(boneOf(skeleton, name));
                for (std::size_t b = 0; b < mDocument->bones(); ++b)
                {
                    mBones.push_back(boneOf(skeleton, boneName(b)));
                    // Where the bone stands in the cut cloth, its own units those of the game.
                    mFrames.push_back(osg::Matrixd::scale(1 / sUnits, 1 / sUnits, 1 / sUnits)
                        * matrixOf(&mDocument->mBoneCut[b * sMatrix]));
                }
                mParent = boneOf(skeleton, sParent);
                for (const Bone* bone : mBones)
                    if (bone->mNode->getNumParents() == 0 || bone->mNode->getParent(0) != mParent->mNode)
                        throw std::runtime_error(bone->mNode->getName() + " is no child of " + sParent);
            }

            /// Takes over the capsules of a fit that is done. Whether there are new ones.
            bool take(Skeleton& skeleton)
            {
                if (mTaken || !mFit || !mFit->isDone())
                    return false;
                mTaken = true;
                mCapsules.clear();
                for (const Hair::BodySpec& spec : mFit->mCapsules)
                    mCapsules.push_back({ boneOf(skeleton, spec.mBone), boneOf(skeleton, spec.mToBone),
                        osg::Vec3d(spec.mOffsetA[0], spec.mOffsetA[1], spec.mOffsetA[2]),
                        osg::Vec3d(spec.mOffsetB[0], spec.mOffsetB[1], spec.mOffsetB[2]),
                        static_cast<float>(spec.mRadiusA / sUnits), static_cast<float>(spec.mRadiusB / sUnits) });
                mFitted = true;
                return true;
            }

            /// The actor as it stands now, in the space of the solver.
            void lay(const osg::Matrixd& out, Moment& to) const
            {
                const osg::Vec3d at = out.getTrans();
                // The actor faces ahead along its own y, which is -Z here.
                to.mRoot = { at.x(), at.y(), at.z(), std::atan2(-out(1, 0), -out(1, 2)) };
                // The feet, also in a jump: the hem hangs 25 cm above them.
                to.mGround = at.y();
                to.mPose.resize(mBody.size() * sMatrix);
                for (std::size_t b = 0; b < mBody.size(); ++b)
                {
                    const osg::Matrixd bone = osg::Matrixd(mBody[b]->mMatrixInSkeletonSpace) * out;
                    const double* const m = bone.ptr();
                    const float* const offset = &mDocument->mOffsets[b * 16];
                    for (std::size_t row = 0; row < 3; ++row)
                        for (std::size_t col = 0; col < 4; ++col)
                        {
                            const float* const o = offset + col * 4;
                            to.mPose[b * sMatrix + row * 4 + col]
                                = m[row] * o[0] + m[row + 4] * o[1] + m[row + 8] * o[2] + m[row + 12] * o[3];
                        }
                }
                to.mBodies.resize(mCapsules.size() * sBodyStride);
                for (std::size_t c = 0; c < mCapsules.size(); ++c)
                {
                    const Capsule& capsule = mCapsules[c];
                    float* const place = &to.mBodies[c * sBodyStride];
                    const osg::Vec3d a = capsule.mA * osg::Matrixd(capsule.mFrom->mMatrixInSkeletonSpace) * out;
                    const osg::Vec3d b = capsule.mB * osg::Matrixd(capsule.mTo->mMatrixInSkeletonSpace) * out;
                    for (int n = 0; n < 3; ++n)
                    {
                        place[n] = static_cast<float>(a[n]);
                        place[4 + n] = static_cast<float>(b[n]);
                    }
                    place[3] = capsule.mRadiusA;
                    place[7] = capsule.mRadiusB;
                }
            }

            void update(Skeleton& skeleton, osg::NodeVisitor& nv)
            {
                const double time = nv.getFrameStamp()->getSimulationTime();
                const osg::NodePathList paths = skeleton.getParentalNodePaths();
                if (paths.empty())
                    return;
                if (mParent == nullptr)
                    resolve(skeleton);
                const bool fresh = take(skeleton);

                // The body of this frame: meshes that asked for its bones before may have seen only a part of the pose.
                skeleton.dirtyBoneMatrices();
                skeleton.updateBoneMatrices(nv.getTraversalNumber());
                const osg::Matrixd world = osg::computeLocalToWorld(paths[0]);

                // Far from the camera, and until it is known what the actor wears, the cloak only follows the body.
                const bool stiff = !mFitted || BonePhysicsController::isFar(osg::Vec3f(world.getTrans()));
                const double seconds = std::clamp(time - mTime, 0.0, sMost);
                mTime = time;
                if (mStarted && !stiff && !mStiff && !fresh && seconds == 0)
                    return;

                rebase();
                const osg::Matrixd out = Hair::toSolverSpace(world, mOrigin);
                std::swap(mLast, mNext);
                lay(out, mNext);
                if (stiff)
                {
                    mStiff = true;
                    mCloak->stiffBones(mNext.mPose, mShown);
                    write(out);
                    skeleton.dirtyBoneMatrices();
                    return;
                }

                double hop = 0;
                for (std::size_t n = 0; n < 3; ++n)
                    hop = std::max(hop, std::abs(mNext.mRoot[n] - mLast.mRoot[n]));
                if (!mStarted || mStiff || hop > sHop)
                    begin();
                else
                {
                    if (fresh)
                    {
                        mLast.mBodies = mNext.mBodies;
                        mCloak->setBodies(mNext.mBodies);
                    }
                    run(seconds);
                }
                mCloak->bones(mLeft / sStep, mNext.mRoot, mShown);
                if (std::any_of(mShown.begin(), mShown.end(), [](double x) { return !std::isfinite(x); }))
                {
                    if (!std::exchange(mWarned, true))
                        Log(Debug::Warning) << "Warning: a cloak lost its numbers and starts again";
                    begin();
                    mCloak->stiffBones(mNext.mPose, mShown);
                }
                write(out);
                skeleton.dirtyBoneMatrices();
            }

            void run(double seconds)
            {
                Hair::getWind(mCloak->air().mWind.mSpeed, mCloak->air().mWind.mHeading);
                const double left = mLeft;
                mLeft += seconds;
                // Sums of broken numbers end a little under a whole step.
                for (int step = 1; mLeft > sStep - 1e-9; ++step)
                {
                    mLeft = std::max(0.0, mLeft - sStep);
                    const double share = seconds > 0 ? std::clamp((step * sStep - left) / seconds, 0.0, 1.0) : 1.0;
                    between(mLast, mNext, share, mMoment);
                    mCloak->step(mMoment);
                }
            }

            /// The cloak lies on the actor as it was modelled, at rest.
            void begin()
            {
                mCloak->reset(mNext);
                mLeft = 0;
                mStarted = true;
                mStiff = false;
            }

            void rebase()
            {
                const std::array<double, 4>& root = mNext.mRoot;
                if (std::max({ std::abs(root[0]), std::abs(root[1]), std::abs(root[2]) }) < sWide)
                    return;
                const std::array<double, 3> way{ -root[0], -root[1], -root[2] };
                mCloak->shift(way);
                for (std::size_t n = 0; n < 3; ++n)
                {
                    mOrigin[static_cast<int>(n)] -= way[n];
                    mNext.mRoot[n] += way[n];
                    for (std::size_t k = n * 4 + 3; k < mNext.mPose.size(); k += sMatrix)
                        mNext.mPose[k] += way[n];
                    for (std::size_t k = n; k < mNext.mBodies.size(); k += 4)
                        mNext.mBodies[k] = static_cast<float>(mNext.mBodies[k] + way[n]);
                }
                mNext.mGround += way[1];
            }

            void write(const osg::Matrixd& out)
            {
                const osg::Matrixd back
                    = osg::Matrixd::inverse(osg::Matrixd(mParent->mMatrixInSkeletonSpace) * out);
                for (std::size_t b = 0; b < mBones.size(); ++b)
                    mBones[b]->mNode->setMatrix(mFrames[b] * matrixOf(&mShown[b * sMatrix]) * back);
            }

            std::shared_ptr<const Document> mDocument;
            std::optional<Cloak> mCloak;
            std::shared_ptr<Fit> mFit; // to what the actor wears now
            bool mTaken = false; // whether mCapsules are those of mFit
            bool mFitted = false; // whether there was ever one
            bool mBroken = false;
            bool mWarned = false;
            // The bones of the skeleton live as long as it does.
            std::vector<Bone*> mBody;
            std::vector<Bone*> mBones;
            std::vector<osg::Matrixd> mFrames;
            Bone* mParent = nullptr;
            std::vector<Capsule> mCapsules;
            Moment mLast; // the frame before
            Moment mNext; // this frame
            Moment mMoment;
            osg::Vec3d mOrigin; // of the solver, in its own axes, metres
            std::vector<double> mShown; // x12 a bone, from the cut cloth to where it is
            double mTime = 0;
            double mLeft = 0; // waiting for the next step
            bool mStarted = false;
            bool mStiff = false;
        };

        /// Takes the controller off the skeleton when the cloak goes.
        class ClothRunning : public osg::Object
        {
        public:
            ClothRunning() = default;
            ClothRunning(const ClothRunning&, const osg::CopyOp&)
                : osg::Object(true)
            {
                // the original stops the cloth
            }
            META_Object(SceneUtil, ClothRunning)

            ~ClothRunning() override
            {
                osg::ref_ptr<Skeleton> skeleton;
                if (mController && mSkeleton.lock(skeleton))
                    skeleton->removeUpdateCallback(mController);
            }

            osg::ref_ptr<ClothController> mController;
            osg::observer_ptr<Skeleton> mSkeleton;
        };

        class KeepBones : public osg::NodeVisitor
        {
        public:
            explicit KeepBones(std::set<std::string>&& names)
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
                , mMissing(std::move(names))
            {
            }
            void apply(osg::MatrixTransform& node) override
            {
                if (mMissing.erase(node.getName()) > 0)
                    node.setDataVariance(osg::Object::DYNAMIC);
                traverse(node);
            }
            std::set<std::string> mMissing;
        };
    }

    bool attachDocument(osg::Node& model, const VFS::Manager& vfs, std::string_view modelPath)
    {
        const VFS::Path::Normalized path(std::string(modelPath) + ".cloth");
        if (!vfs.exists(path))
            return false;
        try
        {
            const std::string bytes(std::istreambuf_iterator<char>(*vfs.get(path)), {});
            const auto document = std::make_shared<const Document>(parseDocument(bytes));
            std::set<std::string> names;
            for (std::size_t b = 0; b < document->bones(); ++b)
                names.insert(boneName(b));
            KeepBones keep(std::move(names));
            model.accept(keep);
            if (!keep.mMissing.empty())
                throw std::runtime_error("the model has no bone " + *keep.mMissing.begin());
            model.getOrCreateUserDataContainer()->addUserObject(new ClothCarrier(document));
            return true;
        }
        catch (const std::exception& e)
        {
            Log(Debug::Error) << "Error: " << path << ": " << e.what();
            return false;
        }
    }

    osg::ref_ptr<osg::Object> start(const osg::Node& part, Skeleton& skeleton)
    {
        const osg::UserDataContainer* data = part.getUserDataContainer();
        for (unsigned int i = 0; data != nullptr && i < data->getNumUserObjects(); ++i)
            if (const auto* carrier = dynamic_cast<const ClothCarrier*>(data->getUserObject(i)))
            {
                osg::ref_ptr<ClothRunning> running = new ClothRunning;
                running->mController = new ClothController(carrier->mDocument);
                running->mSkeleton = &skeleton;
                skeleton.addUpdateCallback(running->mController);
                return running;
            }
        return nullptr;
    }

    void setWorn(Skeleton& skeleton, const std::vector<Hair::Part>& parts)
    {
        for (osg::Callback* callback = skeleton.getUpdateCallback(); callback != nullptr;
             callback = callback->getNestedCallback())
            if (auto* controller = dynamic_cast<ClothController*>(callback))
                controller->setWorn(skeleton, parts);
    }

    VFS::Path::Normalized cutFor(const VFS::Manager& vfs, VFS::Path::NormalizedView model, std::string_view cuirass)
    {
        const VFS::Path::Normalized path(std::string(model.value()) + ".cuts");
        if (!vfs.exists(path))
            return {};
        const std::string text(std::istreambuf_iterator<char>(*vfs.get(path)), {});
        const std::string found = findCut(text, Misc::StringUtils::lowerCase(cuirass));
        if (found.empty())
            return {};
        const VFS::Path::Normalized cut("meshes/" + found);
        if (vfs.exists(cut))
            return cut;
        Log(Debug::Warning) << "Warning: " << path << ": no model " << cut;
        return {};
    }
}
