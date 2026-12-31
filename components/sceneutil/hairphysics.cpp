#include "hairphysics.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>

#include <osg/Geometry>
#include <osg/MatrixTransform>
#include <osg/NodeVisitor>
#include <osg/TriangleIndexFunctor>
#include <osg/UserDataContainer>
#include <osg/observer_ptr>

#include <yaml-cpp/yaml.h>

#include <components/debug/debuglog.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/pathutil.hpp>

#include "bonephysics.hpp"
#include "hairsolver.hpp"
#include "hairworn.hpp"
#include "nodecallback.hpp"
#include "riggeometry.hpp"
#include "skeleton.hpp"
#include "templateref.hpp"
#include "workqueue.hpp"

namespace SceneUtil::Hair
{
    namespace
    {
        constexpr double sUnits = 70; // game units in a metre
        constexpr double sStep = 1.0 / 60;
        // Most of a frame that counts: after a stall the hair goes on, it does not catch up.
        constexpr double sMost = 0.05;
        // Metres the head goes in one frame when the actor was put somewhere else.
        constexpr double sHop = 3;
        // Metres from the origin of the solver at which it is moved along: its numbers are floats.
        constexpr double sWide = 16;
        // m/s of wind at a wind speed of 1 in the weather settings, and the steps it changes in. The eddies are read at a
        // place that depends on speed and time: a speed that crept up would make them flicker.
        constexpr double sGale = 10;
        constexpr double sWindStep = 0.5;
        // Fits kept for actors who wear the same.
        constexpr std::size_t sMostFits = 256;

        /// Turns (x y z w) of the bones of an actor who stands with a one-handed weapon, seen from the bone before. Hair is
        /// fitted in this pose. From idle1h, as the page nmtools/cloth-studio does it.
        const std::map<std::string, osg::Quat>& standing()
        {
            static const std::map<std::string, osg::Quat> turns{
                { "bip01", { 0.00153, 0.00153, 0.691318, 0.722548 } },
                { "bip01 pelvis", { 0.491199, 0.491199, 0.508649, -0.508649 } },
                { "bip01 spine", { 0.01998, -0.04354, 0.05545, 0.997312 } },
                { "bip01 spine1", { -0.06539, 0.01385, 0.0009, 0.997763 } },
                { "bip01 spine2", { -0.00062, -0.02304, 0.02617, -0.999392 } },
                { "bip01 neck", { 0, 0, -0.04798, -0.998848 } },
                { "bip01 head", { -0.03449, 0.00872, 0.04595, -0.99831 } },
                { "bip01 l clavicle", { -0.639238, -0.01941, -0.764708, -0.07887 } },
                { "bip01 l upperarm", { 0.18133, 0.46539, -0.03682, 0.86555 } },
                { "bip01 l forearm", { -0.04634, 0.06317, 0.434109, -0.897447 } },
                { "bip01 r clavicle", { -0.634702, 0.04598, 0.770483, -0.03735 } },
                { "bip01 r upperarm", { 0.04049, -0.509167, 0.112699, 0.852296 } },
                { "bip01 r forearm", { 0, 0, 0.310119, -0.950698 } },
            };
            return turns;
        }

        std::shared_ptr<WorkQueue>& workQueue()
        {
            static std::shared_ptr<WorkQueue> queue;
            return queue;
        }

        struct Air
        {
            double mSpeed = 0; // m/s
            double mHeading = 20; // degrees, as WindSettings has it
        };
        Air& air()
        {
            static Air air;
            return air;
        }

        osg::Vec3d osgVec(const Vec3& v)
        {
            return osg::Vec3d(v[0], v[1], v[2]);
        }

        Vec3 plain(const osg::Vec3d& v)
        {
            return { v.x(), v.y(), v.z() };
        }

        /// The document of a hair model, kept in its user data. Copies share it.
        class Carrier : public osg::Object
        {
        public:
            Carrier() = default;
            Carrier(std::shared_ptr<const Document> document)
                : mDocument(std::move(document))
            {
            }
            Carrier(const Carrier& copy, const osg::CopyOp& copyop)
                : osg::Object(copy, copyop)
                , mDocument(copy.mDocument)
            {
            }
            META_Object(SceneUtil, Carrier)

            std::shared_ptr<const Document> mDocument;
        };

        // ---- rest pose

        struct RestNode
        {
            std::string mName; // lower case
            int mParent = -1;
            int mBone = -1; // nearest node from here up that is a bone of the body
            osg::Matrixd mLocal;
            osg::Matrixd mAt; // in the space of the actor
        };

        /// The nodes of a skeleton as the file has them, each after its parent.
        class CollectRest : public osg::NodeVisitor
        {
        public:
            CollectRest()
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
            {
            }

