#include <components/sceneutil/clothdocument.hpp>
#include <components/sceneutil/clothsolver.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

namespace
{
    using namespace SceneUtil::Cloth;

    constexpr std::uint32_t sColumns = 4;
    constexpr std::uint32_t sRows = 6;
    constexpr float sStride = 0.1f;

    using Lists = std::map<std::string, std::string>;

    template <class T>
    std::string list(const std::vector<T>& values)
    {
        const char type = std::is_same_v<T, float> ? 0
            : std::is_same_v<T, std::uint32_t>     ? 1
            : std::is_same_v<T, std::uint8_t>      ? 2
                                                   : 3;
        const auto count = static_cast<std::uint32_t>(values.size());
        std::string out(5 + values.size() * sizeof(T), '\0');
        out[0] = type;
        std::memcpy(&out[1], &count, 4);
        if (!values.empty())
            std::memcpy(&out[5], values.data(), values.size() * sizeof(T));
        return out;
    }

    std::string pack(const Lists& lists)
    {
        std::string out = "NMCLOTH1";
        for (const auto& [name, bytes] : lists)
            out += static_cast<char>(name.size()) + name + bytes;
        return out;
    }

    /// A sheet that hangs behind one bone, its upper row held. The seen mesh has a vertex on each particle.
    Lists sheet()
    {
        constexpr std::uint32_t n = sColumns * sRows;
        const auto at = [](std::uint32_t column, std::uint32_t row) { return row * sColumns + column; };
        Lists out;
        out["solver"] = list<double>({ 4, 1, 1, 9.81, 1, 4, 6, 0, 18, 0.022, 0.6 });
        out["material"] = list<double>({ 0.4, 0, 1e-6, 1e-4, 1, 1, 0, 0.5, 0.3 });
        out["inertia"] = list<double>({ 0.6, 0.3, 0, 10, 1, 2 });
        std::vector<float> rest, freedom, area(n, sStride * sStride), facing, open, seenRest, fold(n * 3, 0.f), loose;
        for (std::uint32_t row = 0; row < sRows; ++row)
            for (std::uint32_t column = 0; column < sColumns; ++column)
            {
                rest.insert(rest.end(), { column * sStride - 0.15f, 1.5f - row * sStride, 0.2f });
                freedom.push_back(row == 0 ? 0.f : 1.f);
                facing.insert(facing.end(), { 0, 0, 1 });
                open.insert(open.end(), { 1, 1 });
            }
        std::vector<std::uint32_t> triangles, order;
        for (std::uint32_t row = 0; row + 1 < sRows; ++row)
            for (std::uint32_t column = 0; column + 1 < sColumns; ++column)
                for (const std::uint32_t corner : { at(column, row), at(column, row + 1), at(column + 1, row),
                         at(column + 1, row), at(column, row + 1), at(column + 1, row + 1) })
                    triangles.push_back(corner);
        for (std::uint32_t t = 0; t < triangles.size() / 3; ++t)
            order.push_back(t);
        const float infinity = std::numeric_limits<float>::infinity();
        out["rest"] = list(rest);
        out["freedom"] = list(freedom);
        out["area"] = list(area);
        out["maxDistance"] = list(std::vector<float>(n, infinity));
        out["backstop"] = list(std::vector<float>(n, infinity));
        out["mask"] = list(std::vector<std::uint32_t>(n, 1));
        out["triangles"] = list(triangles);
        out["facing"] = list(facing);
        out["airOrder"] = list(order);
        std::vector<std::uint32_t> index;
        for (std::uint32_t row = 0; row + 1 < sRows; ++row)
            for (std::uint32_t column = 0; column < sColumns; ++column)
                index.insert(index.end(), { at(column, row), at(column, row + 1) });
        for (std::uint32_t row = 1; row < sRows; ++row)
            for (std::uint32_t column = 0; column + 1 < sColumns; ++column)
                index.insert(index.end(), { at(column, row), at(column + 1, row) });
        out["c0.head"] = list<std::uint32_t>({ 0, 2, 0 });
        out["c0.index"] = list(index);
        out["c0.rest"] = list(std::vector<float>(index.size() / 2, sStride));
        out["c0.scale"] = list(std::vector<float>(index.size() / 2, 1.f));

        const std::string bone = "Bip01 Spine2";
        out["skin.bones"] = list(std::vector<std::uint8_t>(bone.begin(), bone.end()));
        out["skin.offsets"] = list<float>({ 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 });
        out["skin.joints"] = list(std::vector<std::uint8_t>(n * 4, 0));
        std::vector<float> one, hangWeights;
        std::vector<std::uint8_t> hang;
        for (std::uint32_t i = 0; i < n; ++i)
            one.insert(one.end(), { 1, 0, 0, 0 });
        out["skin.weights"] = list(one);

        out["weave.size"] = list<std::uint32_t>({ 0, sColumns, sRows, sColumns, sRows });
        std::vector<float> across, down;
        std::vector<std::uint32_t> columnOf, rowOf, near;
        for (std::uint32_t column = 0; column < sColumns; ++column)
        {
            across.push_back(static_cast<float>(column));
            columnOf.insert(columnOf.end(), { column, column, column, column });
            for (std::uint32_t row = 0; row < sRows; ++row)
            {
                down.push_back(static_cast<float>(row));
                rowOf.insert(rowOf.end(), { row, row, row, row });
                const float* const place = &rest[at(column, row) * 3];
                seenRest.insert(seenRest.end(), place, place + 3);
                loose.push_back(row == 0 ? 0.f : 1.f);
                const auto cloth = static_cast<std::uint8_t>(1 + (row < sRows / 2 ? 0 : 2) + (column < sColumns / 2 ? 0 : 1));
                hang.insert(hang.end(), { 0, 0, 0, 0, cloth, cloth, cloth, cloth });
                hangWeights.insert(hangWeights.end(), { 0, 0, 0, 0, 1, 0, 0, 0 });
            }
        }
        out["weave.across"] = list(across);
        out["weave.down"] = list(down);
        out["weave.columnOf"] = list(columnOf);
        out["weave.rowOf"] = list(rowOf);
        const auto second = [](std::uint32_t count) {
            std::vector<float> shares;
            for (std::uint32_t i = 0; i < count; ++i)
                shares.insert(shares.end(), { 0, 1, 0, 0 });
            return shares;
        };
        out["weave.columnShare"] = list(second(sColumns));
        out["weave.rowShare"] = list(second(n));
        out["weave.open"] = list(open);
        out["weave.fold"] = list(fold);
        out["weave.loose"] = list(loose);

        out["hang.size"] = list<std::uint32_t>({ 2, 2 });
        std::vector<std::uint32_t> start{ 0 };
        std::vector<float> cut;
        for (std::uint32_t b = 0; b < 4; ++b)
        {
            for (std::uint32_t column = 0; column < 2; ++column)
                for (std::uint32_t row = 0; row < 3; ++row)
                    near.push_back((column + b % 2 * 2) * sRows + row + b / 2 * 3);
            start.push_back(static_cast<std::uint32_t>(near.size()));
            cut.insert(cut.end(), { 1, 0, 0, b % 2 ? 0.1f : -0.1f, 0, 1, 0, b / 2 ? 1.1f : 1.4f, 0, 0, 1, 0.2f });
        }
        out["hang.start"] = list(start);
        out["hang.near"] = list(near);
        out["hang.cut"] = list(cut);
        out["hang.rest"] = list(seenRest);
        out["hang.joints"] = list(hang);
        out["hang.weights"] = list(hangWeights);
        return out;
    }

