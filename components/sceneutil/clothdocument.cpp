#include "clothdocument.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <sstream>
#include <stdexcept>

namespace SceneUtil::Cloth
{
    namespace
    {
        constexpr std::string_view sMagic = "NMCLOTH1";
        constexpr std::size_t sMostParticles = 4096;
        constexpr std::size_t sMostVertices = 65535;
        static_assert(std::endian::native == std::endian::little);

        class Lists
        {
        public:
            explicit Lists(std::string_view bytes)
            {
                if (!bytes.starts_with(sMagic))
                    throw std::runtime_error("not a cloth document");
                for (std::size_t at = sMagic.size(); at < bytes.size();)
                {
                    const std::size_t length = static_cast<unsigned char>(bytes[at]);
                    if (bytes.size() - at < length + 6)
                        throw std::runtime_error("cut short");
                    std::string name(bytes.substr(at + 1, length));
                    const auto type = static_cast<unsigned char>(bytes[at + 1 + length]);
                    std::uint32_t count;
                    std::memcpy(&count, bytes.data() + at + 2 + length, 4);
                    at += length + 6;
                    if (type > 3)
                        throw std::runtime_error(name + " is of no known type");
                    const std::size_t size = std::size_t{ count } * sSizes[type];
                    if (bytes.size() - at < size)
                        throw std::runtime_error(name + " is cut short");
                    mLists.insert_or_assign(std::move(name), List{ type, bytes.substr(at, size) });
                    at += size;
                }
            }

            bool has(const std::string& name) const { return mLists.contains(name); }

            /// `count`: how many there must be, or any number.
            template <class T>
            std::vector<T> get(const std::string& name, std::size_t count = sAny) const
            {
                const auto found = mLists.find(name);
                if (found == mLists.end())
                    throw std::runtime_error("no " + name);
                if (found->second.mType != sType<T>)
                    throw std::runtime_error(name + " is of another type");
                std::vector<T> out(found->second.mBytes.size() / sizeof(T));
                if (!out.empty())
                    std::memcpy(out.data(), found->second.mBytes.data(), out.size() * sizeof(T));
                if (count != sAny && out.size() != count)
                    throw std::runtime_error(
                        name + " has " + std::to_string(out.size()) + " numbers, not " + std::to_string(count));
                if constexpr (std::is_floating_point_v<T>)
                    if (std::any_of(out.begin(), out.end(),
                            [&](T x) { return std::isnan(x) || (std::isinf(x) && name != "maxDistance" && name != "backstop"); }))
                        throw std::runtime_error(name + " has something that is not a number");
                return out;
            }

            template <class T>
            std::vector<T> places(const std::string& name, std::size_t below, std::size_t count = sAny) const
            {
                std::vector<T> out = get<T>(name, count);
                if (std::any_of(out.begin(), out.end(), [&](T x) { return x >= below; }))
                    throw std::runtime_error(name + " points outside");
                return out;
            }

            static constexpr std::size_t sAny = static_cast<std::size_t>(-1);

        private:
            struct List
            {
                unsigned char mType;
                std::string_view mBytes;
            };
            static constexpr std::size_t sSizes[]{ 4, 4, 1, 8 };
            template <class T>
            static constexpr unsigned char sType = std::is_same_v<T, float> ? 0
                : std::is_same_v<T, std::uint32_t>                          ? 1
                : std::is_same_v<T, std::uint8_t>                           ? 2
                                                                            : 3;
            std::map<std::string, List> mLists;
        };

        int whole(double x, int least, int most, const char* name)
        {
            if (!(x >= least && x <= most))
                throw std::runtime_error(std::string(name) + " is out of range");
            return static_cast<int>(x);
        }

        /// Starts of parts of a list: from 0 to its end, never back.
        void checkStarts(const std::vector<std::uint32_t>& starts, std::size_t end, const std::string& name)
        {
            if (starts.size() < 2 || starts.front() != 0 || starts.back() != end
                || !std::is_sorted(starts.begin(), starts.end()))
                throw std::runtime_error(name + " does not hold together");
        }
    }

