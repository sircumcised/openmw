#include "clothworn.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

namespace SceneUtil::Cloth
{
    namespace
    {
        using Hair::Vec3;

        // Square units of armour for each point looked at.
        constexpr double sGrain = 1.5;
        // Fewer points than these say nothing.
        constexpr std::size_t sEnough = 12;
        // Share of the surface left outside at each edge of the trunk, and of a limb.
        constexpr double sEdge = 0.04;
        constexpr double sCovered = 0.85;
        // How much of the width of a slab counts: a skirt curves away at its sides.
        constexpr double sFace = 0.7;
        // How far a fitted radius may go from the bare body.
        constexpr double sThinnest = 0.6;
        constexpr double sThickest = 2;
        // Most that the middle of a limb moves to the middle of what covers it, units.
        constexpr double sShift = 3;

        /// Offset along the axes of the actor at rest (right, ahead, up), and the radius. Game units.
        struct End
        {
            std::string mBone;
            Vec3 mAt{};
            double mRadius = 0;
        };

        enum class Face
        {
            Both,
            Back,
            Front
        };

        struct Part
        {
            std::string mName;
            // Bones whose surface it stands for, so that a hanging arm does not fatten the hip.
            std::vector<std::string> mOwners;
            End mFrom;
            End mTo;
            // Lies from side to side and stands for the trunk between these two heights at rest. 0: it runs along a limb.
            double mLow = 0;
            double mHigh = 0;
            // Stands only for the back or the front of what is there, as a slab as thick as on the bare body.
            Face mFace = Face::Both;
        };

        /// The trunk is wide and flat: a capsule across it has the depth of the body for its thickness.
        Part across(std::string name, std::vector<std::string> owners, const std::string& bone, double half, double y,
            double z, double radius, double low, double high, Face face = Face::Both)
        {
            return { std::move(name), std::move(owners), { bone, { -half, y, z }, radius }, { bone, { half, y, z }, radius },
                low, high, face };
        }

        const std::vector<Part>& body()
        {
            static const std::vector<Part> parts = [] {
                const std::vector<std::string> hips{ "bip01 pelvis", "bip01 spine" };
                // Skirts and tassets hang stiff from the pelvis, over the thighs.
                std::vector<Part> out{
                    across("skirt back", hips, "bip01 pelvis", 3, -1, -10, 5, 57, 72, Face::Back),
                    across("skirt front", hips, "bip01 pelvis", 3, 1, -10, 5, 57, 72, Face::Front),
                    across("pelvis", hips, "bip01 pelvis", 4.5, 0, 0, 8, 70, 81),
                    across("waist", { "bip01 pelvis", "bip01 spine", "bip01 spine1" }, "bip01 spine", 3, 0.5, 4, 7, 81, 92),
                    across("chest", { "bip01 spine1", "bip01 spine2" }, "bip01 spine2", 4.5, 0.5, -3, 8, 92, 108),
                    { "shoulders", { "bip01 spine2", "bip01 l clavicle", "bip01 r clavicle" },
                        { "bip01 l upperarm", {}, 5 }, { "bip01 r upperarm", {}, 5 }, 104, 115 },
                };
                for (const std::string side : { "bip01 l ", "bip01 r " })
                {
                    const auto along = [&](const char* bone, double a, const char* next, double b) {
                        out.push_back({ side + bone, { side + bone }, { side + bone, {}, a }, { side + next, {}, b } });
                    };
                    along("thigh", 7, "calf", 4.5);
                    along("calf", 4.5, "foot", 3.5);
                    along("upperarm", 4.5, "forearm", 3.2);
                    along("forearm", 3.2, "hand", 2.2);
                    // In play the fingers are bent by 80 degrees: a palm that ends at a finger joint swings away from
                    // the back of the hand.
                    out.push_back({ side + "hand", { side + "hand" }, { side + "hand", {}, 2.5 },
                        { side + "hand", { 0, 0, -6 }, 2.5 } });
                    out.push_back({ side + "fingers",
                        { side + "finger1", side + "finger11", side + "finger2", side + "finger21" },
                        { side + "finger2", { 0, 1, 0 }, 2.5 }, { side + "finger21", { 0, 1, -2 }, 2.5 } });
                    // From the heel to the toes, along the sole.
                    out.push_back({ side + "foot", { side + "foot" }, { side + "foot", { 0, -1, -2 }, 3.5 },
                        { side + "foot", { 0, 10, -4 }, 2.5 } });
                }
                return out;
            }();
            return parts;
        }