            void apply(osg::MatrixTransform& node) override
            {
                RestNode rest;
                rest.mName = Misc::StringUtils::lowerCase(node.getName());
                rest.mParent = mParent;
                rest.mLocal = node.getMatrix();
                rest.mAt = mParent < 0 ? rest.mLocal : rest.mLocal * mNodes[static_cast<std::size_t>(mParent)].mAt;
                const int own = static_cast<int>(mNodes.size());
                if (rest.mName.starts_with("bip01"))
                    rest.mBone = own;
                else if (mParent >= 0)
                    rest.mBone = mNodes[static_cast<std::size_t>(mParent)].mBone;
                mNodes.push_back(std::move(rest));
                const int before = std::exchange(mParent, own);
                traverse(node);
                mParent = before;
            }

            std::vector<RestNode> mNodes;

        private:
            int mParent = -1;
        };

        /// The skeleton's own file, which nothing has posed.
        std::vector<RestNode> restOf(osg::Node& skeleton)
        {
            std::vector<const osg::Node*> places{ &skeleton };
            if (const osg::Group* group = skeleton.asGroup())
                for (unsigned int i = 0; i < group->getNumChildren(); ++i)
                    places.push_back(group->getChild(i));
            for (const osg::Node* place : places)
            {
                const osg::UserDataContainer* data = place->getUserDataContainer();
                for (unsigned int i = 0; data != nullptr && i < data->getNumUserObjects(); ++i)
                {
                    const auto* ref = dynamic_cast<const SceneUtil::TemplateRef*>(data->getUserObject(i));
                    const osg::Node* file = ref != nullptr && ref->get() != nullptr ? ref->get()->asNode() : nullptr;
                    if (file == nullptr)
                        continue;
                    CollectRest collect;
                    const_cast<osg::Node*>(file)->accept(collect);
                    if (std::any_of(collect.mNodes.begin(), collect.mNodes.end(),
                            [](const RestNode& node) { return node.mName == "bip01 head"; }))
                        return std::move(collect.mNodes);
                }
            }
            return {};
        }

        RestBone restBone(const RestNode& node)
        {
            RestBone bone;
            bone.mPlace = plain(node.mAt.getTrans());
            for (int k = 0; k < 3; ++k)
            {
                osg::Vec3d axis(node.mAt(k, 0), node.mAt(k, 1), node.mAt(k, 2));
                axis.normalize();
                bone.mAxes[static_cast<std::size_t>(k)] = plain(axis);
            }
            return bone;
        }

        const RestNode* find(const std::vector<RestNode>& nodes, std::string_view name)
        {
            const auto it
                = std::find_if(nodes.begin(), nodes.end(), [&](const RestNode& node) { return node.mName == name; });
            return it == nodes.end() ? nullptr : &*it;
        }

        // ---- what is worn

        struct Triangles
        {
            std::vector<std::uint32_t>* mOut = nullptr;
            std::uint32_t mFirst = 0;
            void operator()(unsigned int a, unsigned int b, unsigned int c) const
            {
                mOut->insert(mOut->end(), { mFirst + a, mFirst + b, mFirst + c });
            }
        };

        /// Puts the meshes of one part into the mesh of all, as they are in the rest pose.
        class CollectWorn : public osg::NodeVisitor
        {
        public:
            CollectWorn(const std::vector<RestNode>& rest, WornMesh& mesh)
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
                , mRest(rest)
                , mMesh(mesh)
            {
            }

            void collect(const Part& part)
            {
                // A part that is not skinned hangs from a node of the skeleton.
                mPlate = part.mPlate;
                mHolder = nullptr;
                mAt.makeIdentity();
                for (const osg::Node* node = part.mNode; node->getNumParents() > 0 && mHolder == nullptr;)
                {
                    node = node->getParent(0);
                    if (dynamic_cast<const Skeleton*>(node) != nullptr)
                        break;
                    mHolder = find(mRest, Misc::StringUtils::lowerCase(node->getName()));
                }
                if (mHolder != nullptr)
                    mAt = mHolder->mAt;
                part.mNode->accept(*this);
            }

            void apply(osg::Transform& node) override
            {
                const osg::Matrixd before = mAt;
                node.computeLocalToWorldMatrix(mAt, this);
                traverse(node);
                mAt = before;
            }

            void apply(osg::Drawable& drawable) override
            {
                if (const auto* rig = dynamic_cast<const RigGeometry*>(&drawable))
                    addSkinned(*rig);
                else if (const osg::Geometry* geometry = drawable.asGeometry())
                    addRigid(*geometry);
            }

        private:
            int bone(const std::string& name)
            {
                const auto it = std::find(mMesh.mBones.begin(), mMesh.mBones.end(), name);
                if (it != mMesh.mBones.end())
                    return static_cast<int>(it - mMesh.mBones.begin());
                mMesh.mBones.push_back(name);
                return static_cast<int>(mMesh.mBones.size()) - 1;
            }

