#ifndef OPENMW_COMPONENTS_SCENEUTIL_HAIRHELMET_H
#define OPENMW_COMPONENTS_SCENEUTIL_HAIRHELMET_H

// NerevarMoon: long hair. Under a helmet that hides the hair, the engine shows "<hair>_hh.nif" (the part of the hair
// below the helmet rim). Skinned parts may carry their own bones (hair lock chains under Bip01 Head): the bones the
// actor's skeleton lacks are grafted under their parent bone and taken off again when the part goes.

#include <string>
#include <string_view>
#include <vector>

#include <osg/MatrixTransform>
#include <osg/Object>
#include <osg/observer_ptr>
#include <osg/ref_ptr>

namespace SceneUtil
{
    class Skeleton;

    /// "<hair model without .nif>_hh.nif" (suffix compared case-insensitively, the rest kept); empty in, empty out.
    std::string helmetHairModel(std::string_view hairModel);

    /// The helmet cut-out is shown in third person when a helmet is worn, the helmet covers the head
    /// (head part priority above 1) and leaves the hair slot free, and the actor has a hair model.
    bool showHelmetHair(bool firstPerson, bool helmetEquipped, int headPriority, int hairPriority, bool hairModelEmpty);

    /// Bones grafted onto a skeleton for one attached part. When the last reference goes (the part was removed),
    /// the bones are taken off the skeleton and parked in the skeleton's graveyard: the skeleton's bone tree keeps
    /// raw pointers to every node it has seen, so the nodes must outlive it.
    class GraftedBones : public osg::Object
    {
    public:
        GraftedBones() = default;
        GraftedBones(const GraftedBones& copy, const osg::CopyOp& copyop);
        META_Object(SceneUtil, GraftedBones)

        ~GraftedBones() override;

        std::vector<osg::ref_ptr<osg::MatrixTransform>> mNodes;
        osg::observer_ptr<Skeleton> mSkeleton;
    };

    /// For every MatrixTransform of \a part (in traversal order) that \a skeleton has no bone of that name, and whose
    /// parent is a bone of the skeleton or was grafted before it: a new node with the same name, matrix and a deep copy
    /// of its update callback (bone physics) under that parent. Returns nullptr when nothing was grafted.
    osg::ref_ptr<GraftedBones> graftMissingBones(const osg::Node& part, Skeleton& skeleton);
}

#endif