    Moment moment(double x, double z)
    {
        Moment out;
        out.mRoot = { x, 0, z, 0 };
        out.mPose = { 1, 0, 0, x, 0, 1, 0, 0, 0, 0, 1, z };
        const auto fx = static_cast<float>(x);
        const auto fz = static_cast<float>(z);
        out.mBodies = { fx, 0.9f, fz, 0.12f, fx, 1.4f, fz, 0.12f };
        return out;
    }

    TEST(ClothDocumentTest, readsWhatWasWritten)
    {
        const Document document = parseDocument(pack(sheet()));
        EXPECT_EQ(document.particles(), sColumns * sRows);
        EXPECT_EQ(document.bones(), 4u);
        EXPECT_EQ(document.mSettings.mSubSteps, 4);
        EXPECT_DOUBLE_EQ(document.mMaterial.mDensity, 0.4);
        ASSERT_EQ(document.mBodyBones.size(), 1u);
        EXPECT_EQ(document.mBodyBones[0], "Bip01 Spine2");
        ASSERT_EQ(document.mBlocks.size(), 1u);
        EXPECT_EQ(document.mBlocks[0].mKind, Kind::Stretch);
    }

    TEST(ClothDocumentTest, everyListIsNeeded)
    {
        const Lists whole = sheet();
        for (const auto& [name, bytes] : whole)
        {
            Lists lists = whole;
            lists.erase(name);
            EXPECT_THROW(parseDocument(pack(lists)), std::exception) << name;
        }
    }