        double dot(const Vec3& a, const Vec3& b)
        {
            return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
        }
        Vec3 less(const Vec3& a, const Vec3& b)
        {
            return { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
        }
        Vec3 cross(const Vec3& a, const Vec3& b)
        {
            return { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
        }

        const Hair::RestBone& boneOf(const Hair::RestPose& rest, const std::string& name)
        {
            const auto found = rest.find(name);
            if (found == rest.end())
                throw std::runtime_error("no bone " + name);
            return found->second;
        }

        Vec3 local(const End& end, const Hair::RestPose& rest)
        {
            const Hair::RestBone& bone = boneOf(rest, end.mBone);
            return { dot(end.mAt, bone.mAxes[0]), dot(end.mAt, bone.mAxes[1]), dot(end.mAt, bone.mAxes[2]) };
        }

        Vec3 place(const End& end, const Hair::RestPose& rest)
        {
            const Vec3& at = boneOf(rest, end.mBone).mPlace;
            return { end.mAt[0] + at[0], end.mAt[1] + at[1], end.mAt[2] + at[2] };
        }

        struct Point
        {
            Vec3 mAt;
            int mBone;
        };

        /// Points spread evenly over what the actor wears, without the shoulder plates.
        std::vector<Point> surface(const Hair::WornMesh& mesh)
        {
            std::vector<Point> out;
            for (std::size_t t = 0; t + 2 < mesh.mTriangles.size(); t += 3)
            {
                const std::uint32_t first = mesh.mTriangles[t];
                if (mesh.mPlate[first] || mesh.mMain[first] < 0)
                    continue;
                const Vec3& a = mesh.mPlaces[first];
                const Vec3 b = less(mesh.mPlaces[mesh.mTriangles[t + 1]], a), c = less(mesh.mPlaces[mesh.mTriangles[t + 2]], a);
                const Vec3 n = cross(b, c);
                const double area = std::sqrt(dot(n, n)) / 2;
                const double points
                    = std::floor(area / sGrain + (std::fmod(static_cast<double>(t) * 0.618034, 1) - 0.5) + 0.5);
                for (double k = 0; k < points; ++k)
                {
                    double u = std::fmod(0.5 + k * 0.7548777, 1), v = std::fmod(0.5 + k * 0.5698403, 1);
                    if (u + v > 1)
                    {
                        u = 1 - u;
                        v = 1 - v;
                    }
                    out.push_back({ { a[0] + u * b[0] + v * c[0], a[1] + u * b[1] + v * c[1], a[2] + u * b[2] + v * c[2] },
                        mesh.mMain[first] });
                }
            }
            return out;
        }

        /// Sorts `list`. The number that this share of them lies under.
        double part(std::vector<double>& list, double share)
        {
            std::sort(list.begin(), list.end());
            return list[std::min(list.size() - 1, static_cast<std::size_t>(share * static_cast<double>(list.size())))];
        }

        std::pair<End, End> trunk(const Part& body, const std::vector<Vec3>& mine, const Hair::RestPose& rest)
        {
            std::vector<Vec3> inside;
            for (const Vec3& p : mine)
                if (p[2] >= body.mLow && p[2] <= body.mHigh)
                    inside.push_back(p);
            if (inside.size() < sEnough)
                return { body.mFrom, body.mTo };
            const bool slab = body.mFace != Face::Both;
            std::vector<double> deep;
            for (const Vec3& p : inside)
                deep.push_back(p[1]);
            const double back = part(deep, sEdge), front = part(deep, 1 - sEdge), own = body.mFrom.mRadius;
            const double radius = slab ? std::min(own, (front - back) / 2)
                                       : std::clamp((front - back) / 2, sThinnest * own, sThickest * own);
            const double y = body.mFace == Face::Front ? front - radius : back + radius;
            std::vector<double> sides;
            for (const Vec3& p : inside)
                if (!slab || std::abs(p[1] - y) < radius)
                    sides.push_back(std::abs(p[0]));
            // A sheet with no thickness has nothing within its radius.
            if (sides.empty())
                return { body.mFrom, body.mTo };
            const double half = std::max(0.0, part(sides, slab ? sFace : 1 - sEdge) - radius);
            const auto end = [&](const End& from, double x) -> End {
                const Vec3& at = boneOf(rest, from.mBone).mPlace;
                return { from.mBone, { x - at[0], y - at[1], from.mAt[2] }, radius };
            };
            return { end(body.mFrom, -half), end(body.mTo, half) };
        }

        std::pair<End, End> limb(const Part& body, const std::vector<Vec3>& mine, const Hair::RestPose& rest)
        {
            const Vec3 a = place(body.mFrom, rest), b = place(body.mTo, rest);
            Vec3 axis = less(b, a);
            const double length = std::sqrt(dot(axis, axis));
            if (length < 1e-6)
                return { body.mFrom, body.mTo };
            for (double& x : axis)
                x /= length;
            // Outward, and across: about ahead.
            const double side = a[0] > 0 ? 1 : a[0] < 0 ? -1 : 0;
            Vec3 u{ side - axis[0] * axis[0] * side, -axis[1] * axis[0] * side, -axis[2] * axis[0] * side };
            const double wide = std::sqrt(dot(u, u));
            if (wide < 1e-6)
                return { body.mFrom, body.mTo };
            for (double& x : u)
                x /= wide;
            const Vec3 v = cross(axis, u);
            const auto fit = [&](const End& end, bool upper) -> End {
                std::vector<double> us, vs;
                for (const Vec3& p : mine)
                {
                    const Vec3 way = less(p, a);
                    if ((dot(way, axis) < length / 2) != upper)
                        continue;
                    us.push_back(dot(way, u));
                    vs.push_back(dot(way, v));
                }
                if (us.size() < sEnough)
                    return end;
                std::vector<double> su = us, sv = vs;
                const double inner = part(su, sEdge), outer = part(su, 1 - sEdge), low = part(sv, sEdge),
                             high = part(sv, 1 - sEdge);
                const double mv = std::clamp((low + high) / 2, -sShift, sShift), middle = (inner + outer) / 2;
                std::vector<double> reach;
                for (std::size_t i = 0; i < us.size(); ++i)
                    reach.push_back(std::hypot(us[i] - middle, vs[i] - mv));
                const double radius = std::clamp(
                    std::min(part(reach, sCovered), (high - low) / 2), sThinnest * end.mRadius, sThickest * end.mRadius);
                // A skirt over a thigh is deeper than it is wide: the capsule then grows towards the other leg, never
                // outward.
                const double mu = std::clamp(std::min(middle, outer - radius), -sShift, sShift);
                return { end.mBone,
                    { end.mAt[0] + mu * u[0] + mv * v[0], end.mAt[1] + mu * u[1] + mv * v[1],
                        end.mAt[2] + mu * u[2] + mv * v[2] },
                    radius };
            };
            return { fit(body.mFrom, true), fit(body.mTo, false) };
        }
    }

    std::vector<Hair::BodySpec> fitCapsules(const Hair::WornMesh& mesh, const Hair::RestPose& rest)
    {
        const std::vector<Point> points = surface(mesh);
        std::vector<Hair::BodySpec> out;
        for (const Part& part : body())
        {
            std::vector<char> owns;
            for (const std::string& bone : mesh.mBones)
                owns.push_back(std::find(part.mOwners.begin(), part.mOwners.end(), bone) != part.mOwners.end());
            std::vector<Vec3> mine;
            for (const Point& point : points)
                if (owns[static_cast<std::size_t>(point.mBone)])
                    mine.push_back(point.mAt);
            const auto [from, to] = part.mHigh > 0 ? trunk(part, mine, rest) : limb(part, mine, rest);
            out.push_back({ part.mName, from.mBone, to.mBone, local(from, rest), local(to, rest), from.mRadius, to.mRadius });
        }
        return out;
    }
}
