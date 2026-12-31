#include "hairworn.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <limits>
#include <numbers>
#include <string_view>
#include <utility>

// Port of HairColliderRig.ts and platePoints of HairSurface.ts (cloth-studio). tools/worn_golden.ts there writes what
// both must give. The order of the loops and the way rays walk the cells are part of the result: keep them.

namespace SceneUtil::Hair
{
    namespace
    {
        constexpr double sInfinity = std::numeric_limits<double>::infinity();

        constexpr std::string_view sHead = "bip01 head";
        constexpr std::string_view sNeck = "bip01 neck";
        constexpr std::string_view sSpine1 = "bip01 spine1";
        constexpr std::string_view sSpine2 = "bip01 spine2";

        struct Side
        {
            std::string_view mName;
            double mOut;
            std::string_view mClavicle;
            std::string_view mUpperArm;
            std::string_view mForearm;
        };
        constexpr std::array<Side, 2> sSides{ {
            { "L", -1, "bip01 l clavicle", "bip01 l upperarm", "bip01 l forearm" },
            { "R", 1, "bip01 r clavicle", "bip01 r upperarm", "bip01 r forearm" },
        } };

        /// Arms are capsules of their own, and hair lies on the shoulder plates in another way.
        constexpr std::array<std::string_view, 8> sTrunkBones{ "bip01 pelvis", "bip01 spine", sSpine1, sSpine2, sNeck,
            sHead, sSides[0].mClavicle, sSides[1].mClavicle };

        /// Most that an end moves from its place on a bare Nord: right, ahead, up; and the least and most radius.
        struct Room
        {
            Vec3 mMove;
            double mLeast;
            double mMost;
        };
        constexpr Room sNeckRoom{ { 0.5, 1, 1 }, 3, 5 };
        constexpr Room sBackRoom{ { 3.5, 4, 1.5 }, 5, 8 };
        constexpr Room sChestRoom{ { 3.5, 5, 1.5 }, 5, 8 };
        constexpr Room sNapeRoom{ { 2.5, 4, 3 }, 2, 5 };
        constexpr Room sShoulderRoom{ { 2, 3.5, 5 }, 2.5, 5.5 };

        /// Highest place that nape and shoulders reach: over it the turned head would close on them.
        constexpr double sCeiling = 116;

        // Lines that look at the armour from outside: across, in steps up to this far from the middle; and heights of
        // the level ones. Where hair does not lie they count less.
        constexpr double sAcross = 1.5;
        constexpr double sWide = 12;
        constexpr double sLow = 85;
        constexpr double sTop = 101;
        constexpr double sFar = 26;
        constexpr double sHairHalf = 9;
        constexpr double sHairChest = 95;
        constexpr double sHairLess = 0.25;
        constexpr int sCollarLow = 112;
        constexpr int sCollarTop = 118;
        constexpr double sCollarFar = 7;

        /// Armour this far outside the capsules is still under the hair, which has a thickness.
        constexpr double sCovered = 0.2;
        /// Beyond, it counts so many times more than a capsule outside the armour.
        constexpr double sBare = 11;
        /// Beyond this a distance no longer counts squared: a buckle does not move the back.
        constexpr double sOdd = 1.5;
        constexpr std::array<double, 4> sSteps{ 1, 0.5, 0.25, 0.12 };
        constexpr int sTurns = 6;

        constexpr double sBareArm = 3.8;

        /// A flat slab inside the trunk: its middle front to back, half its width, its top.
        constexpr double sSlabDeep = 2;
        constexpr double sSlabWide = 9;
        constexpr double sSlabHigh = 101;

        /// Between two points of a plate: 3 cm. And between the samples they are chosen from.
        constexpr double sPlateApart = 2.1;
        constexpr double sPlateFine = 0.9;
        /// From how far outside a plate is looked at, and how much deeper than the first hit is still the outer side.
        constexpr double sPlateFar = 40;
        constexpr double sPlateSame = 0.35;
        /// Points this near even out each other's direction.
        constexpr double sPlateAround = 3.4;