    std::string boneName(std::size_t bone)
    {
        return std::string("NMCloth ") + (bone < 10 ? "0" : "") + std::to_string(bone);
    }

    Document parseDocument(std::string_view bytes)
    {
        const Lists lists(bytes);
        Document out;

        const std::vector<double> s = lists.get<double>("solver", 11);
        out.mSettings.mSubSteps = whole(s[0], 1, 32, "subSteps");
        out.mSettings.mPasses = whole(s[1], 1, 32, "passes");
        out.mSettings.mThreadRounds = whole(s[2], 1, 32, "threadRounds");
        out.mSettings.mGravity = s[3];
        out.mSettings.mContactRounds = whole(s[4], 0, 32, "contactRounds");
        out.mSettings.mTouchedRounds = whole(s[5], 0, 32, "touchedRounds");
        out.mSettings.mFollowRounds = whole(s[6], 0, 32, "followRounds");
        out.mSettings.mSelfDistance = s[7];
        out.mSettings.mMaxSpeed = s[8];
        out.mSettings.mMargin = s[9];
        out.mSettings.mGroundFriction = s[10];
        const std::vector<double> m = lists.get<double>("material", 9);
        out.mMaterial = { m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8] };
        if (out.mMaterial.mDensity <= 0)
            throw std::runtime_error("density must be above 0");
        const std::vector<double> i = lists.get<double>("inertia", 6);
        out.mInertia = { i[0], i[1], i[2], i[3], i[4], i[5] };

        out.mFreedom = lists.get<float>("freedom");
        const std::size_t n = out.mFreedom.size();
        if (n == 0 || n > sMostParticles)
            throw std::runtime_error("too many particles, or none");
        out.mRest = lists.get<float>("rest", n * 3);
        out.mArea = lists.get<float>("area", n);
        out.mMaxDistance = lists.get<float>("maxDistance", n);
        out.mBackstop = lists.get<float>("backstop", n);
        out.mMask = lists.get<std::uint32_t>("mask", n);
        out.mTriangles = lists.places<std::uint32_t>("triangles", n);
        if (out.mTriangles.empty() || out.mTriangles.size() % 3 != 0)
            throw std::runtime_error("triangles do not hold together");
        out.mFacing = lists.get<float>("facing", n * 3);
        const std::size_t triangles = out.mTriangles.size() / 3;
        out.mAirOrder = lists.places<std::uint32_t>("airOrder", triangles, triangles);
        for (std::size_t k = 0; k < n; ++k)
            if (out.mFreedom[k] > 0 && !(out.mArea[k] > 0))
                throw std::runtime_error("a free particle without a weight");
        for (std::size_t k = 0; k < n; ++k)
            if (!std::isinf(out.mMaxDistance[k]) && std::isinf(out.mBackstop[k]))
                throw std::runtime_error("a particle with a limit and no backstop");

        for (std::size_t b = 0; lists.has("c" + std::to_string(b) + ".head"); ++b)
        {
            const std::string name = "c" + std::to_string(b) + ".";
            const std::vector<std::uint32_t> head = lists.get<std::uint32_t>(name + "head", 3);
            Block block;
            if (head[0] > 3 || head[1] != (head[0] == static_cast<std::uint32_t>(Kind::Bend) ? 4u : 2u))
                throw std::runtime_error(name + "head is of no known kind");
            block.mKind = static_cast<Kind>(head[0]);
            block.mArity = head[1];
            block.mOneSided = head[2] != 0;
            block.mRest = lists.get<float>(name + "rest");
            block.mScale = lists.get<float>(name + "scale", block.count());
            block.mIndex = lists.places<std::uint32_t>(name + "index", n, block.count() * block.mArity);
            if (block.mKind == Kind::Bend)
                block.mWeights = lists.get<float>(name + "weights", block.count() * 4);
            if (lists.has(name + "chains"))
            {
                block.mChains = lists.get<std::uint32_t>(name + "chains");
                checkStarts(block.mChains, block.count(), name + "chains");
                if (block.mArity != 2
                    || std::adjacent_find(block.mChains.begin(), block.mChains.end()) != block.mChains.end())
                    throw std::runtime_error(name + "chains does not hold together");
            }
            out.mBlocks.push_back(std::move(block));
        }
        if (out.mBlocks.empty())
            throw std::runtime_error("no constraints");

