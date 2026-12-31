#include <components/sceneutil/clothworn.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace
{
    using namespace SceneUtil;
    using Hair::Vec3;

    // Places of a Nord at rest, to the unit; axes along those of the actor.
    Hair::RestPose restPose()
    {
        const std::array<Vec3, 3> straight{ { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } } };
        Hair::RestPose rest;
        rest["bip01 pelvis"] = { { 0, 2, 76 }, straight };
        rest["bip01 spine"] = { { 0, 2, 84 }, straight };
        rest["bip01 spine1"] = { { 0, 2, 92 }, straight };
        rest["bip01 spine2"] = { { 0, 1, 104 }, straight };
        for (const auto& [side, x] : { std::pair<std::string, double>{ "bip01 l ", -1 }, { "bip01 r ", 1 } })
        {
            rest[side + "clavicle"] = { { 2 * x, 1, 112 }, straight };
            rest[side + "upperarm"] = { { 13 * x, 0, 111 }, straight };
            rest[side + "forearm"] = { { 23 * x, 0, 95 }, straight };
            rest[side + "hand"] = { { 30 * x, 4, 80 }, straight };
            rest[side + "finger1"] = { { 31 * x, 6, 74 }, straight };
            rest[side + "finger11"] = { { 31 * x, 6, 71 }, straight };
            rest[side + "finger2"] = { { 31 * x, 4, 74 }, straight };
            rest[side + "finger21"] = { { 31 * x, 4, 71 }, straight };
            rest[side + "thigh"] = { { 6 * x, 2, 72 }, straight };
            rest[side + "calf"] = { { 7 * x, 2, 40 }, straight };
            rest[side + "foot"] = { { 8 * x, 0, 6 }, straight };
        }
        return rest;
    }

    /// A tube that stands upright.
    void addTube(Hair::WornMesh& mesh, const std::string& bone, bool plate, double x, double y, double wide, double deep,
        double low, double high)
    {
        constexpr int sides = 24;
        constexpr int rings = 6;
        const auto first = static_cast<std::uint32_t>(mesh.mPlaces.size());
        mesh.mBones.push_back(bone);
        for (int ring = 0; ring <= rings; ++ring)
            for (int side = 0; side < sides; ++side)
            {
                const double angle = side * 2 * 3.14159265358979 / sides;
                mesh.mPlaces.push_back(
                    { x + wide * std::cos(angle), y + deep * std::sin(angle), low + (high - low) * ring / rings });
                mesh.mMain.push_back(static_cast<int>(mesh.mBones.size()) - 1);
                mesh.mPlate.push_back(plate);
            }
        for (std::uint32_t ring = 0; ring < rings; ++ring)
            for (std::uint32_t side = 0; side < sides; ++side)
            {
                const std::uint32_t a = first + ring * sides + side;
                const std::uint32_t b = first + ring * sides + (side + 1) % sides;
                for (const std::uint32_t corner : { a, b, b + sides, a, b + sides, a + sides })
                    mesh.mTriangles.push_back(corner);
            }
    }

    const Hair::BodySpec& named(const std::vector<Hair::BodySpec>& capsules, const std::string& name)
    {
        const auto it = std::find_if(
            capsules.begin(), capsules.end(), [&](const Hair::BodySpec& capsule) { return capsule.mName == name; });
        if (it == capsules.end())
            throw std::logic_error("no capsule " + name);
        return *it;
    }

    TEST(ClothWornTest, bareBodyHasTheTwentyCapsulesInTheOrderOfTheMasks)
    {
        const auto capsules = Cloth::fitCapsules({}, restPose());
        ASSERT_EQ(capsules.size(), 20u);
        EXPECT_EQ(capsules[0].mName, "skirt back");
        EXPECT_EQ(capsules[2].mName, "pelvis");
        EXPECT_EQ(capsules[5].mName, "shoulders");
        EXPECT_EQ(capsules[6].mName, "bip01 l thigh");
        EXPECT_EQ(capsules[12].mName, "bip01 l foot");
        EXPECT_EQ(capsules[13].mName, "bip01 r thigh");
        EXPECT_EQ(capsules[19].mName, "bip01 r foot");
        EXPECT_DOUBLE_EQ(capsules[2].mRadiusA, 8);
        EXPECT_DOUBLE_EQ(capsules[2].mOffsetA[0], -4.5);
        EXPECT_DOUBLE_EQ(capsules[2].mOffsetB[0], 4.5);
        EXPECT_EQ(capsules[5].mBone, "bip01 l upperarm");
        EXPECT_EQ(capsules[5].mToBone, "bip01 r upperarm");
    }

    TEST(ClothWornTest, trunkTakesTheDepthOfTheCuirass)
    {
        Hair::WornMesh mesh;
        addTube(mesh, "bip01 spine2", false, 0, 1, 15, 10, 92, 108);
        const auto capsules = Cloth::fitCapsules(mesh, restPose());
        const Hair::BodySpec& chest = named(capsules, "chest");
        EXPECT_NEAR(chest.mRadiusA, 10, 0.3);
        EXPECT_NEAR(chest.mOffsetA[1], 0, 0.3); // the bone stands at 1 ahead, as the tube
        EXPECT_NEAR(chest.mOffsetB[0], 5, 0.5); // 15 wide less the radius
        EXPECT_DOUBLE_EQ(chest.mOffsetA[0], -chest.mOffsetB[0]);
    }

    TEST(ClothWornTest, limbGrowsWithItsArmourAndStopsAtTwice)
    {
        Hair::WornMesh mesh;
        addTube(mesh, "bip01 l calf", false, -7.5, 1, 6, 6, 6, 40);
        addTube(mesh, "bip01 r calf", false, 7.5, 1, 20, 20, 6, 40);
        const auto capsules = Cloth::fitCapsules(mesh, restPose());
        EXPECT_NEAR(named(capsules, "bip01 l calf").mRadiusA, 6, 0.5);
        EXPECT_DOUBLE_EQ(named(capsules, "bip01 r calf").mRadiusA, 9);
        EXPECT_DOUBLE_EQ(named(capsules, "bip01 l thigh").mRadiusA, 7);
    }

    TEST(ClothWornTest, shoulderPlatesCountForNothing)
    {
        Hair::WornMesh mesh;
        addTube(mesh, "bip01 l clavicle", true, -13, 0, 12, 12, 104, 115);
        const auto bare = Cloth::fitCapsules({}, restPose());
        const auto capsules = Cloth::fitCapsules(mesh, restPose());
        for (std::size_t c = 0; c < bare.size(); ++c)
        {
            EXPECT_EQ(capsules[c].mRadiusA, bare[c].mRadiusA) << bare[c].mName;
            EXPECT_EQ(capsules[c].mOffsetA, bare[c].mOffsetA) << bare[c].mName;
        }
    }

    TEST(ClothWornTest, partsWithoutAnOwnerAreLeftOut)
    {
        Hair::WornMesh mesh;
        addTube(mesh, "bip01 spine2", false, 0, 1, 15, 10, 92, 108);
        std::fill(mesh.mMain.begin(), mesh.mMain.end(), -1);
        EXPECT_DOUBLE_EQ(named(Cloth::fitCapsules(mesh, restPose()), "chest").mRadiusA, 8);
    }

    TEST(ClothWornTest, missingBoneIsNamed)
    {
        Hair::RestPose rest = restPose();
        rest.erase("bip01 l finger21");
        Hair::WornMesh mesh;
        addTube(mesh, "bip01 l finger2", false, -31, 4, 2, 2, 71, 74);
        EXPECT_THROW(Cloth::fitCapsules(mesh, rest), std::runtime_error);
    }
}