            void addTriangles(const osg::Geometry& geometry, std::size_t first)
            {
                osg::TriangleIndexFunctor<Triangles> triangles;
                triangles.mOut = &mMesh.mTriangles;
                triangles.mFirst = static_cast<std::uint32_t>(first);
                geometry.accept(triangles);
            }

            void addRigid(const osg::Geometry& geometry)
            {
                const auto* places = dynamic_cast<const osg::Vec3Array*>(geometry.getVertexArray());
                if (places == nullptr || mHolder == nullptr || mHolder->mBone < 0)
                    return;
                const int main = bone(mRest[static_cast<std::size_t>(mHolder->mBone)].mName);
                const std::size_t first = mMesh.mPlaces.size();
                for (const osg::Vec3f& place : *places)
                    mMesh.mPlaces.push_back(plain(osg::Vec3d(place) * mAt));
                mMesh.mMain.resize(mMesh.mPlaces.size(), main);
                mMesh.mPlate.resize(mMesh.mPlaces.size(), mPlate);
                addTriangles(geometry, first);
            }

            void addSkinned(const RigGeometry& rig)
            {
                const osg::ref_ptr<osg::Geometry> geometry = rig.getSourceGeometry();
                const auto* places
                    = geometry ? dynamic_cast<const osg::Vec3Array*>(geometry->getVertexArray()) : nullptr;
                if (places == nullptr || rig.getBoneInfo() == nullptr)
                    return;
                std::vector<std::pair<int, osg::Matrixd>> bones;
                for (const RigGeometry::BoneInfo& info : *rig.getBoneInfo())
                {
                    const RestNode* node = find(mRest, Misc::StringUtils::lowerCase(info.mName));
                    if (node == nullptr)
                        bones.emplace_back(-1, osg::Matrixd());
                    else
                        bones.emplace_back(
                            node->mBone < 0 ? -1 : bone(mRest[static_cast<std::size_t>(node->mBone)].mName),
                            osg::Matrixd(info.mInvBindMatrix) * node->mAt);
                }
                const std::size_t first = mMesh.mPlaces.size();
                mMesh.mPlaces.resize(first + places->size());
                mMesh.mMain.resize(mMesh.mPlaces.size(), -1);
                mMesh.mPlate.resize(mMesh.mPlaces.size(), mPlate);
                for (const auto& [weights, vertices] : *rig.getInfluences())
                {
                    int main = -1;
                    float most = 0;
                    for (const auto& [index, weight] : weights)
                        if (weight > most)
                        {
                            most = weight;
                            main = bones[index].first;
                        }
                    for (const unsigned short vertex : vertices)
                    {
                        osg::Vec3d place;
                        for (const auto& [index, weight] : weights)
                            place += osg::Vec3d((*places)[vertex]) * bones[index].second * weight;
                        mMesh.mPlaces[first + vertex] = plain(place);
                        mMesh.mMain[first + vertex] = main;
                    }
                }
                addTriangles(*geometry, first);
            }

            const std::vector<RestNode>& mRest;
            WornMesh& mMesh;
            const RestNode* mHolder = nullptr;
            osg::Matrixd mAt;
            char mPlate = 0;
        };

        // ---- places

        /// From the space of the actor to the space of the solver: metres, Y up. `world` puts the actor into the world;
        /// its size is taken out, so that a tall Nord has the hair of any Nord.
        osg::Matrixd toSolver(const osg::Matrixd& world, const osg::Vec3d& origin)
        {
            osg::Matrixd out;
            double size = 1;
            osg::Vec3d axes[3];
            for (int row = 0; row < 3; ++row)
            {
                axes[row].set(world(row, 0), world(row, 1), world(row, 2));
                size *= axes[row].normalize();
            }
            size = std::cbrt(size);
            const auto put = [&](int row, const osg::Vec3d& v, const osg::Vec3d& less) {
                out(row, 0) = v.x() / sUnits - less.x();
                out(row, 1) = v.z() / sUnits - less.y();
                out(row, 2) = -v.y() / sUnits - less.z();
            };
            for (int row = 0; row < 3; ++row)
                put(row, axes[row], osg::Vec3d());
            put(3, world.getTrans() / (size > 0 ? size : 1), origin);
            return out;
        }

        /// Head, bodies and points of the plates at one moment, in the space of the solver.
        struct Moment
        {
            Pose mHead{ 0, 0, 0, 0, 0, 0, 1 };
            std::vector<double> mBodies; // as Bodies has them
            std::vector<double> mPoints; // x3
            std::vector<double> mNormals; // x3
        };