    TEST(ClothDocumentTest, aFileCutShortIsRefused)
    {
        const std::string whole = pack(sheet());
        for (std::size_t length = 0; length < whole.size(); length += 7)
            EXPECT_THROW(parseDocument(std::string_view(whole).substr(0, length)), std::exception) << length;
    }

    TEST(ClothDocumentTest, placesOutsideAndBrokenNumbersAreRefused)
    {
        const auto refused = [](const std::string& name, const std::string& bytes) {
            Lists lists = sheet();
            lists[name] = bytes;
            EXPECT_THROW(parseDocument(pack(lists)), std::exception) << name;
        };
        refused("triangles", list<std::uint32_t>({ 0, 1, 24 }));
        refused("skin.joints", list(std::vector<std::uint8_t>(96, 1)));
        refused("hang.near", list(std::vector<std::uint32_t>(24, 24)));
        refused("rest", list(std::vector<float>(72, std::numeric_limits<float>::quiet_NaN())));
        refused("backstop", list(std::vector<float>(24, std::numeric_limits<float>::quiet_NaN())));
        refused("maxDistance", list(std::vector<float>(24, 0.1f))); // a limit without a backstop
        refused("solver", list<double>({ 1000, 1, 1, 9.81, 1, 4, 6, 0, 18, 0.022, 0.6 }));
    }

    TEST(ClothDocumentTest, bonesAreNamedWithTwoDigits)
    {
        EXPECT_EQ(boneName(7), "NMCloth 07");
        EXPECT_EQ(boneName(44), "NMCloth 44");
    }

    TEST(ClothDocumentTest, findsTheCutForACuirass)
    {
        const std::string text = "# cuirass model\n- bare.nif\niron_ iron.nif\niron orc.nif\n* other.nif\n";
        EXPECT_EQ(findCut(text, ""), "bare.nif");
        EXPECT_EQ(findCut(text, "iron_cuirass"), "iron.nif");
        EXPECT_EQ(findCut(text, "my iron cuirass"), "orc.nif");
        EXPECT_EQ(findCut(text, "glass-cuirass"), "other.nif");
        EXPECT_EQ(findCut("iron iron.nif", "glass"), "");
        EXPECT_EQ(findCut("", "glass"), "");
    }

    TEST(ClothSolverTest, theSheetStaysOnItsActorAndOutOfTheBody)
    {
        Cloak cloak(std::make_shared<const Document>(parseDocument(pack(sheet()))));
        cloak.reset(moment(0, 0));
        double x = 0;
        for (int step = 0; step < 240; ++step)
        {
            x += step < 120 ? 0.03 : 0;
            cloak.step(moment(x, 0));
        }
        const std::vector<float>& places = cloak.solver().mData.mPos;
        for (std::uint32_t i = 0; i < sColumns * sRows; ++i)
        {
            ASSERT_TRUE(std::isfinite(places[i * 3]));
            if (i < sColumns)
                EXPECT_NEAR(places[i * 3], x + i * sStride - 0.15, 1e-5);
            const double reach = std::hypot(places[i * 3] - x, places[i * 3 + 2]);
            EXPECT_GT(reach, 0.12) << i;
            EXPECT_GT(places[i * 3 + 1], 0.9) << i;
        }
    }

    TEST(ClothSolverTest, anotherOriginChangesNothing)
    {
        const auto document = std::make_shared<const Document>(parseDocument(pack(sheet())));
        Cloak one(document), two(document);
        one.reset(moment(16, 0));
        two.reset(moment(16, 0));
        two.shift({ -16, 0, 0 });
        for (int step = 0; step < 30; ++step)
        {
            one.step(moment(16, 0));
            two.step(moment(0, 0));
        }
        for (std::size_t k = 0; k < sColumns * sRows * 3; ++k)
            EXPECT_NEAR(one.solver().mData.mPos[k] - (k % 3 == 0 ? 16 : 0), two.solver().mData.mPos[k], 1e-3) << k;
    }

    TEST(ClothSolverTest, farAwayTheBonesFollowTheBody)
    {
        const Cloak cloak(std::make_shared<const Document>(parseDocument(pack(sheet()))));
        std::vector<double> bones;
        cloak.stiffBones(moment(3, 5).mPose, bones);
        ASSERT_EQ(bones.size(), 48u);
        for (std::size_t b = 0; b < 4; ++b)
        {
            EXPECT_DOUBLE_EQ(bones[b * 12], 1);
            EXPECT_DOUBLE_EQ(bones[b * 12 + 3], 3);
            EXPECT_DOUBLE_EQ(bones[b * 12 + 11], 5);
        }
    }
}
