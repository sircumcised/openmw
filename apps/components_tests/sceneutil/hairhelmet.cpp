#include <components/sceneutil/bonephysics.hpp>
#include <components/sceneutil/hairhelmet.hpp>
#include <components/sceneutil/skeleton.hpp>

#include <osg/MatrixTransform>

#include <gtest/gtest.h>

namespace
{
    using namespace SceneUtil;

    osg::ref_ptr<osg::MatrixTransform> bone(const char* name)
    {
        osg::ref_ptr<osg::MatrixTransform> n = new osg::MatrixTransform;
        n->setName(name);
        return n;
    }

    // actor skeleton: Bip01 -> Bip01 Head
    struct Actor
    {
        osg::ref_ptr<Skeleton> mSkeleton = new Skeleton;
        osg::ref_ptr<osg::MatrixTransform> mHead = bone("Bip01 Head");
        Actor()
        {
            osg::ref_ptr<osg::MatrixTransform> root = bone("Bip01");
            mSkeleton->addChild(root);
            root->addChild(mHead);
        }
    };

    // hair part: Bip01 -> Bip01 Head -> NMHair_00_0 -> NMHair_00_1
    osg::ref_ptr<osg::Node> hairPart(bool withChain = true)
    {
        osg::ref_ptr<osg::Group> root = new osg::Group;
        osg::ref_ptr<osg::MatrixTransform> b = bone("Bip01");
        osg::ref_ptr<osg::MatrixTransform> head = bone("Bip01 Head");
        root->addChild(b);
        b->addChild(head);
        if (withChain)
        {
            osg::ref_ptr<osg::MatrixTransform> c0 = bone("NMHair_00_0");
            c0->setMatrix(osg::Matrix::translate(1, 2, 3));
            osg::ref_ptr<osg::MatrixTransform> c1 = bone("NMHair_00_1");
            head->addChild(c0);
            c0->addChild(c1);
        }
        return root;
    }

    TEST(SceneUtilHelmetHair, hh_path_case_and_backslash)
    {
        EXPECT_EQ(helmetHairModel("meshes\\TR\\b\\Hr_13.NIF"), "meshes\\TR\\b\\Hr_13_hh.nif");
        EXPECT_EQ(helmetHairModel("meshes/nm/longhair/nm_lh_nord_f_f1.nif"), "meshes/nm/longhair/nm_lh_nord_f_f1_hh.nif");
    }

    TEST(SceneUtilHelmetHair, hood_keeps_hair_hidden)
    {
        EXPECT_FALSE(showHelmetHair(false, true, 2, 2, false));
    }

    TEST(SceneUtilHelmetHair, no_hh_file_no_part)
    {
        EXPECT_EQ(helmetHairModel(""), "");
        EXPECT_FALSE(showHelmetHair(false, true, 2, 0, true));
    }

    TEST(SceneUtilHelmetHair, shows_under_closed_helmet)
    {
        EXPECT_TRUE(showHelmetHair(false, true, 2, 0, false));
        EXPECT_FALSE(showHelmetHair(true, true, 2, 0, false));
        EXPECT_FALSE(showHelmetHair(false, false, 2, 0, false));
        EXPECT_FALSE(showHelmetHair(false, true, 1, 0, false));
    }

    TEST(SceneUtilHelmetHair, graft_missing_bone_under_parent)
    {
        Actor actor;
        osg::ref_ptr<GraftedBones> g = graftMissingBones(*hairPart(), *actor.mSkeleton);
        ASSERT_NE(g, nullptr);
        EXPECT_EQ(g->mNodes.size(), 2u);
        ASSERT_EQ(actor.mHead->getNumChildren(), 1u);
        auto* c0 = dynamic_cast<osg::MatrixTransform*>(actor.mHead->getChild(0));
        ASSERT_NE(c0, nullptr);
        EXPECT_EQ(c0->getName(), "NMHair_00_0");
        EXPECT_EQ(c0->getMatrix().getTrans(), osg::Vec3d(1, 2, 3));
        ASSERT_EQ(c0->getNumChildren(), 1u);
        EXPECT_EQ(c0->getChild(0)->getName(), "NMHair_00_1");
        EXPECT_NE(actor.mSkeleton->getBone("NMHair_00_1"), nullptr);
    }

    TEST(SceneUtilHelmetHair, no_graft_when_bone_exists)
    {
        Actor actor;
        EXPECT_EQ(graftMissingBones(*hairPart(false), *actor.mSkeleton), nullptr);
        osg::ref_ptr<GraftedBones> g = graftMissingBones(*hairPart(), *actor.mSkeleton);
        ASSERT_NE(g, nullptr);
        EXPECT_EQ(graftMissingBones(*hairPart(), *actor.mSkeleton), nullptr); // the chain is already there
    }

    TEST(SceneUtilHelmetHair, graft_removed_with_part)
    {
        Actor actor;
        {
            osg::ref_ptr<GraftedBones> g = graftMissingBones(*hairPart(), *actor.mSkeleton);
            ASSERT_NE(g, nullptr);
            ASSERT_NE(actor.mSkeleton->getBone("NMHair_00_0"), nullptr);
        }
        EXPECT_EQ(actor.mHead->getNumChildren(), 0u);
        EXPECT_EQ(actor.mSkeleton->getBone("NMHair_00_0"), nullptr);
        osg::ref_ptr<GraftedBones> again = graftMissingBones(*hairPart(), *actor.mSkeleton); // helmet off again
        EXPECT_NE(again, nullptr);
        EXPECT_EQ(actor.mHead->getNumChildren(), 1u);
    }

    TEST(SceneUtilHelmetHair, far_chain_follows_pose)
    {
        BonePhysicsController::setViewPoint(osg::Vec3f(0, 0, 0), 2000.f);
        EXPECT_TRUE(BonePhysicsController::isFar(osg::Vec3f(3000, 0, 0)));
        EXPECT_FALSE(BonePhysicsController::isFar(osg::Vec3f(100, 0, 0)));
        BonePhysicsController::setViewPoint(osg::Vec3f(), 0.f);
        EXPECT_FALSE(BonePhysicsController::isFar(osg::Vec3f(1e6f, 0, 0)));
    }
}