        /// `place(bone)`: the matrix of a bone of `worn` in the space of the solver, by its lower-case name.
        template <class Place>
        void lay(const Worn& worn, Place&& place, Moment& out)
        {
            out.mBodies.resize(worn.mBodies.size() * Bodies::sStride);
            out.mPoints.resize(worn.mPlates.size() * 3);
            out.mNormals.resize(worn.mPlates.size() * 3);
            for (std::size_t c = 0; c < worn.mBodies.size(); ++c)
            {
                const BodySpec& body = worn.mBodies[c];
                double* to = &out.mBodies[c * Bodies::sStride];
                const osg::Vec3d a = osgVec(body.mOffsetA) * place(body.mBone);
                const osg::Vec3d b = osgVec(body.mOffsetB) * place(body.mToBone);
                for (int d = 0; d < 3; ++d)
                {
                    to[d] = a[d];
                    to[4 + d] = b[d];
                }
                to[3] = body.mRadiusA / sUnits;
                to[7] = body.mRadiusB / sUnits;
            }
            for (std::size_t p = 0; p < worn.mPlates.size(); ++p)
            {
                const PlatePoint& point = worn.mPlates[p];
                const osg::Matrixd& matrix = place(point.mBone);
                const osg::Vec3d at = osgVec(point.mPlace) * matrix;
                osg::Vec3d normal = osg::Matrixd::transform3x3(osgVec(point.mNormal), matrix);
                normal.normalize();
                for (int d = 0; d < 3; ++d)
                {
                    out.mPoints[p * 3 + d] = at[d];
                    out.mNormals[p * 3 + d] = normal[d];
                }
            }
        }

        void fill(Floats& out, const std::vector<double>& from, const std::vector<double>& to, double share)
        {
            for (std::size_t k = 0; k < to.size(); ++k)
                out.set(k, from[k] + (to[k] - from[k]) * share);
        }

        // ---- fit

        /// Fits bodies and hair to what is worn: takes about a tenth of a second.
        class Fit : public WorkItem
        {
        public:
            Fit(std::shared_ptr<const Document> document, WornMesh&& mesh, std::vector<RestNode>&& rest)
                : mDocument(std::move(document))
                , mMesh(std::move(mesh))
                , mRest(std::move(rest))
            {
            }

            void doWork() override
            {
                try
                {
                    run();
                }
                catch (const std::exception& e)
                {
                    Log(Debug::Error) << "Error: hair could not be fitted: " << e.what();
                    mWorn = {};
                    mShape = {};
                }
                mMesh = {};
                mRest = {};
            }

            // Read them when the work is done.
            Worn mWorn;
            Floats mShape;

        private:
            void run()
            {
                RestPose rest;
                std::map<std::string, osg::Matrixd> stands; // in the space of the solver
                const osg::Matrixd out = toSolver(osg::Matrixd(), osg::Vec3d());
                std::vector<osg::Matrixd> at;
                at.reserve(mRest.size());
                for (const RestNode& node : mRest)
                {
                    osg::Matrixd local = node.mLocal;
                    if (const auto turn = standing().find(node.mName); turn != standing().end())
                    {
                        local.makeRotate(turn->second);
                        local.setTrans(node.mLocal.getTrans());
                    }
                    at.push_back(node.mParent < 0 ? local : local * at[static_cast<std::size_t>(node.mParent)]);
                    if (!node.mName.starts_with("bip01"))
                        continue;
                    stands.emplace(node.mName, at.back() * out);
                    rest.emplace(node.mName, restBone(node));
                }
                Worn worn = fitWorn(mMesh, rest);

                HairSolver solver(*mDocument);
                Moment moment;
                lay(worn, [&](const std::string& bone) -> const osg::Matrixd& { return stands.at(bone); }, moment);
                Bodies bodies;
                bodies.resize(static_cast<int>(worn.mBodies.size()));
                fill(bodies.mNow, moment.mBodies, moment.mBodies, 1);
                bodies.mBefore = bodies.mNow;
                Surface surface;
                surface.resize(static_cast<int>(worn.mPlates.size()), static_cast<int>(worn.mPlates.size()));
                fill(surface.mNow, moment.mPoints, moment.mPoints, 1);
                fill(surface.mNormal, moment.mNormals, moment.mNormals, 1);
                surface.mBefore = surface.mNow;
                const osg::Matrixd& head = stands.at(Misc::StringUtils::lowerCase(mDocument->mHead));
                solver.fit(poseOf(head.ptr()), sStep, bodies, &surface);
                mShape = solver.locks().mShape;
                mWorn = std::move(worn);
            }

            std::shared_ptr<const Document> mDocument;
            WornMesh mMesh;
            std::vector<RestNode> mRest;
        };

        class Hash
        {
        public:
            template <class T>
            void add(const std::vector<T>& values)
            {
                const auto* bytes = reinterpret_cast<const unsigned char*>(values.data());
                const std::size_t size = values.size() * sizeof(T);
                std::size_t i = 0;
                for (; i + 8 <= size; i += 8)
                {
                    std::uint64_t word;
                    std::copy_n(bytes + i, 8, reinterpret_cast<unsigned char*>(&word));
                    mix(word);
                }
                for (; i < size; ++i)
                    mix(bytes[i]);
                mix(size);
            }
            std::uint64_t get() const { return mValue; }