        const std::vector<std::uint8_t> names = lists.get<std::uint8_t>("skin.bones");
        std::istringstream lines(std::string(names.begin(), names.end()));
        for (std::string line; std::getline(lines, line);)
            out.mBodyBones.push_back(line);
        const std::size_t body = out.mBodyBones.size();
        out.mOffsets = lists.get<float>("skin.offsets", body * 16);
        out.mJoints = lists.places<std::uint8_t>("skin.joints", body, n * 4);
        out.mWeights = lists.get<float>("skin.weights", n * 4);

        const std::vector<std::uint32_t> weave = lists.get<std::uint32_t>("weave.size", 5);
        out.mColumns = weave[1];
        out.mRows = weave[2];
        out.mWide = weave[3];
        out.mDeep = weave[4];
        const std::uint64_t seen = std::uint64_t{ out.mWide } * out.mDeep;
        if (weave[0] != 0 || std::uint64_t{ out.mColumns } * out.mRows != n || out.mColumns < 2 || out.mRows < 2
            || out.mWide < 2 || out.mDeep < 2 || seen > sMostVertices)
            throw std::runtime_error("weave.size does not hold together");
        const std::size_t v = static_cast<std::size_t>(seen);
        out.mAcross = lists.get<float>("weave.across", out.mWide);
        out.mDown = lists.get<float>("weave.down", v);
        out.mColumnOf = lists.places<std::uint32_t>("weave.columnOf", out.mColumns, std::size_t{ out.mWide } * 4);
        out.mColumnShare = lists.get<float>("weave.columnShare", std::size_t{ out.mWide } * 4);
        out.mRowOf = lists.places<std::uint32_t>("weave.rowOf", out.mRows, v * 4);
        out.mRowShare = lists.get<float>("weave.rowShare", v * 4);
        out.mOpen = lists.get<float>("weave.open", n * 2);
        out.mFold = lists.get<float>("weave.fold", v * 3);
        out.mLoose = lists.get<float>("weave.loose", v);

        const std::vector<std::uint32_t> hang = lists.get<std::uint32_t>("hang.size", 2);
        out.mBonesAcross = hang[0];
        out.mBonesDown = hang[1];
        if (hang[0] < 2 || hang[1] < 2 || hang[0] > 64 || hang[1] > 64 || body + out.bones() > 255)
            throw std::runtime_error("hang.size does not hold together");
        out.mBoneNear = lists.places<std::uint32_t>("hang.near", v);
        out.mBoneStart = lists.get<std::uint32_t>("hang.start", out.bones() + 1);
        checkStarts(out.mBoneStart, out.mBoneNear.size(), "hang.start");
        if (std::adjacent_find(out.mBoneStart.begin(), out.mBoneStart.end()) != out.mBoneStart.end())
            throw std::runtime_error("a bone without cloth");
        out.mBoneCut = lists.get<float>("hang.cut", out.bones() * 12);
        out.mSeenRest = lists.get<float>("hang.rest", v * 3);
        out.mHang = lists.places<std::uint8_t>("hang.joints", body + out.bones(), v * 8);
        out.mHangWeights = lists.get<float>("hang.weights", v * 8);
        for (std::size_t k = 0; k < out.mHang.size(); ++k)
            if (k % 8 >= 4 && out.mHangWeights[k] != 0 && out.mHang[k] < body)
                throw std::runtime_error("hang.joints does not hold together");
        return out;
    }

    std::string findCut(std::string_view text, std::string_view cuirass)
    {
        std::istringstream lines{ std::string(text) };
        for (std::string line; std::getline(lines, line);)
        {
            std::istringstream words(line);
            std::string key, model;
            if (!(words >> key >> model) || key.starts_with('#'))
                continue;
            if (cuirass.empty() ? key == "-" : key == "*" || (key != "-" && cuirass.find(key) != std::string_view::npos))
                return model;
        }
        return {};
    }
}