        constexpr double sCell = 5;
        /// Places farther out than this many cells are not looked at: one stray vertex must not fill the memory.
        constexpr int sMostCells = 64;

        Vec3 operator+(const Vec3& a, const Vec3& b)
        {
            return { a[0] + b[0], a[1] + b[1], a[2] + b[2] };
        }
        Vec3 operator-(const Vec3& a, const Vec3& b)
        {
            return { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
        }
        Vec3 operator*(const Vec3& a, double s)
        {
            return { a[0] * s, a[1] * s, a[2] * s };
        }
        double dot(const Vec3& a, const Vec3& b)
        {
            return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
        }
        Vec3 cross(const Vec3& a, const Vec3& b)
        {
            return { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
        }
        double length(const Vec3& a)
        {
            return std::sqrt(dot(a, a));
        }
        Vec3 normalized(const Vec3& a)
        {
            const double l = length(a);
            return l > 0 ? a * (1 / l) : a;
        }
        /// Not so for places that are no numbers either.
        bool isInReach(const Vec3& a)
        {
            return std::all_of(a.begin(), a.end(), [](double x) { return std::abs(x) < sMostCells * sCell; });
        }

        /// A direction of the actor, along the axes of a bone.
        Vec3 turnedInto(const RestBone& bone, const Vec3& v)
        {
            return { dot(v, bone.mAxes[0]), dot(v, bone.mAxes[1]), dot(v, bone.mAxes[2]) };
        }

        const RestBone* find(const RestPose& rest, std::string_view name)
        {
            const auto found = rest.find(std::string(name));
            return found == rest.end() ? nullptr : &found->second;
        }

        /// Way from the nearest point of the slab to a place.
        Vec3 outOf(const Vec3& p)
        {
            return normalized(
                p - Vec3{ std::clamp(p[0], -sSlabWide, sSlabWide), sSlabDeep, std::min(sSlabHigh, p[2]) });
        }

        /// The mesh with what is missing or out of range taken as not there.
        class Mesh
        {
        public:
            explicit Mesh(const WornMesh& mesh)
                : mMesh(mesh)
            {
            }

            std::size_t places() const { return mMesh.mPlaces.size(); }
            const Vec3& place(std::size_t v) const { return mMesh.mPlaces[v]; }
            std::string_view bone(std::size_t v) const
            {
                const int bone = v < mMesh.mMain.size() ? mMesh.mMain[v] : -1;
                return bone >= 0 && static_cast<std::size_t>(bone) < mMesh.mBones.size()
                    ? std::string_view(mMesh.mBones[bone])
                    : std::string_view();
            }
            bool isPlate(std::size_t v) const { return v < mMesh.mPlate.size() && mMesh.mPlate[v] != 0; }

            std::size_t triangles() const { return mMesh.mTriangles.size() / 3; }
            std::uint32_t corner(std::size_t t, std::size_t k) const { return mMesh.mTriangles[t * 3 + k]; }
            bool isWhole(std::size_t t) const
            {
                for (std::size_t k = 0; k < 3; ++k)
                    if (corner(t, k) >= places() || !isInReach(place(corner(t, k))))
                        return false;
                return true;
            }

        private:
            const WornMesh& mMesh;
        };

        /// Some of the triangles, sorted by where they are.
        class Grid
        {
        public:
            Grid(const Mesh& mesh, const std::vector<std::size_t>& triangles)
            {
                std::vector<std::pair<Cell, Cell>> spans;
                for (const std::size_t t : triangles)
                {
                    const Vec3& a = mesh.place(mesh.corner(t, 0));
                    const Vec3& b = mesh.place(mesh.corner(t, 1));
                    const Vec3& c = mesh.place(mesh.corner(t, 2));
                    mFaces.push_back({ a, b - a, c - a });
                    auto& [low, high] = spans.emplace_back();
                    for (std::size_t k = 0; k < 3; ++k)
                    {
                        low[k] = cell(std::min({ a[k], b[k], c[k] }));
                        high[k] = cell(std::max({ a[k], b[k], c[k] }));
                        mLow[k] = std::min(mLow[k], low[k]);
                        mHigh[k] = std::max(mHigh[k], high[k]);
                    }
                }
                mSeen.resize(mFaces.size());
                if (mFaces.empty())
                    return;

                const auto each = [&](auto&& visit) {
                    for (std::uint32_t f = 0; f < spans.size(); ++f)
                        for (int x = spans[f].first[0]; x <= spans[f].second[0]; ++x)
                            for (int y = spans[f].first[1]; y <= spans[f].second[1]; ++y)
                                for (int z = spans[f].first[2]; z <= spans[f].second[2]; ++z)
                                    visit(f, index({ x, y, z }));
                };
                mStart.resize(index(mHigh) + 2);
                each([&](std::uint32_t, std::size_t i) { ++mStart[i + 1]; });
                for (std::size_t i = 1; i < mStart.size(); ++i)
                    mStart[i] += mStart[i - 1];
                mList.resize(mStart.back());
                std::vector<std::uint32_t> next = mStart;
                each([&](std::uint32_t f, std::size_t i) { mList[next[i]++] = f; });
            }

            /// How far the first triangle along a direction is, whatever side it shows. Infinity when none is in reach.
            double first(const Vec3& from, const Vec3& way, double reach)
            {
                double far = sInfinity;
                if (mFaces.empty())
                    return far;
                ++mRay;
                const double steps = std::ceil(reach / (sCell / 2));
                Cell old{ sMostCells + 1, 0, 0 };
                for (double s = 0; s <= steps; ++s)
                {
                    const Vec3 p = from + way * (s / steps * reach);
                    const Cell at{ cell(p[0]), cell(p[1]), cell(p[2]) };
                    if (at == old)
                        continue;
                    old = at;
                    if (at[0] < mLow[0] || at[1] < mLow[1] || at[2] < mLow[2] || at[0] > mHigh[0] || at[1] > mHigh[1]
                        || at[2] > mHigh[2])
                        continue;
                    const std::size_t i = index(at);
                    for (std::uint32_t n = mStart[i]; n < mStart[i + 1]; ++n)
                    {
                        const std::uint32_t f = mList[n];
                        if (mSeen[f] == mRay)
                            continue;
                        mSeen[f] = mRay;
                        const double d = hit(mFaces[f], from, way);
                        if (d > 0 && d <= reach && d < far)
                            far = d;
                    }
                }
                return far;
            }

        private:
            using Cell = std::array<int, 3>;
            struct Face
            {
                Vec3 mCorner;
                Vec3 mU;
                Vec3 mV;
            };

            static int cell(double x)
            {
                return static_cast<int>(std::clamp<double>(std::floor(x / sCell), -sMostCells, sMostCells));
            }

            std::size_t index(const Cell& c) const
            {
                const auto from = [&](std::size_t k) { return static_cast<std::size_t>(c[k] - mLow[k]); };
                const auto size = [&](std::size_t k) { return static_cast<std::size_t>(mHigh[k] - mLow[k] + 1); };
                return (from(0) * size(1) + from(1)) * size(2) + from(2);
            }

            /// 0 when missed.
            static double hit(const Face& face, const Vec3& from, const Vec3& way)
            {
                const Vec3 h = cross(way, face.mV);
                const double det = dot(face.mU, h);
                if (std::abs(det) < 1e-9)
                    return 0;
                const Vec3 s = from - face.mCorner;
                const double u = dot(s, h) / det;
                if (u < 0 || u > 1)
                    return 0;
                const Vec3 q = cross(s, face.mU);
                const double v = dot(way, q) / det;
                if (v < 0 || u + v > 1)
                    return 0;
                const double d = dot(face.mV, q) / det;
                return d <= 1e-6 ? 0 : d;
            }

            std::vector<Face> mFaces;
            Cell mLow{ sMostCells, sMostCells, sMostCells };
            Cell mHigh{ -sMostCells, -sMostCells, -sMostCells };
            std::vector<std::uint32_t> mStart; // for each cell, where its faces begin in mList
            std::vector<std::uint32_t> mList;
            std::vector<std::uint32_t> mSeen; // for each face, the last ray that met it
            std::uint32_t mRay = 0;
        };

        /// Place at rest in the space of the actor.
        struct End
        {
            std::string_view mBone;
            Vec3 mPlace;
            double mRadius;
        };

        struct Bar
        {
            std::string mName;
            End mA;
            End mB;
            const Room* mRoom = nullptr;
        };

        /// Measured on `b_n_nord_m_head_01`, a joint's own thickness inside the hair as modelled. Hair is worn without
        /// a helmet, so no armour changes them.
        std::vector<Bar> headBars()
        {
            return {
                { "Cranio", { sHead, { 0.05, 3.5, 127 }, 3.8 }, { sHead, { 0.05, 7.4, 127 }, 3.8 } },
                { "Viso", { sHead, { 0.05, 3.6, 121 }, 3.3 }, { sHead, { 0.05, 8.8, 121 }, 3.3 } },
                // Short and high, within Viso: with the head turned to a side a lock must still pass between jaw and
                // shoulder.
                { "Mandibola", { sHead, { 0.05, 5, 121.5 }, 2.1 }, { sHead, { 0.05, 7.8, 121.5 }, 2.1 } },
            };
        }

        /// What is fitted, as on a body in clothes.
        std::vector<Bar> trunkBars()
        {
            // Slabs of the trunk, one over the other. Low ones, so that chest and back keep their curve.
            constexpr std::array<std::pair<double, std::string_view>, 4> bands{ { { 87.25, sSpine1 },
                { 93.75, sSpine2 }, { 100.25, sSpine2 }, { 106.75, sSpine2 } } };

            std::vector<Bar> bars;
            bars.push_back(
                { "Collo", { sNeck, { 0, 2.9, 113 }, 3.8 }, { sHead, { 0.05, 3.7, 119 }, 3.4 }, &sNeckRoom });
            for (std::size_t b = 0; b < bands.size(); ++b)
            {
                const auto [z, bone] = bands[b];
                const std::string number = std::to_string(b + 1);
                bars.push_back(
                    { "Schiena " + number, { bone, { -4.5, 2, z }, 7 }, { bone, { 4.5, 2, z }, 7 }, &sBackRoom });
                bars.push_back(
                    { "Petto " + number, { bone, { -4.5, 5, z }, 7 }, { bone, { 4.5, 5, z }, 7 }, &sChestRoom });
            }
            bars.push_back(
                { "Nuca", { sSpine2, { -3, -0.5, 112 }, 3.5 }, { sSpine2, { 3, -0.5, 112 }, 3.5 }, &sNapeRoom });
            for (const Side& side : sSides)
            {
                const std::string name(side.mName);
                const double out = side.mOut;
                bars.push_back({ "Spalla " + name, { sSpine2, { 4 * out, 4.5, 110.5 }, 4 },
                    { side.mClavicle, { 10 * out, 3.5, 109 }, 4 }, &sShoulderRoom });
                bars.push_back({ "Trapezio " + name, { sSpine2, { 4 * out, 1, 111 }, 4 },
                    { side.mClavicle, { 10 * out, 1, 109.5 }, 4 }, &sShoulderRoom });
            }
            return bars;
        }

        /// A place on the outer side of the armour and how much it counts.
        struct Spot
        {
            Vec3 mPlace;
            double mWeight;
        };

        /// The outer side of trunk, shoulders and collar at rest, where hair can lie.
        std::vector<Spot> findSpots(const Mesh& mesh)
        {
            std::vector<std::size_t> seen;
            for (std::size_t t = 0; t < mesh.triangles(); ++t)
            {
                if (!mesh.isWhole(t))
                    continue;
                const std::uint32_t v = mesh.corner(t, 0);
                if (!mesh.isPlate(v)
                    && std::find(sTrunkBones.begin(), sTrunkBones.end(), mesh.bone(v)) != sTrunkBones.end())
                    seen.push_back(t);
            }
            Grid grid(mesh, seen);

            std::vector<Spot> spots;
            const auto look = [&](const Vec3& from, const Vec3& way, double far) {
                const double hit = grid.first(from + way * far, way * -1, far);
                if (hit == sInfinity)
                    return;
                const Vec3 p = from + way * (far - hit);
                const bool hair = std::abs(p[0]) <= sHairHalf && (p[1] < 3 || p[2] > sHairChest);
                spots.push_back({ p, hair ? 1 : sHairLess });
            };
            for (double x = -sWide; x <= sWide; x += sAcross)
                for (const double side : { -1.0, 1.0 })
                {
                    for (double z = sLow; z < sTop; z += sAcross)
                        look({ x, sSlabDeep, z }, { 0, side, 0 }, sFar);
                    for (double turn = 0; turn < std::numbers::pi / 2; turn += sAcross / 12)
                        look({ x, sSlabDeep, sTop }, { 0, side * std::cos(turn), std::sin(turn) }, sFar);
                }
            // Around the neck: a collar stands up.
            for (int z = sCollarLow; z < sCollarTop; ++z)
                for (int turn = 0; turn < 24; ++turn)
                {
                    const double angle = turn * std::numbers::pi / 12;
                    look({ 0, 3, static_cast<double>(z) }, { std::sin(angle), std::cos(angle), 0 }, sCollarFar);
                }
            return spots;
        }

        /// x y z radius of both ends.
        using Numbers = std::array<double, 8>;

        /// Units from a place to the skin of a capsule, less than 0 inside.
        class Capsule
        {
        public:
            explicit Capsule(const Numbers& v)
                : mFrom{ v[0], v[1], v[2] }
                , mAxis{ v[4] - v[0], v[5] - v[1], v[6] - v[2] }
                , mRadiusA(v[3])
                , mRadiusB(v[7])
                , mLess(v[3] - v[7])
                , mLong(length(mAxis))
                , mIsBall(mLong <= std::abs(mLess))
                , mSlope(mIsBall ? 0 : mLess / mLong / std::sqrt(1 - mLess / mLong * (mLess / mLong)))
            {
            }

            double distance(const Vec3& place) const
            {
                const Vec3 p = place - mFrom;
                if (mIsBall) // one end holds the other
                    return mLess > 0 ? length(p) - mRadiusA : length(p - mAxis) - mRadiusB;
                const double along = dot(p, mAxis) / mLong;
                const double side2 = std::max(0.0, dot(p, p) - along * along);
                const double u = std::clamp((along - std::sqrt(side2) * mSlope) / mLong, 0.0, 1.0);
                const double rest = along - u * mLong;
                return std::sqrt(side2 + rest * rest) - (mRadiusA - u * mLess);
            }

        private:
            Vec3 mFrom;
            Vec3 mAxis;
            double mRadiusA;
            double mRadiusB;
            double mLess;
            double mLong;
            bool mIsBall;
            double mSlope;
        };

        double cost(double d)
        {
            const double far = d > 0 ? std::max(0.0, d - sCovered) : -d;
            return (d > 0 ? sBare : 1) * (far < sOdd ? far * far : sOdd * (2 * far - sOdd));
        }

        /// Moves the ends and the radii, one number at a time, until the capsules together lie on the armour.
        void fit(std::vector<Bar>& bars, const std::vector<Spot>& spots)
        {
            if (spots.empty())
                return;

            struct Fitted
            {
                Numbers mNow;
                Numbers mLeast;
                Numbers mMost;
                bool mHasCeiling; // the neck goes up into the head and is let through
                std::vector<double> mDistance; // to each spot
            };
            const auto measure = [&](Fitted& f) {
                const Capsule capsule(f.mNow);
                for (std::size_t i = 0; i < spots.size(); ++i)
                    f.mDistance[i] = capsule.distance(spots[i].mPlace);
            };

            std::vector<Fitted> all;
            for (const Bar& bar : bars)
            {
                Fitted& f = all.emplace_back();
                f.mHasCeiling = bar.mRoom != &sNeckRoom;
                for (std::size_t e = 0; e < 2; ++e)
                {
                    const End& end = e == 0 ? bar.mA : bar.mB;
                    // An end on the head stays: hair on the skull begins just over it.
                    const bool stays = end.mBone == sHead;
                    for (std::size_t k = 0; k < 4; ++k)
                    {
                        const std::size_t n = e * 4 + k;
                        f.mNow[n] = k == 3 ? end.mRadius : end.mPlace[k];
                        if (stays)
                            f.mLeast[n] = f.mMost[n] = f.mNow[n];
                        else if (k == 3)
                        {
                            f.mLeast[n] = bar.mRoom->mLeast;
                            f.mMost[n] = bar.mRoom->mMost;
                        }
                        else
                        {
                            f.mLeast[n] = f.mNow[n] - bar.mRoom->mMove[k];
                            f.mMost[n] = f.mNow[n] + bar.mRoom->mMove[k];
                        }
                    }
                }
                f.mDistance.resize(spots.size());
                measure(f);
            }

            // For each spot the nearest of the others, while one capsule moves.
            std::vector<double> others(spots.size());
            const auto total = [&](const Numbers& v, double enough) {
                const Capsule capsule(v);
                double sum = 0;
                for (std::size_t i = 0; i < spots.size() && sum < enough; ++i)
                    sum += spots[i].mWeight * cost(std::min(others[i], capsule.distance(spots[i].mPlace)));
                return sum;
            };

            for (const double step : sSteps)
                for (int turn = 0; turn < sTurns; ++turn)
                {
                    bool moved = false;
                    for (Fitted& f : all)
                    {
                        std::fill(others.begin(), others.end(), sInfinity);
                        for (const Fitted& other : all)
                            if (&other != &f)
                                for (std::size_t i = 0; i < others.size(); ++i)
                                    others[i] = std::min(others[i], other.mDistance[i]);

                        double best = total(f.mNow, sInfinity);
                        bool any = false;
                        for (std::size_t k = 0; k < f.mNow.size(); ++k)
                            for (const double way : { step, -step })
                            {
                                const std::size_t top = (k & 4) + 2;
                                Numbers next = f.mNow;
                                next[k] = std::clamp(next[k] + way, f.mLeast[k], f.mMost[k]);
                                if (f.mHasCeiling)
                                    next[top] = std::min(next[top], sCeiling - next[top + 1]);
                                const double now = total(next, best);
                                if (now < best - 1e-6)
                                {
                                    best = now;
                                    f.mNow = next;
                                    any = true;
                                }
                            }
                        if (any)
                        {
                            moved = true;
                            measure(f);
                        }
                    }
                    if (!moved)
                        break;
                }

            for (std::size_t b = 0; b < bars.size(); ++b)
            {
                const Numbers& v = all[b].mNow;
                bars[b].mA.mPlace = { v[0], v[1], v[2] };
                bars[b].mA.mRadius = v[3];
                bars[b].mB.mPlace = { v[4], v[5], v[6] };
                bars[b].mB.mRadius = v[7];
            }
        }

        /// Thickness of a sleeve or of an arm piece around the bone.
        double findSleeve(const Mesh& mesh, std::string_view upperArm, const Vec3& from, const Vec3& to)
        {
            const Vec3 axis = normalized(to - from);
            std::vector<double> far;
            for (std::size_t v = 0; v < mesh.places(); ++v)
            {
                if (mesh.isPlate(v) || mesh.bone(v) != upperArm || !isInReach(mesh.place(v)))
                    continue;
                const Vec3 p = mesh.place(v) - from;
                far.push_back(length(p - axis * dot(p, axis)));
            }
            if (far.size() < 8)
                return sBareArm;
            const auto wanted = far.begin()
                + static_cast<std::ptrdiff_t>(std::floor(0.8 * static_cast<double>(far.size() - 1) + 0.5));
            std::nth_element(far.begin(), wanted, far.end());
            return std::clamp(*wanted, 3.0, 6.0);
        }

        std::vector<PlatePoint> findPlatePoints(const Mesh& mesh, const RestPose& rest)
        {
            struct Kept
            {
                Vec3 mPlace;
                Vec3 mNormal;
                std::string_view mBone;
                const RestBone* mRest;
            };
            std::vector<std::size_t> plates;
            for (std::size_t t = 0; t < mesh.triangles(); ++t)
                if (mesh.isWhole(t) && mesh.isPlate(mesh.corner(t, 0)))
                    plates.push_back(t);
            Grid grid(mesh, plates);

            std::vector<Kept> kept;
            for (const std::size_t t : plates)
            {
                const std::string_view name = mesh.bone(mesh.corner(t, 0));
                const RestBone* bone = find(rest, name);
                if (bone == nullptr)
                    continue;
                const Vec3& a = mesh.place(mesh.corner(t, 0));
                const Vec3 u = mesh.place(mesh.corner(t, 1)) - a;
                const Vec3 v = mesh.place(mesh.corner(t, 2)) - a;
                const Vec3 across = cross(u, v);
                if (length(across) < 1e-6)
                    continue;
                const Vec3 n = normalized(across);
                const int cuts = std::max(
                    1, static_cast<int>(std::ceil(std::max({ length(u), length(v), length(u - v) }) / sPlateFine)));
                for (int i = 0; i <= cuts; ++i)
                    for (int j = 0; i + j <= cuts; ++j)
                    {
                        const Vec3 p = a + u * (static_cast<double>(i) / cuts) + v * (static_cast<double>(j) / cuts);
                        const auto isNear = [&](const Kept& k) {
                            const Vec3 d = k.mPlace - p;
                            return dot(d, d) < sPlateApart * sPlateApart;
                        };
                        if (std::any_of(kept.begin(), kept.end(), isNear))
                            continue;
                        const Vec3 out = outOf(p);
                        if (grid.first(p + out * sPlateFar, out * -1, sPlateFar + 1) < sPlateFar - sPlateSame)
                            continue;
                        kept.push_back({ p, dot(n, out) < 0 ? n * -1 : n, name, bone });
                    }
            }

            std::vector<PlatePoint> points;
            for (const Kept& own : kept)
            {
                Vec3 n{};
                for (const Kept& k : kept)
                    if (k.mBone == own.mBone)
                        n = n + k.mNormal * std::max(0.0, 1 - length(k.mPlace - own.mPlace) / sPlateAround);
                points.push_back({ std::string(own.mBone), turnedInto(*own.mRest, own.mPlace - own.mRest->mPlace),
                    turnedInto(*own.mRest, normalized(n)) });
            }
            return points;
        }
    }

    Worn fitWorn(const WornMesh& worn, const RestPose& rest)
    {
        // Without a head there is no hair either.
        if (find(rest, sHead) == nullptr)
            return {};

        const Mesh mesh(worn);
        std::vector<Bar> bars = headBars();

        std::vector<Bar> trunk = trunkBars();
        std::erase_if(trunk,
            [&](const Bar& bar) { return find(rest, bar.mA.mBone) == nullptr || find(rest, bar.mB.mBone) == nullptr; });
        fit(trunk, findSpots(mesh));
        std::move(trunk.begin(), trunk.end(), std::back_inserter(bars));

        for (const Side& side : sSides)
        {
            const RestBone* a = find(rest, side.mUpperArm);
            const RestBone* b = find(rest, side.mForearm);
            if (a == nullptr || b == nullptr)
                continue;
            const double thick = findSleeve(mesh, side.mUpperArm, a->mPlace, b->mPlace);
            bars.push_back({ "Braccio " + std::string(side.mName), { side.mUpperArm, a->mPlace, thick },
                { side.mForearm, b->mPlace, thick * 0.85 } });
        }

        Worn result;
        for (const Bar& bar : bars)
        {
            const RestBone& a = *find(rest, bar.mA.mBone);
            const RestBone& b = *find(rest, bar.mB.mBone);
            result.mBodies.push_back({ bar.mName, std::string(bar.mA.mBone), std::string(bar.mB.mBone),
                turnedInto(a, bar.mA.mPlace - a.mPlace), turnedInto(b, bar.mB.mPlace - b.mPlace), bar.mA.mRadius,
                bar.mB.mRadius });
        }
        result.mPlates = findPlatePoints(mesh, rest);
        return result;
    }
}