        private:
            void mix(std::uint64_t word)
            {
                mValue = (mValue ^ word) * 0x9e3779b97f4a7c15u;
                mValue ^= mValue >> 29;
            }
            std::uint64_t mValue = 0xcbf29ce484222325u;
        };

        std::uint64_t hashOf(const WornMesh& mesh, const std::vector<RestNode>& rest)
        {
            Hash hash;
            hash.add(mesh.mPlaces);
            hash.add(mesh.mTriangles);
            hash.add(mesh.mMain);
            hash.add(mesh.mPlate);
            std::vector<double> places;
            for (const RestNode& node : rest)
                places.insert(places.end(), node.mAt.ptr(), node.mAt.ptr() + 16);
            hash.add(places);
            return hash.get();
        }

        /// Fits by document and what is worn. Main thread only.
        std::shared_ptr<Fit> fitFor(const std::shared_ptr<const Document>& document, WornMesh&& mesh, std::vector<RestNode>&& rest)
        {
            static std::map<std::pair<std::shared_ptr<const Document>, std::uint64_t>, std::shared_ptr<Fit>> fits;
            const auto key = std::make_pair(document, hashOf(mesh, rest));
            if (const auto found = fits.find(key); found != fits.end())
                return found->second;
            if (fits.size() >= sMostFits)
                fits.clear(); // actors hold on to their own
            std::shared_ptr<Fit> fit = std::make_shared<Fit>(document, std::move(mesh), std::move(rest));
            fits.emplace(key, fit);
            if (const std::shared_ptr<WorkQueue>& queue = workQueue())
                queue->addWorkItem(fit, true);
            else
            {
                fit->doWork();
                fit->signalDone();
            }
            return fit;
        }

        // ---- the hair of one actor

        class Controller : public NodeCallback<Controller, Skeleton*>
        {
        public:
            explicit Controller(std::shared_ptr<const Document> document)
                : mDocument(std::move(document))
                , mSolver(std::in_place, *mDocument)
            {
                mSolver->mWind = std::make_shared<Wind>(mSolver->locks());
            }
            // A copy of an actor is a picture of it: its hair stays as it is.
            Controller(const Controller& copy, const osg::CopyOp& copyop)
                : NodeCallback(copy, copyop)
                , mBroken(true)
            {
            }
            META_Object(SceneUtil, Controller)
            Controller()
                : mBroken(true)
            {
            }

            void setWorn(Skeleton& skeleton, const std::vector<Part>& parts)
            {
                if (mBroken)
                    return;
                std::vector<RestNode> rest = restOf(skeleton);
                if (rest.empty())
                {
                    Log(Debug::Warning) << "Warning: hair on a skeleton without a file or without Bip01 Head";
                    return;
                }
                WornMesh mesh;
                CollectWorn collect(rest, mesh);
                for (const Part& part : parts)
                    if (part.mNode != nullptr)
                        collect.collect(part);
                std::shared_ptr<Fit> fit = fitFor(mDocument, std::move(mesh), std::move(rest));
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
                    Log(Debug::Error) << "Error: hair stops: " << e.what();
                    mBroken = true;
                }
            }

        private:
            struct Lock
            {
                Bone* mBone; // the bones of the skeleton live as long as it does
                osg::Quat mRest; // seen from the head
                osg::Quat mBefore; // of the bone before
                osg::Vec3d mPlace;
            };

            void resolve(Skeleton& skeleton)
            {
                mHeadBone = skeleton.getBone(mDocument->mHead);
                if (mHeadBone == nullptr)
                    throw std::runtime_error("no " + mDocument->mHead);
                for (const Chain& chain : mDocument->mChains)
                {
                    osg::Quat before;
                    for (const std::string& name : chain.mBones)
                    {
                        Bone* const bone = skeleton.getBone(name);
                        if (bone == nullptr)
                            throw std::runtime_error("no bone " + name);
                        const osg::Matrixd local = bone->mNode->getMatrix();
                        const osg::Quat rest = local.getRotate() * before;
                        mLocks.push_back({ bone, rest, before, local.getTrans() });
                        before = rest;
                    }
                }
            }

            /// Takes over the bodies of a fit that is done. Whether there are new ones.
            bool take(Skeleton& skeleton)
            {
                if (mTaken || !mFit || !mFit->isDone())
                    return false;
                mTaken = true;
                const Worn& worn = mFit->mWorn;
                mBones.clear();
                const auto add = [&](const std::string& name) {
                    if (mBones.contains(name))
                        return;
                    Bone* const bone = skeleton.getBone(name);
                    if (bone == nullptr)
                        throw std::runtime_error("no bone " + name);
                    mBones.emplace(name, Placed{ bone, osg::Matrixd() });
                };
                for (const BodySpec& body : worn.mBodies)
                {
                    add(body.mBone);
                    add(body.mToBone);
                }
                for (const PlatePoint& point : worn.mPlates)
                    add(point.mBone);
                mBodies.resize(static_cast<int>(worn.mBodies.size()));
                mSurface.resize(static_cast<int>(worn.mPlates.size()), static_cast<int>(worn.mPlates.size()));
                mSolver->setShape(mFit->mShape);
                return true;
            }

