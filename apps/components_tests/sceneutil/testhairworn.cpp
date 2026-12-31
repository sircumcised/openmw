#include <components/sceneutil/hairworn.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace
{
    using namespace SceneUtil::Hair;

    const std::string sHead = "bip01 head";
    const std::string sSpine2 = "bip01 spine2";
    const std::string sClavicle = "bip01 l clavicle";
    const std::string sUpperArm = "bip01 l upperarm";

    // Places of a Nord at rest, to the unit; axes along those of the actor, but for the left collarbone.
    RestPose restPose()
    {
        const std::array<Vec3, 3> straight{ { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } } };
        RestPose rest;
        rest["bip01 pelvis"] = { { 0, 2, 76 }, straight };
        rest["bip01 spine"] = { { 0, 2, 84 }, straight };
        rest["bip01 spine1"] = { { 0, 2, 92 }, straight };
        rest[sSpine2] = { { 0, 1, 104 }, straight };
        rest["bip01 neck"] = { { 0, 1, 114 }, straight };
        rest[sHead] = { { 0, 2, 119 }, straight };
        rest[sClavicle] = { { -2, 1, 112 }, { { { -1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } } } };
        rest["bip01 r clavicle"] = { { 2, 1, 112 }, straight };
        rest[sUpperArm] = { { -13, 0, 111 }, straight };
        rest["bip01 r upperarm"] = { { 13, 0, 111 }, straight };
        rest["bip01 l forearm"] = { { -23, 0, 95 }, straight };
        rest["bip01 r forearm"] = { { 23, 0, 95 }, straight };
        return rest;
    }

    void addQuad(WornMesh& mesh, const std::string& bone, bool plate, const std::array<Vec3, 4>& corners)
    {
        const auto first = static_cast<std::uint32_t>(mesh.mPlaces.size());
        mesh.mBones.push_back(bone);
        for (const Vec3& p : corners)
        {
            mesh.mPlaces.push_back(p);
            mesh.mMain.push_back(static_cast<int>(mesh.mBones.size()) - 1);
            mesh.mPlate.push_back(plate);
        }
        for (const std::uint32_t k : { 0, 1, 2, 0, 2, 3 })
            mesh.mTriangles.push_back(first + k);
    }

    void addBox(WornMesh& mesh, const std::string& bone, const Vec3& a, const Vec3& b)
    {
        for (std::size_t k = 0; k < 3; ++k)
            for (const double at : { a[k], b[k] })
            {
                const std::size_t u = (k + 1) % 3;
                const std::size_t v = (k + 2) % 3;
                std::array<Vec3, 4> corners;
                for (std::size_t c = 0; c < 4; ++c)
                {
                    corners[c][k] = at;
                    corners[c][u] = c == 1 || c == 2 ? b[u] : a[u];
                    corners[c][v] = c >= 2 ? b[v] : a[v];
                }
                addQuad(mesh, bone, false, corners);
            }
    }

    // A plate on the left shoulder that leans out by 45 degrees, `deep` units under another.
    void addPlate(WornMesh& mesh, double deep = 0, bool turned = false)
    {
        const double d = deep / std::numbers::sqrt2;
        std::array<Vec3, 4> corners{ { { -20 + d, -4, 108 - d }, { -20 + d, 8, 108 - d }, { -12 + d, 8, 116 - d },
            { -12 + d, -4, 116 - d } } };
        if (turned)
            std::swap(corners[1], corners[3]);
        addQuad(mesh, sClavicle, true, corners);
    }

    const BodySpec* find(const Worn& worn, const std::string& name)
    {
        const auto found = std::find_if(
            worn.mBodies.begin(), worn.mBodies.end(), [&](const BodySpec& b) { return b.mName == name; });
        return found == worn.mBodies.end() ? nullptr : &*found;
    }

    // Place of something held by a bone, in the space of the actor.
    Vec3 inActor(const RestBone& bone, const Vec3& v, bool direction = false)
    {
        Vec3 p = direction ? Vec3{} : bone.mPlace;
        for (std::size_t axis = 0; axis < 3; ++axis)
            for (std::size_t k = 0; k < 3; ++k)
                p[k] += bone.mAxes[axis][k] * v[axis];
        return p;
    }

    void expectSame(const Worn& a, const Worn& b)
    {
        ASSERT_EQ(a.mBodies.size(), b.mBodies.size());
        for (std::size_t i = 0; i < a.mBodies.size(); ++i)
        {
            EXPECT_EQ(a.mBodies[i].mName, b.mBodies[i].mName);
            EXPECT_EQ(a.mBodies[i].mBone, b.mBodies[i].mBone);
            EXPECT_EQ(a.mBodies[i].mToBone, b.mBodies[i].mToBone);
            EXPECT_EQ(a.mBodies[i].mOffsetA, b.mBodies[i].mOffsetA);
            EXPECT_EQ(a.mBodies[i].mOffsetB, b.mBodies[i].mOffsetB);
            EXPECT_EQ(a.mBodies[i].mRadiusA, b.mBodies[i].mRadiusA);
            EXPECT_EQ(a.mBodies[i].mRadiusB, b.mBodies[i].mRadiusB);
        }
        ASSERT_EQ(a.mPlates.size(), b.mPlates.size());
        for (std::size_t i = 0; i < a.mPlates.size(); ++i)
        {
            EXPECT_EQ(a.mPlates[i].mBone, b.mPlates[i].mBone);
            EXPECT_EQ(a.mPlates[i].mPlace, b.mPlates[i].mPlace);
            EXPECT_EQ(a.mPlates[i].mNormal, b.mPlates[i].mNormal);
        }
    }

    TEST(SceneUtilHairWorn, empty_mesh_gives_a_bare_body)
    {
        const Worn worn = fitWorn({}, restPose());
        ASSERT_EQ(worn.mBodies.size(), 19);
        EXPECT_LE(worn.mBodies.size(), sMostBodies);
        EXPECT_TRUE(worn.mPlates.empty());

        EXPECT_EQ(worn.mBodies[0].mName, "Cranio");
        EXPECT_EQ(worn.mBodies[1].mName, "Viso");
        EXPECT_EQ(worn.mBodies[2].mName, "Mandibola");
        for (std::size_t i = 0; i < 3; ++i)
        {
            EXPECT_EQ(worn.mBodies[i].mBone, sHead);
            EXPECT_EQ(worn.mBodies[i].mToBone, sHead);
        }
        // Game units, from the head at 0 2 119.
        EXPECT_NEAR(worn.mBodies[0].mOffsetA[1], 1.5, 1e-9);
        EXPECT_NEAR(worn.mBodies[0].mOffsetA[2], 8, 1e-9);
        EXPECT_NEAR(worn.mBodies[0].mRadiusA, 3.8, 1e-9);

        const BodySpec* arm = find(worn, "Braccio L");
        ASSERT_NE(arm, nullptr);
        EXPECT_EQ(arm->mBone, sUpperArm);
        EXPECT_EQ(arm->mToBone, "bip01 l forearm");
        EXPECT_EQ(arm->mOffsetA, Vec3{});
        EXPECT_NEAR(arm->mRadiusA, 3.8, 1e-9);
        EXPECT_NEAR(arm->mRadiusB, 3.8 * 0.85, 1e-9);
    }

    TEST(SceneUtilHairWorn, trunk_lies_on_a_box)
    {
        const RestPose rest = restPose();
        WornMesh mesh;
        addBox(mesh, sSpine2, { -12, -8, 78 }, { 12, 14, 112 });
        const Worn worn = fitWorn(mesh, rest);
        const Worn bare = fitWorn({}, rest);
        ASSERT_EQ(worn.mBodies.size(), bare.mBodies.size());

        // Round capsules on a flat wall, so within a unit. A bare body is 2 units off in front and 3 behind.
        for (const char* name : { "Schiena 2", "Schiena 3" })
        {
            const BodySpec* body = find(worn, name);
            ASSERT_NE(body, nullptr);
            EXPECT_NEAR(inActor(rest.at(body->mBone), body->mOffsetA)[1] - body->mRadiusA, -8, 1) << name;
            EXPECT_NEAR(inActor(rest.at(body->mToBone), body->mOffsetB)[1] - body->mRadiusB, -8, 1) << name;
        }
        for (const char* name : { "Petto 2", "Petto 3" })
        {
            const BodySpec* body = find(worn, name);
            ASSERT_NE(body, nullptr);
            EXPECT_NEAR(inActor(rest.at(body->mBone), body->mOffsetA)[1] + body->mRadiusA, 14, 1) << name;
        }
        for (const char* name : { "Nuca", "Spalla L", "Trapezio R" })
        {
            const BodySpec* body = find(worn, name);
            ASSERT_NE(body, nullptr);
            EXPECT_LE(inActor(rest.at(body->mBone), body->mOffsetA)[2] + body->mRadiusA, 116 + 1e-9) << name;
            EXPECT_LE(inActor(rest.at(body->mToBone), body->mOffsetB)[2] + body->mRadiusB, 116 + 1e-9) << name;
        }
        // Armour never changes the head.
        for (std::size_t i = 0; i < 3; ++i)
        {
            EXPECT_EQ(worn.mBodies[i].mOffsetB, bare.mBodies[i].mOffsetB);
            EXPECT_EQ(worn.mBodies[i].mRadiusB, bare.mBodies[i].mRadiusB);
        }
    }

    TEST(SceneUtilHairWorn, sleeve_gives_the_arm_its_thickness)
    {
        // Rings around the way from upper arm to forearm: 10 out and 16 down.
        const auto thickness = [](double radius, int rings) {
            WornMesh mesh;
            mesh.mBones.push_back(sUpperArm);
            const double l = std::sqrt(356);
            for (int ring = 0; ring < rings; ++ring)
                for (int k = 0; k < 4; ++k)
                {
                    const double a = radius * std::cos(k * std::numbers::pi / 2);
                    const double b = radius * std::sin(k * std::numbers::pi / 2);
                    mesh.mPlaces.push_back({ -13 - ring - a * 16 / l, b, 111 - ring * 1.6 + a * 10 / l });
                    mesh.mMain.push_back(0);
                    mesh.mPlate.push_back(0);
                }
            return find(fitWorn(mesh, restPose()), "Braccio L")->mRadiusA;
        };
        EXPECT_NEAR(thickness(5, 3), 5, 1e-9);
        EXPECT_NEAR(thickness(9, 3), 6, 1e-9);
        EXPECT_NEAR(thickness(1, 3), 3, 1e-9);
        // Too few places to tell.
        EXPECT_NEAR(thickness(5, 1), 3.8, 1e-9);
    }

    TEST(SceneUtilHairWorn, slanted_plate_is_covered_with_points)
    {
        const RestPose rest = restPose();
        for (const bool turned : { false, true })
        {
            WornMesh mesh;
            addPlate(mesh, 0, turned);
            const Worn worn = fitWorn(mesh, rest);
            // 11.3 by 12 units.
            EXPECT_GT(worn.mPlates.size(), 20);
            EXPECT_LT(worn.mPlates.size(), 60);
            std::vector<Vec3> places;
            for (const PlatePoint& point : worn.mPlates)
            {
                ASSERT_EQ(point.mBone, sClavicle);
                const Vec3 p = inActor(rest.at(sClavicle), point.mPlace);
                EXPECT_NEAR(p[2] - p[0], 128, 1e-9);
                EXPECT_GE(p[0], -20 - 1e-9);
                EXPECT_LE(p[0], -12 + 1e-9);
                // Away from the body, whatever way the triangles are wound.
                const Vec3 n = inActor(rest.at(sClavicle), point.mNormal, true);
                EXPECT_NEAR(n[0], -std::numbers::sqrt2 / 2, 1e-9);
                EXPECT_NEAR(n[1], 0, 1e-9);
                EXPECT_NEAR(n[2], std::numbers::sqrt2 / 2, 1e-9);
                for (const Vec3& q : places)
                    EXPECT_GE(std::hypot(p[0] - q[0], p[1] - q[1], p[2] - q[2]), 2.1 - 1e-9);
                places.push_back(p);
            }
        }
    }

    TEST(SceneUtilHairWorn, plate_does_not_move_the_trunk)
    {
        WornMesh mesh;
        addPlate(mesh);
        Worn worn = fitWorn(mesh, restPose());
        worn.mPlates.clear();
        expectSame(worn, fitWorn({}, restPose()));
    }

    TEST(SceneUtilHairWorn, only_the_outer_side_of_a_plate_counts)
    {
        const RestPose rest = restPose();
        WornMesh mesh;
        addPlate(mesh, 1); // the lining, met first in the list
        addPlate(mesh);
        const Worn worn = fitWorn(mesh, rest);
        int outer = 0;
        for (const PlatePoint& point : worn.mPlates)
        {
            const Vec3 p = inActor(rest.at(sClavicle), point.mPlace);
            if (std::abs(p[2] - p[0] - 128) < 1e-6)
            {
                ++outer;
                continue;
            }
            // Seen from outside the lining shows only along its rim, less than a unit wide.
            const double up = (p[0] + 20) * std::numbers::sqrt2 - 1;
            EXPECT_LT(std::min({ p[1] + 4, 8 - p[1], up, 8 * std::numbers::sqrt2 - up }), 1);
        }
        EXPECT_GT(outer, 10);
    }

    TEST(SceneUtilHairWorn, bodies_on_missing_bones_are_left_out)
    {
        WornMesh mesh;
        addBox(mesh, sSpine2, { -12, -8, 78 }, { 12, 14, 112 });
        addPlate(mesh);

        RestPose rest = restPose();
        rest.erase("bip01 l forearm");
        rest.erase("bip01 neck");
        Worn worn = fitWorn(mesh, rest);
        EXPECT_EQ(worn.mBodies.size(), 17);
        EXPECT_EQ(find(worn, "Braccio L"), nullptr);
        EXPECT_EQ(find(worn, "Collo"), nullptr);
        EXPECT_NE(find(worn, "Braccio R"), nullptr);
        EXPECT_FALSE(worn.mPlates.empty());

        rest = restPose();
        rest.erase(sClavicle);
        worn = fitWorn(mesh, rest);
        EXPECT_EQ(find(worn, "Spalla L"), nullptr);
        EXPECT_EQ(find(worn, "Trapezio L"), nullptr);
        EXPECT_TRUE(worn.mPlates.empty());

        rest = restPose();
        rest.erase(sHead);
        EXPECT_TRUE(fitWorn(mesh, rest).mBodies.empty());
        EXPECT_TRUE(fitWorn(mesh, {}).mBodies.empty());
    }

    TEST(SceneUtilHairWorn, same_input_gives_same_result)
    {
        WornMesh mesh;
        addBox(mesh, sSpine2, { -13, -9, 78 }, { 12, 13, 114 });
        addPlate(mesh);
        expectSame(fitWorn(mesh, restPose()), fitWorn(mesh, restPose()));
    }

    TEST(SceneUtilHairWorn, broken_triangles_are_left_out)
    {
        WornMesh good;
        addBox(good, sSpine2, { -12, -8, 78 }, { 12, 14, 112 });
        addPlate(good);

        WornMesh bad = good;
        const auto first = static_cast<std::uint32_t>(bad.mPlaces.size());
        bad.mPlaces.push_back({ std::numeric_limits<double>::quiet_NaN(), 0, 100 });
        bad.mPlaces.push_back({ 1e30, 0, 100 });
        // These two have no bone and no plate: the lists end before them.
        bad.mTriangles.insert(bad.mTriangles.end(), { 0, 1, first, 0, 1, first + 1, 0, 1, first + 2, 0 });
        expectSame(fitWorn(good, restPose()), fitWorn(bad, restPose()));
    }
}
