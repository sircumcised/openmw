#include "hairhelmet.hpp"

#include <map>

#include <osg/NodeVisitor>
#include <osg/UserDataContainer>

#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/lower.hpp>

#include "skeleton.hpp"

namespace SceneUtil
{
    std::string helmetHairModel(std::string_view hairModel)
    {
        if (hairModel.empty())
            return {};
        constexpr std::string_view ext = ".nif";
        std::string_view stem = hairModel;
        if (stem.size() >= ext.size() && Misc::StringUtils::ciEqual(stem.substr(stem.size() - ext.size()), ext))
            stem.remove_suffix(ext.size());
        return std::string(stem) + "_hh.nif";
    }

    bool showHelmetHair(bool firstPerson, bool helmetEquipped, int headPriority, int hairPriority, bool hairModelEmpty)
    {
        return !firstPerson && helmetEquipped && headPriority > 1 && hairPriority < 1 && !hairModelEmpty;
    }

    namespace
    {
        // nodes the skeleton's bone tree may still point at, kept alive for the skeleton's lifetime
        class BoneGraveyard : public osg::Object
        {
        public:
            BoneGraveyard() = default;
            BoneGraveyard(const BoneGraveyard&, const osg::CopyOp& copyop)
                : osg::Object(true)
            {
                (void)copyop;
            }
            META_Object(SceneUtil, BoneGraveyard)

            std::vector<osg::ref_ptr<osg::Node>> mNodes;
        };

        BoneGraveyard* graveyardOf(Skeleton& skeleton)
        {
            osg::UserDataContainer* udc = skeleton.getOrCreateUserDataContainer();
            for (unsigned int i = 0; i < udc->getNumUserObjects(); ++i)
                if (auto* g = dynamic_cast<BoneGraveyard*>(udc->getUserObject(i)))
                    return g;
            osg::ref_ptr<BoneGraveyard> g = new BoneGraveyard;
            udc->addUserObject(g);
            return g.get();
        }

        class CollectTransforms : public osg::NodeVisitor
        {
        public:
            CollectTransforms()
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
            {
            }
            void apply(osg::MatrixTransform& node) override
            {
                mFound.emplace_back(&node, mPath.empty() ? nullptr : mPath.back());
                mPath.push_back(&node);
                traverse(node);
                mPath.pop_back();
            }
            std::vector<std::pair<const osg::MatrixTransform*, const osg::MatrixTransform*>> mFound;

        private:
            std::vector<const osg::MatrixTransform*> mPath;
        };
    }

    GraftedBones::GraftedBones(const GraftedBones&, const osg::CopyOp& copyop)
        : osg::Object(true)
    {
        // a copy grafts nothing: only the original owns the grafted nodes
        (void)copyop;
    }

    GraftedBones::~GraftedBones()
    {
        osg::ref_ptr<Skeleton> skeleton;
        if (!mSkeleton.lock(skeleton))
            return;
        BoneGraveyard* graveyard = graveyardOf(*skeleton);
        for (const osg::ref_ptr<osg::MatrixTransform>& node : mNodes)
        {
            while (node->getNumParents() > 0)
                node->getParent(0)->removeChild(node.get());
            graveyard->mNodes.push_back(node);
        }
        skeleton->markDirty();
    }

    osg::ref_ptr<GraftedBones> graftMissingBones(const osg::Node& part, Skeleton& skeleton)
    {
        CollectTransforms collect;
        const_cast<osg::Node&>(part).accept(collect);

        std::map<std::string, osg::MatrixTransform*> grafted; // lower-case name -> new node
        osg::ref_ptr<GraftedBones> result = new GraftedBones;
        for (const auto& [node, parent] : collect.mFound)
        {
            const std::string name = Misc::StringUtils::lowerCase(node->getName());
            if (name.empty() || parent == nullptr || skeleton.getBone(node->getName()) != nullptr)
                continue;
            osg::MatrixTransform* target = nullptr;
            const std::string parentName = Misc::StringUtils::lowerCase(parent->getName());
            if (auto it = grafted.find(parentName); it != grafted.end())
                target = it->second;
            else if (Bone* bone = skeleton.getBone(parent->getName()))
                target = bone->mNode;
            if (target == nullptr)
                continue;
            osg::ref_ptr<osg::MatrixTransform> copy = new osg::MatrixTransform;
            copy->setName(node->getName());
            copy->setMatrix(node->getMatrix());
            copy->setDataVariance(osg::Object::DYNAMIC);
            if (const osg::Callback* cb = node->getUpdateCallback())
                copy->setUpdateCallback(dynamic_cast<osg::Callback*>(cb->clone(osg::CopyOp::DEEP_COPY_ALL)));
            target->addChild(copy);
            grafted[name] = copy.get();
            result->mNodes.push_back(copy);
        }
        if (result->mNodes.empty())
            return nullptr;
        result->mSkeleton = &skeleton;
        skeleton.markDirty();
        return result;
    }
}