            void update(Skeleton& skeleton, osg::NodeVisitor& nv)
            {
                const double time = nv.getFrameStamp()->getSimulationTime();
                const osg::NodePathList paths = skeleton.getParentalNodePaths();
                if (paths.empty())
                    return;
                if (mHeadBone == nullptr)
                    resolve(skeleton);
                const bool fresh = take(skeleton);

                // The bodies of this frame: meshes that asked for them before may have seen only a part of the pose.
                skeleton.dirtyBoneMatrices();
                skeleton.updateBoneMatrices(nv.getTraversalNumber());
                const osg::Matrixd world = osg::computeLocalToWorld(paths[0]);
                const osg::Vec3d headPlace = osg::Vec3d(mHeadBone->mMatrixInSkeletonSpace.getTrans()) * world;

                // Far from the camera the hair lies on the head as it was fitted.
                const bool far = BonePhysicsController::isFar(osg::Vec3f(headPlace));
                const double seconds = std::clamp(time - mTime, 0.0, sMost);
                mTime = time;
                if (far && mFar && !fresh)
                    return;
                if (mStarted && !far && !fresh && seconds == 0)
                    return;

                rebase();
                const osg::Matrixd out = toSolver(world, mOrigin);
                const osg::Matrixd head = osg::Matrixd(mHeadBone->mMatrixInSkeletonSpace) * out;
                std::swap(mLast, mNext);
                mNext.mHead = poseOf(head.ptr());
                double hop = 0;
                for (std::size_t d = 0; d < 3; ++d)
                    hop = std::max(hop, std::abs(mNext.mHead[d] - mLast.mHead[d]));
                if (!mStarted || far || mFar || hop > sHop)
                {
                    begin(world, far);
                    skeleton.dirtyBoneMatrices();
                    return;
                }
                layBodies(out);
                if (fresh)
                {
                    mLast.mBodies = mNext.mBodies;
                    mLast.mPoints = mNext.mPoints;
                    mLast.mNormals = mNext.mNormals;
                    place(1);
                }

                mSolver->mWind->mSettings.mSpeed = air().mSpeed;
                mSolver->mWind->mSettings.mHeading = air().mHeading;
                const double left = mLeft;
                mLeft += seconds;
                // Sums of broken numbers end a little under a whole step.
                for (int step = 1; mLeft > sStep - 1e-9; ++step)
                {
                    mLeft = std::max(0.0, mLeft - sStep);
                    const double share = seconds > 0 ? std::clamp((step * sStep - left) / seconds, 0.0, 1.0) : 1.0;
                    mBodies.mBefore = mBodies.mNow;
                    mSurface.mBefore = mSurface.mNow;
                    place(share);
                    mSolver->step(between(mLast.mHead, mNext.mHead, share), sStep, mBodies, &mSurface);
                }
                show(mLeft / sStep);
                skeleton.dirtyBoneMatrices();
            }

            /// The hair lies on the head as it was fitted, at rest.
            void begin(const osg::Matrixd& world, bool far)
            {
                for (std::size_t d = 0; d < 3; ++d)
                {
                    mOrigin[static_cast<int>(d)] += mNext.mHead[d];
                    mNext.mHead[d] = 0;
                }
                layBodies(toSolver(world, mOrigin));
                mLast = mNext;
                place(1);
                mBodies.mBefore = mBodies.mNow;
                mSurface.mBefore = mSurface.mNow;
                mSolver->reset(mNext.mHead);
                mLeft = 0;
                mStarted = true;
                mFar = far;
                show(1);
            }

            void rebase()
            {
                const Pose& head = mNext.mHead;
                if (std::max({ std::abs(head[0]), std::abs(head[1]), std::abs(head[2]) }) < sWide)
                    return;
                const Vec3 way{ -head[0], -head[1], -head[2] };
                mSolver->shift(way, mBodies, &mSurface);
                for (std::size_t d = 0; d < 3; ++d)
                {
                    mOrigin[static_cast<int>(d)] -= way[d];
                    mNext.mHead[d] += way[d];
                    for (std::size_t k = d; k < mNext.mPoints.size(); k += 3)
                        mNext.mPoints[k] += way[d];
                    for (std::size_t k = d; k < mNext.mBodies.size(); k += 4)
                        mNext.mBodies[k] += way[d];
                }
            }

            void layBodies(const osg::Matrixd& out)
            {
                if (!mFit || !mTaken)
                    return;
                for (auto& [name, placed] : mBones)
                    placed.mAt = osg::Matrixd(placed.mBone->mMatrixInSkeletonSpace) * out;
                lay(
                    mFit->mWorn, [&](const std::string& bone) -> const osg::Matrixd& { return mBones.find(bone)->second.mAt; },
                    mNext);
            }

            void place(double share)
            {
                fill(mBodies.mNow, mLast.mBodies, mNext.mBodies, share);
                fill(mSurface.mNow, mLast.mPoints, mNext.mPoints, share);
                fill(mSurface.mNormal, mLast.mNormals, mNext.mNormals, share);
            }

            void show(double share)
            {
                mSolver->turns(share, mTurns);
                for (std::size_t i = 0; i < mLocks.size(); ++i)
                {
                    const Lock& lock = mLocks[i];
                    const std::array<double, 4>& turn = mTurns[i];
                    osg::Matrixd local(
                        lock.mRest * osg::Quat(turn[0], turn[1], turn[2], turn[3]) * lock.mBefore.inverse());
                    local.setTrans(lock.mPlace);
                    lock.mBone->mNode->setMatrix(local);
                }
            }

            struct Placed
            {
                Bone* mBone;
                osg::Matrixd mAt;
            };

            std::shared_ptr<const Document> mDocument;
            std::optional<HairSolver> mSolver;
            std::shared_ptr<Fit> mFit; // to what the actor wears now
            bool mTaken = false; // whether the solver has it
            bool mBroken = false;
            Bone* mHeadBone = nullptr;
            std::vector<Lock> mLocks; // in the order of the document
            std::map<std::string, Placed> mBones; // that the bodies hang from
            Bodies mBodies;
            Surface mSurface;
            Moment mLast; // the frame before
            Moment mNext; // this frame
            osg::Vec3d mOrigin; // of the solver, in its own axes, metres
            std::vector<std::array<double, 4>> mTurns;
            double mTime = 0;
            double mLeft = 0; // waiting for the next step
            bool mStarted = false;
            bool mFar = false;
        };

        /// Takes the controller off the skeleton when the hair goes.
        class Running : public osg::Object
        {
        public:
            Running() = default;
            Running(const Running&, const osg::CopyOp&)
                : osg::Object(true)
            {
                // the original stops the hair
            }
            META_Object(SceneUtil, Running)

            ~Running() override
            {
                osg::ref_ptr<Skeleton> skeleton;
                if (mController && mSkeleton.lock(skeleton))
                    skeleton->removeUpdateCallback(mController);
            }

            osg::ref_ptr<Controller> mController;
            osg::observer_ptr<Skeleton> mSkeleton;
        };

        class KeepBones : public osg::NodeVisitor
        {
        public:
            KeepBones(std::vector<std::string>&& names)
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
                , mMissing(std::move(names))
            {
            }
            void apply(osg::MatrixTransform& node) override
            {
                if (const auto it = std::find(mMissing.begin(), mMissing.end(), node.getName()); it != mMissing.end())
                {
                    mMissing.erase(it);
                    node.setDataVariance(osg::Object::DYNAMIC);
                }
                traverse(node);
            }
            std::vector<std::string> mMissing;
        };

        double number(const YAML::Node& from, const char* key)
        {
            const double value = from[key].as<double>();
            if (!std::isfinite(value))
                throw std::runtime_error(std::string(key) + " is not a number");
            return value;
        }

        Curve curve(const YAML::Node& from, const char* key)
        {
            const YAML::Node node = from[key];
            if (!node)
                throw std::runtime_error(std::string("no ") + key);
            return { number(node, "root"), number(node, "tip"), number(node, "power") };
        }

        Vec3 vec3(const YAML::Node& from)
        {
            if (!from || !from.IsSequence() || from.size() != 3)
                throw std::runtime_error("a place needs three numbers");
            const Vec3 out{ from[0].as<double>(), from[1].as<double>(), from[2].as<double>() };
            if (!std::isfinite(out[0]) || !std::isfinite(out[1]) || !std::isfinite(out[2]))
                throw std::runtime_error("a place is not a number");
            return out;
        }

        std::shared_ptr<const Document> documentOf(const osg::Node& part)
        {
            const osg::UserDataContainer* data = part.getUserDataContainer();
            for (unsigned int i = 0; data != nullptr && i < data->getNumUserObjects(); ++i)
                if (const auto* carrier = dynamic_cast<const Carrier*>(data->getUserObject(i)))
                    return carrier->mDocument;
            return nullptr;
        }
    }

    Document parseDocument(const std::string& json)
    {
        const YAML::Node root = YAML::Load(json);
        if (!root.IsMap() || root["format"].as<std::string>("") != "nm-hair")
            throw std::runtime_error("not an nm-hair document");
        if (root["version"].as<int>(0) != 1)
            throw std::runtime_error("unknown version");
        Document out;
        out.mUnitsPerMeter = number(root, "unitsPerMeter");
        // Bodies and places of the actor are read in these units.
        if (out.mUnitsPerMeter != sUnits)
            throw std::runtime_error("unitsPerMeter must be 70");
        out.mHead = root["head"].as<std::string>();
        out.mUp = vec3(root["up"]);
        if (osgVec(out.mUp).length2() < 1e-6)
            throw std::runtime_error("up has no length");
        for (const YAML::Node& from : root["chains"])
        {
            Chain chain;
            chain.mGroup = from["group"].as<std::string>();
            chain.mBones = from["bones"].as<std::vector<std::string>>();
            for (const YAML::Node& joint : from["joints"])
                chain.mJoints.push_back(vec3(joint));
            if (const YAML::Node tip = from["tip"]; tip && !tip.IsNull())
                chain.mTip = vec3(tip);
            chain.mOnHead = from["onHead"].as<int>(0);
            out.mChains.push_back(std::move(chain));
        }
        if (out.mChains.empty())
            throw std::runtime_error("no chains");
        for (const auto& entry : root["dynamics"])
        {
            const YAML::Node& from = entry.second;
            Dynamics dynamics;
            dynamics.mStiffness = curve(from, "stiffness");
            dynamics.mCone = curve(from, "cone");
            dynamics.mRadius = curve(from, "radius");
            dynamics.mMass = curve(from, "mass");
            if (dynamics.mMass.mRoot <= 0 || dynamics.mMass.mTip <= 0)
                throw std::runtime_error("mass must be above 0");
            dynamics.mDamping = number(from, "damping");
            dynamics.mGravity = number(from, "gravity");
            dynamics.mWind = number(from, "wind");
            dynamics.mStaticFriction = number(from, "staticFriction");
            dynamics.mKineticFriction = number(from, "kineticFriction");
            out.mDynamics.emplace(entry.first.as<std::string>(), dynamics);
        }
        out.mInertiaLinear = std::clamp(number(root["inertia"], "linear"), 0.0, 1.0);
        out.mInertiaAngular = std::clamp(number(root["inertia"], "angular"), 0.0, 1.0);
        Locks::create(out); // says what does not hold together
        return out;
    }

    bool attachDocument(osg::Node& model, const VFS::Manager& vfs, std::string_view modelPath)
    {
        const VFS::Path::Normalized path(std::string(modelPath) + ".hair.json");
        if (!vfs.exists(path))
            return false;
        try
        {
            const std::string json(std::istreambuf_iterator<char>(*vfs.get(path)), {});
            const auto document = std::make_shared<const Document>(parseDocument(json));
            std::vector<std::string> names;
            for (const Chain& chain : document->mChains)
                names.insert(names.end(), chain.mBones.begin(), chain.mBones.end());
            KeepBones keep(std::move(names));
            model.accept(keep);
            if (!keep.mMissing.empty())
                throw std::runtime_error("the model has no bone " + keep.mMissing.front());
            model.getOrCreateUserDataContainer()->addUserObject(new Carrier(document));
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
        const std::shared_ptr<const Document> document = documentOf(part);
        if (document == nullptr)
            return nullptr;
        osg::ref_ptr<Running> running = new Running;
        running->mController = new Controller(document);
        running->mSkeleton = &skeleton;
        skeleton.addUpdateCallback(running->mController);
        return running;
    }

    void setWorn(Skeleton& skeleton, const std::vector<Part>& parts)
    {
        for (osg::Callback* callback = skeleton.getUpdateCallback(); callback != nullptr;
             callback = callback->getNestedCallback())
            if (auto* controller = dynamic_cast<Controller*>(callback))
                controller->setWorn(skeleton, parts);
    }

    bool readOutfit(Skeleton& skeleton, const std::vector<Part>& parts, Outfit& out)
    {
        const std::vector<RestNode> rest = restOf(skeleton);
        if (rest.empty())
            return false;
        out = {};
        CollectWorn collect(rest, out.mMesh);
        for (const Part& part : parts)
            if (part.mNode != nullptr)
                collect.collect(part);
        for (const RestNode& node : rest)
            if (node.mName.starts_with("bip01"))
                out.mRest.emplace(node.mName, restBone(node));
        out.mHash = hashOf(out.mMesh, rest);
        return true;
    }

    osg::Matrixd toSolverSpace(const osg::Matrixd& world, const osg::Vec3d& origin)
    {
        return toSolver(world, origin);
    }

    const std::shared_ptr<WorkQueue>& getWorkQueue()
    {
        return workQueue();
    }

    void getWind(double& speed, double& heading)
    {
        speed = air().mSpeed;
        heading = air().mHeading;
    }

    void setWorkQueue(std::shared_ptr<WorkQueue> queue)
    {
        workQueue() = std::move(queue);
    }

    void setWind(float strength, const osg::Vec3f& direction)
    {
        air().mSpeed = std::round(std::max(0.f, strength) * sGale / sWindStep) * sWindStep;
        if (direction.x() != 0 || direction.y() != 0)
            air().mHeading = std::atan2(direction.x(), -direction.y()) * 180 / osg::PI;
    }
}
