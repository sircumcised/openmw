#include "hairsolver.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <mutex>
#include <stdexcept>

namespace SceneUtil::Hair
{
    namespace
    {
        constexpr double sPi = 3.141592653589793;
        constexpr double sGravity = 9.81;

        // The lengths of a lock are solved together. The first round leaves an error that grows with the square of the
        // bend made in the sub-step; the next ones take it away.
        constexpr int sRounds = 3;
        constexpr std::size_t sLongest = 64; // joints a lock can have
        constexpr int sLast = 30; // corrections of a joint in the last sweep
        // Of these, the ones that also look at plates and cloth: a joint wedged between them and a body must still end
        // outside the body.
        constexpr int sDraped = 6;
        // Steps in which the hair sinks onto what is worn, and in which its place is then read.
        constexpr int sSink = 90;
        constexpr int sLook = 30;

        // Further than this in one step the head was put somewhere else: metres, and radians.
        constexpr double sJump = 0.4;
        constexpr double sSpin = sPi / 4;

        constexpr double sReach = 0.04; // room for what a joint may gain within a step over its own way, metres
        constexpr int sPushes = 12; // a push out of one body can lead into another where they meet
        constexpr double sClose = 1e-4; // metres inside a body that are not worth a push

        // Of a plate, and of a cloth, whose points lie further apart. Metres.
        constexpr double sGap[2] = { 0.004, 0.01 }; // kept from the surface besides the hair's own thickness
        constexpr double sBeside[2] = { 0.034, 0.05 }; // how far sideways a point counts
        // From this far sideways a patch falls away, so many metres each: a rim is a slope and not a step.
        constexpr double sFlat[2] = { 0.016, 0.035 };
        constexpr double sFall = 1.6;
        constexpr double sBehind[2] = { 0.025, 0.09 }; // how far behind it a joint still belongs outside
        constexpr double sSlow = 0.002; // a sub-step that a joint found behind the surface comes out
        constexpr double sNear = 0.13; // how far a surface can be to be met in this step
        // A joint changes to another point when that is closer by this share of the square.
        constexpr double sKeep = 0.7;

        // Directions around the piece that `seek` looks in: rings, and places on a ring.
        constexpr int sRings = 16;
        constexpr int sPlaces = 12;
        constexpr int sCloseRings = 2; // looked at for a way off a plate: further, and the piece would flip over
        constexpr int sHalves = 6; // times the way back is cut in half

        double along(const Curve& curve, double t)
        {
            return curve.mRoot + (curve.mTip - curve.mRoot) * std::pow(t, curve.mPower);
        }

        std::uint32_t allOf(int bodies)
        {
            return bodies <= 0 ? 0u : 0xffffffffu >> (32 - bodies);
        }

        /// The part of the head's way that the hair must not feel.
        struct HeadFrame
        {
            bool mHides = false;
            bool mJumped = false; // the head was moved, not animated
            double mTurn[4] = { 0, 0, 0, 1 };
            double mPivot[3] = {};
            double mWay[3] = {};

            HeadFrame(const Pose& before, const Pose& now, double linear, double angular)
            {
                double far = 0;
                for (int d = 0; d < 3; ++d)
                {
                    mPivot[d] = before[d];
                    mWay[d] = now[d] - before[d];
                    far += mWay[d] * mWay[d];
                }
                const double a = before[3], b = before[4], c = before[5], w = before[6];
                const double p = now[3], q = now[4], r = now[5], s = now[6];
                // From one to the other: now * before^-1, the short way round.
                double x = -s * a + p * w - q * c + r * b;
                double y = -s * b + q * w - r * a + p * c;
                double z = -s * c + r * w - p * b + q * a;
                double u = s * w + p * a + q * b + r * c;
                if (u < 0)
                {
                    x = -x;
                    y = -y;
                    z = -z;
                    u = -u;
                }
                const double side = std::sqrt(x * x + y * y + z * z);
                const double half = std::atan2(side, u);
                mJumped = far > sJump * sJump || 2 * half > sSpin;
                const double straight = mJumped ? 1 : 1 - linear;
                const double around = mJumped ? 1 : 1 - angular;
                mHides = straight != 0 || around != 0;
                for (double& way : mWay)
                    way *= straight;
                const double one = side > 1e-9 ? std::sin(half * around) / side : 0;
                mTurn[0] = x * one;
                mTurn[1] = y * one;
                mTurn[2] = z * one;
                mTurn[3] = side > 1e-9 ? std::cos(half * around) : 1;
            }

            void rotate(double& vx, double& vy, double& vz) const
            {
                const double x = mTurn[0], y = mTurn[1], z = mTurn[2], w = mTurn[3], a = vx, b = vy, c = vz;
                const double s = 2 * (y * c - z * b), t = 2 * (z * a - x * c), u = 2 * (x * b - y * a);
                vx = a + w * s + y * u - z * t;
                vy = b + w * t + z * s - x * u;
                vz = c + w * u + x * t - y * s;
            }

            /// Points x y z, `stride` numbers from one to the next. Rounded after each move, as the arrays there are.
            void move(Floats& p, std::size_t stride, std::size_t end) const
            {
                for (std::size_t k = 0; k < end; k += stride)
                {
                    for (int d = 0; d < 3; ++d)
                        p.add(k + d, -mPivot[d]);
                    double v[3] = { p[k], p[k + 1], p[k + 2] };
                    rotate(v[0], v[1], v[2]);
                    for (int d = 0; d < 3; ++d)
                        p.set(k + d, v[d]);
                    for (int d = 0; d < 3; ++d)
                        p.set(k + d, p[k + d] + mPivot[d] + mWay[d]);
                }
            }

            void rotate(Floats& v) const
            {
                for (std::size_t k = 0; k < v.size(); k += 3)
                {
                    double a[3] = { v[k], v[k + 1], v[k + 2] };
                    rotate(a[0], a[1], a[2]);
                    for (int d = 0; d < 3; ++d)
                        v.set(k + d, a[d]);
                }
            }

            void head(Pose& h) const
            {
                double v[3] = { h[0] - mPivot[0], h[1] - mPivot[1], h[2] - mPivot[2] };
                rotate(v[0], v[1], v[2]);
                for (int d = 0; d < 3; ++d)
                    h[d] = v[d] + mPivot[d] + mWay[d];
                const double a = h[3], b = h[4], c = h[5], d = h[6];
                const double x = mTurn[0], y = mTurn[1], z = mTurn[2], w = mTurn[3];
                h[3] = w * a + x * d + y * c - z * b;
                h[4] = w * b - x * c + y * d + z * a;
                h[5] = w * c + x * b - y * a + z * d;
                h[6] = w * d - x * a - y * b - z * c;
            }
        };

        // ---- wind

        constexpr int sSide = 32;
        constexpr int sWaves = 40;
        constexpr int sFastestWave = 5;
        constexpr double sWander = 0.45; // furthest the wind turns to either side while it blows, radians
        constexpr double sApart = 1.1; // how far apart in the wind two locks can stand, metres
        constexpr double sDrift = 0.35; // m/s at which a lock's place in the wind drifts

        class Random
        {
        public:
            explicit Random(std::uint32_t seed)
                : mState(seed)
            {
            }
            double operator()()
            {
                mState += 0x6d2b79f5u;
                std::uint32_t t = (mState ^ (mState >> 15)) * (1u | mState);
                t = (t + (t ^ (t >> 7)) * (61u | t)) ^ t;
                return (t ^ (t >> 14)) / 4294967296.0;
            }

        private:
            std::uint32_t mState;
        };

        /// A cube of curl noise that repeats on every side: waves whose push is across their own direction, so air is
        /// neither made nor lost. Average speed 1.
        std::vector<float> makeEddies(std::uint32_t seed)
        {
            Random next(seed);
            Floats cube(sSide * sSide * sSide * 3);
            for (int wave = 0; wave < sWaves; ++wave)
            {
                double k[3];
                do
                {
                    for (double& x : k)
                        x = std::floor((next() * 2 - 1) * sFastestWave + 0.5);
                } while (k[0] == 0 && k[1] == 0 && k[2] == 0);
                const double l = std::sqrt(k[0] * k[0] + k[1] * k[1] + k[2] * k[2]);
                double r[3];
                for (double& x : r)
                    x = next() * 2 - 1;
                const double fade = std::pow(l, 1 + 5.0 / 6 + 1);
                const double push[3] = { (k[1] * r[2] - k[2] * r[1]) / fade, (k[2] * r[0] - k[0] * r[2]) / fade,
                    (k[0] * r[1] - k[1] * r[0]) / fade };
                const double phase = next() * 2 * sPi;
                std::size_t i = 0;
                for (int z = 0; z < sSide; ++z)
                    for (int y = 0; y < sSide; ++y)
                        for (int x = 0; x < sSide; ++x, i += 3)
                        {
                            const double s = std::cos((2 * sPi * (k[0] * x + k[1] * y + k[2] * z)) / sSide + phase);
                            for (int d = 0; d < 3; ++d)
                                cube.add(i + d, push[d] * s);
                        }
            }
            double sum = 0;
            for (std::size_t i = 0; i < cube.size(); ++i)
                sum += cube[i] * cube[i];
            const double scale = 1 / std::sqrt(sum / (sSide * sSide * sSide));
            for (std::size_t i = 0; i < cube.size(); ++i)
                cube.set(i, cube[i] * scale);
            return cube.data();
        }

        const std::vector<float>& eddies(std::uint32_t seed)
        {
            static std::mutex mutex;
            static std::map<std::uint32_t, std::vector<float>> volumes;
            const std::lock_guard lock(mutex);
            auto it = volumes.find(seed);
            if (it == volumes.end())
                it = volumes.emplace(seed, makeEddies(seed)).first;
            return it->second;
        }

        void look(const std::vector<float>& cube, const double (&at)[3], double (&out)[3])
        {
            const double fx = std::floor(at[0]), fy = std::floor(at[1]), fz = std::floor(at[2]);
            const double u = at[0] - fx, v = at[1] - fy, w = at[2] - fz;
            const auto cell = [](double x, int more) {
                return static_cast<std::size_t>((static_cast<std::int64_t>(x) + more) & (sSide - 1));
            };
            const std::size_t x0 = cell(fx, 0), x1 = cell(fx, 1);
            const std::size_t y0 = cell(fy, 0) * sSide, y1 = cell(fy, 1) * sSide;
            const std::size_t z0 = cell(fz, 0) * sSide * sSide, z1 = cell(fz, 1) * sSide * sSide;
            const auto value = [&](std::size_t place, int k) { return static_cast<double>(cube[place * 3 + k]); };
            for (int k = 0; k < 3; ++k)
            {
                const double low = (value(x0 + y0 + z0, k) * (1 - u) + value(x1 + y0 + z0, k) * u) * (1 - v)
                    + (value(x0 + y1 + z0, k) * (1 - u) + value(x1 + y1 + z0, k) * u) * v;
                const double high = (value(x0 + y0 + z1, k) * (1 - u) + value(x1 + y0 + z1, k) * u) * (1 - v)
                    + (value(x0 + y1 + z1, k) * (1 - u) + value(x1 + y1 + z1, k) * u) * v;
                out[k] = low * (1 - w) + high * w;
            }
        }
    }

    const std::vector<float>& windEddies(std::uint32_t seed)
    {
        return eddies(seed);
    }

    void windLook(const std::vector<float>& cube, const double (&at)[3], double (&out)[3])
    {
        look(cube, at, out);
    }

    Pose poseOf(const double* m)
    {
        const double size = 1 / std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
        const double a = m[0] * size, b = m[1] * size, c = m[2] * size;
        const double d = m[4] * size, e = m[5] * size, f = m[6] * size;
        const double g = m[8] * size, h = m[9] * size, i = m[10] * size;
        double x, y, z, w;
        if (a + e + i > 0)
        {
            w = 1 + a + e + i;
            x = f - h;
            y = g - c;
            z = b - d;
        }
        else if (a > e && a > i)
        {
            x = 1 + a - e - i;
            y = d + b;
            z = g + c;
            w = f - h;
        }
        else if (e > i)
        {
            y = 1 + e - a - i;
            x = d + b;
            z = h + f;
            w = g - c;
        }
        else
        {
            z = 1 + i - a - e;
            x = g + c;
            y = h + f;
            w = b - d;
        }
        const double n = 1 / std::sqrt(x * x + y * y + z * z + w * w);
        return { m[12], m[13], m[14], x * n, y * n, z * n, w * n };
    }

    Pose between(const Pose& a, const Pose& b, double u)
    {
        Pose out;
        const double same = a[3] * b[3] + a[4] * b[4] + a[5] * b[5] + a[6] * b[6] < 0 ? -1 : 1;
        for (std::size_t d = 0; d < 3; ++d)
            out[d] = a[d] + (b[d] - a[d]) * u;
        double size = 0;
        for (std::size_t d = 3; d < 7; ++d)
        {
            out[d] = a[d] + (same * b[d] - a[d]) * u;
            size += out[d] * out[d];
        }
        size = std::sqrt(size);
        for (std::size_t d = 3; d < 7; ++d)
            out[d] /= size;
        return out;
    }

    void Bodies::resize(int count)
    {
        mCount = count;
        mNow = Floats(static_cast<std::size_t>(count) * sStride);
        mBefore = mNow;
    }

    void Surface::resize(int count, int plates)
    {
        mCount = count;
        mPlates = plates;
        mNow = Floats(static_cast<std::size_t>(count) * 3);
        mBefore = mNow;
        mNormal = mNow;
    }

    Locks Locks::create(const Document& document)
    {
        Locks data;
        const double units = document.mUnitsPerMeter;
        data.mFirst.push_back(0);
        for (const Chain& chain : document.mChains)
        {
            const std::string name = chain.mBones.empty() ? "a lock without bones" : chain.mBones.front();
            if (chain.mJoints.size() != chain.mBones.size() || chain.mJoints.empty())
                throw std::runtime_error(name + ": the numbers of bones and joints differ");
            if (!chain.mTip && chain.mJoints.size() < 2)
                throw std::runtime_error(name + ": one joint and no tip");
            if (chain.mJoints.size() + 1 > sLongest)
                throw std::runtime_error(name + ": too many joints");
            if (chain.mOnHead < 0 || static_cast<std::size_t>(chain.mOnHead) >= chain.mJoints.size())
                throw std::runtime_error(name + ": onHead leaves nothing that hangs");
            data.mFirst.push_back(data.mFirst.back() + static_cast<std::uint32_t>(chain.mJoints.size()) + 1);
        }
        const std::size_t count = data.mFirst.back();
        const std::size_t locks = document.mChains.size();
        data.mCount = count;
        data.mHang.assign(data.mFirst.begin(), data.mFirst.begin() + static_cast<std::ptrdiff_t>(locks));
        for (Floats* field : { &data.mPos, &data.mVel, &data.mRest, &data.mLift })
            *field = Floats(count * 3);
        for (Floats* field : { &data.mInvMass, &data.mLength, &data.mStiffness, &data.mRadius })
            *field = Floats(count);
        data.mCone = Floats(count, static_cast<float>(sPi));
        data.mNear.assign(count, 0);
        data.mBeside.assign(count, -1);
        data.mFriction = Floats(locks * 2);
        data.mFeel = Floats(locks * 3);

        for (std::size_t k = 0; k < locks; ++k)
        {
            const Chain& chain = document.mChains[k];
            const auto found = document.mDynamics.find(chain.mGroup);
            if (found == document.mDynamics.end())
                throw std::runtime_error(chain.mBones[0] + ": no dynamics for '" + chain.mGroup + "'");
            const Dynamics& feel = found->second;
            data.mFeel.set(k * 3, feel.mDamping);
            data.mFeel.set(k * 3 + 1, feel.mGravity);
            data.mFeel.set(k * 3 + 2, feel.mWind);
            data.mFriction.set(k * 2, feel.mStaticFriction);
            data.mFriction.set(k * 2 + 1, feel.mKineticFriction);
            const std::size_t first = data.mFirst[k];
            data.mRadius.set(first, feel.mRadius.mRoot / units);

            std::vector<Vec3> all = chain.mJoints;
            if (chain.mTip)
                all.push_back(*chain.mTip);
            else
            {
                const Vec3 last = all.back(), before = all[all.size() - 2];
                all.push_back({ 2 * last[0] - before[0], 2 * last[1] - before[1], 2 * last[2] - before[2] });
            }
            const int onHead = chain.mOnHead;
            for (std::size_t j = 0; j < all.size(); ++j)
            {
                const std::size_t i = first + j;
                Vec3 step;
                for (std::size_t d = 0; d < 3; ++d)
                {
                    step[d] = (all[j][d] - (j ? all[j - 1][d] : 0)) / units;
                    data.mRest.set(i * 3 + d, step[d]);
                    data.mPos.set(i * 3 + d, all[j][d] / units);
                }
                if (j == 0)
                    continue;
                const int at = static_cast<int>(j);
                const double t = std::max(0, at - onHead) / static_cast<double>(static_cast<int>(all.size()) - 1 - onHead);
                data.mLength.set(i, std::sqrt(step[0] * step[0] + step[1] * step[1] + step[2] * step[2]));
                if (!(data.mLength[i] >= 1e-4))
                    throw std::runtime_error(chain.mBones[j - 1] + ": no length");
                data.mRadius.set(i, along(feel.mRadius, t) / units);
                if (at <= onHead)
                {
                    data.mHang[k] = static_cast<std::uint32_t>(i);
                    continue;
                }
                data.mInvMass.set(i, 1 / along(feel.mMass, t));
                data.mStiffness.set(i, along(feel.mStiffness, t));
                data.mCone.set(i, std::min(180.0, along(feel.mCone, t)) * (sPi / 180));
            }
            const Vec3& up = document.mUp;
            const double size = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
            Vec3 fall;
            for (std::size_t d = 0; d < 3; ++d)
                fall[d] = (-up[d] * sGravity * feel.mGravity) / size;
            data.mFall.push_back(fall);
        }
        data.mShape = data.mRest;
        data.mAim = Floats(count * 3);
        data.balance();
        data.mPrevPos = data.mPos;
        data.mStepPos = data.mPos;
        return data;
    }

    void Locks::balance()
    {
        // From the tip up: the shape must hold what hangs from each piece, less what the piece carries along itself.
        for (std::size_t lock = 0; lock < locks(); ++lock)
        {
            const Vec3& fall = mFall[lock];
            double mass = 0;
            for (std::size_t i = mFirst[lock + 1] - 1; i > mHang[lock]; --i)
            {
                const double piece[3] = { mShape[i * 3], mShape[i * 3 + 1], mShape[i * 3 + 2] };
                mass += 1 / mInvMass[i];
                const double down = (piece[0] * fall[0] + piece[1] * fall[1] + piece[2] * fall[2]) / (mLength[i] * mLength[i]);
                const double give = mStiffness[i] > 0 ? (mass * mInvMass[i]) / (mStiffness[i] * mStiffness[i]) : 0;
                for (std::size_t d = 0; d < 3; ++d)
                    mAim.set(i * 3 + d, piece[d] - give * (fall[d] - down * piece[d]));
            }
        }
    }

    Wind::Wind(const Locks& locks)
        : mAt(locks.mCount * 3)
        , mLock(locks.locks() * 3)
    {
        for (std::size_t k = 0; k < mLock.size(); ++k)
        {
            const double x = std::sin((static_cast<double>(k) + 1) * 78.233) * 43758.5453;
            mLock.set(k, 2 * (x - std::floor(x)) - 1);
        }
    }

    void Wind::sample(const Locks& locks, double time)
    {
        const WindSettings& wind = mSettings;
        const double seed = wind.mSeed;
        const std::vector<float>& cube = eddies(wind.mSeed);
        const double t = (2 * sPi * time) / wind.mGustPeriod;
        // Three waves that never line up again: calm between gusts, and now and then a strong one.
        const double swell = 0.5 + 0.5 * std::sin(t + seed) * std::sin(0.37 * t + 1.7 * seed) + 0.25 * std::sin(2.3 * t + 0.6 * seed);
        const double blow = wind.mSpeed * (1 + wind.mGust * (swell * 2 - 1));
        const double heading = (wind.mHeading * sPi) / 180;
        const double turn = heading + sWander * std::sin(0.31 * t + 2.1 * seed) * wind.mGust;
        const double wx = blow * std::sin(turn), wz = blow * std::cos(turn);
        const double rough = wind.mSpeed * wind.mTurbulence;
        const double cells = sSide / (wind.mEddy * 2);
        // Eddies travel with the wind; a finer layer travels faster, so the pattern keeps changing.
        const double dx = wind.mSpeed * std::sin(heading) * time, dz = wind.mSpeed * std::cos(heading) * time;
        // The noise repeats, so a place far away is as good as a near one.
        const double far = sApart + sDrift * time;
        for (std::size_t c = 0; c < locks.locks(); ++c)
            for (std::size_t i = locks.mFirst[c]; i < locks.mFirst[c + 1]; ++i)
            {
                double p[3];
                for (std::size_t d = 0; d < 3; ++d)
                    p[d] = static_cast<float>(locks.mPos[i * 3 + d] + far * mLock[c * 3 + d]);
                double eddy[3] = {};
                if (rough > 0)
                {
                    double fine[3];
                    look(cube, { (p[0] - dx) * cells, p[1] * cells, (p[2] - dz) * cells }, eddy);
                    look(cube,
                        { (p[0] - 1.4 * dx) * cells * 2.3 + 11, (p[1] + 0.3 * time) * cells * 2.3 + 5,
                            (p[2] - 1.4 * dz) * cells * 2.3 + 17 },
                        fine);
                    for (int d = 0; d < 3; ++d)
                        eddy[d] += 0.5 * fine[d];
                }
                mAt.set(i * 3, wx + rough * eddy[0]);
                mAt.set(i * 3 + 1, rough * eddy[1]);
                mAt.set(i * 3 + 2, wz + rough * eddy[2]);
            }
    }

    HairSolver::HairSolver(const Document& document)
        : mLocks(Locks::create(document))
        , mLinear(document.mInertiaLinear)
        , mAngular(document.mInertiaAngular)
    {
    }

    HairSolver::Point HairSolver::turned(const Quat4& q, const Point& v)
    {
        const double s = 2 * (q.y * v.z - q.z * v.y), t = 2 * (q.z * v.x - q.x * v.z), u = 2 * (q.x * v.y - q.y * v.x);
        return { v.x + q.w * s + q.y * u - q.z * t, v.y + q.w * t + q.z * s - q.x * u, v.z + q.w * u + q.x * t - q.y * s };
    }

    /// Turns `turn` the shortest way from one direction to the other, so a lock never twists around itself.
    void HairSolver::bend(Quat4& turn, const Point& from, const Point& to)
    {
        const double a = from.x, b = from.y, c = from.z, d = to.x, e = to.y, f = to.z;
        double x = b * f - c * e, y = c * d - a * f, z = a * e - b * d;
        const double both = std::sqrt((a * a + b * b + c * c) * (d * d + e * e + f * f));
        double w = both + a * d + b * e + c * f;
        if (both < 1e-12)
            return;
        if (w < 1e-6 * both)
        {
            // Folded right back: any axis across will do.
            if (std::abs(a) < std::abs(b))
            {
                x = 0;
                y = -c;
                z = b;
            }
            else
            {
                x = c;
                y = 0;
                z = -a;
            }
            w = 0;
        }
        const double n = 1 / std::sqrt(x * x + y * y + z * z + w * w);
        x *= n;
        y *= n;
        z *= n;
        w *= n;
        const double p = turn.x, q = turn.y, r = turn.z, s = turn.w;
        turn = { w * p + x * s + y * r - z * q, w * q - x * r + y * s + z * p, w * r + x * q - y * p + z * s,
            w * s - x * p - y * q - z * r };
    }

    /// Whether piece `i` leans further from `v` than its cone allows. Then `v` becomes the nearest direction on the
    /// cone, as long as the piece is now.
    bool HairSolver::lean(std::size_t i, const Locks& locks, Point& v)
    {
        const std::size_t k = i * 3;
        const Floats& pos = locks.mPos;
        const double x = pos[k] - pos[k - 3], y = pos[k + 1] - pos[k - 2], z = pos[k + 2] - pos[k - 1];
        const double size = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z), length = std::sqrt(x * x + y * y + z * z);
        const double a = v.x / size, b = v.y / size, c = v.z / size, straight = x * a + y * b + z * c;
        const double most = std::cos(locks.mCone[i]);
        if (straight >= length * most)
            return false;
        const double ox = x - straight * a, oy = y - straight * b, oz = z - straight * c;
        const double side = std::sqrt(ox * ox + oy * oy + oz * oz);
        if (side < 1e-9)
            return false;
        const double p = length * most, q = (length * std::sqrt(1 - most * most)) / side;
        v = { p * a + q * ox, p * b + q * oy, p * c + q * oz };
        return true;
    }

    void HairSolver::reset(const Pose& head)
    {
        mBefore = mNow = mHead = mSeen = head;
        for (std::size_t c = 0; c < mLocks.locks(); ++c)
            for (std::size_t i = mLocks.mFirst[c]; i < mLocks.mFirst[c + 1]; ++i)
                place(i, i == mLocks.mFirst[c]);
        mLocks.mVel.fill(0);
        std::fill(mLocks.mBeside.begin(), mLocks.mBeside.end(), -1);
        mRise = 0;
        mWeight = 1;
        mClock = 0;
        mLocks.mPrevPos = mLocks.mPos;
        mLocks.mStepPos = mLocks.mPos;
    }

    void HairSolver::place(std::size_t i, bool root)
    {
        const Point v = turned(headTurn(), vec(mLocks.mShape, i));
        const Point from = root ? Point{ mHead[0], mHead[1], mHead[2] } : vec(mLocks.mPos, i - 1);
        mLocks.mPos.set(i * 3, from.x + v.x);
        mLocks.mPos.set(i * 3 + 1, from.y + v.y);
        mLocks.mPos.set(i * 3 + 2, from.z + v.z);
    }

    void HairSolver::fit(const Pose& head, double seconds, Bodies& bodies, Surface* surface)
    {
        const std::shared_ptr<Wind> wind = std::move(mWind);
        mWind = nullptr;
        mLocks.mShape = mLocks.mRest;
        mLocks.balance();
        reset(head);
        std::vector<double> mean(mLocks.mPos.size(), 0.0);
        for (int s = 0; s < sSink + sLook; ++s)
        {
            mLocks.mVel.fill(0);
            step(head, seconds, bodies, surface);
            if (s >= sSink)
                for (std::size_t k = 0; k < mean.size(); ++k)
                    mean[k] += mLocks.mPos[k];
        }
        mWind = wind;
        const Quat4 away{ -mNow[3], -mNow[4], -mNow[5], mNow[6] };
        for (std::size_t c = 0; c < mLocks.locks(); ++c)
            for (std::size_t i = mLocks.mHang[c] + 1; i < mLocks.mFirst[c + 1]; ++i)
            {
                const std::size_t k = i * 3;
                Point way{ mean[k] - mean[k - 3], mean[k + 1] - mean[k - 2], mean[k + 2] - mean[k - 1] };
                const double size = std::sqrt(way.x * way.x + way.y * way.y + way.z * way.z);
                const double one = size > 0 ? mLocks.mLength[i] / size : 0;
                way = turned(away, { way.x * one, way.y * one, way.z * one });
                mLocks.mShape.set(k, way.x);
                mLocks.mShape.set(k + 1, way.y);
                mLocks.mShape.set(k + 2, way.z);
            }
        mLocks.balance();
    }

    void HairSolver::setShape(const Floats& shape)
    {
        if (shape.size() != mLocks.mShape.size())
            return;
        mLocks.mShape = shape;
        mLocks.balance();
        // Numbers of points of what was worn before.
        std::fill(mLocks.mBeside.begin(), mLocks.mBeside.end(), -1);
    }

    void HairSolver::step(const Pose& head, double seconds, Bodies& bodies, Surface* surface)
    {
        const int n = mSubSteps;
        const double h = seconds / n;
        if (surface != nullptr && surface->mCount == 0)
            surface = nullptr;
        mBefore = mSeen = mNow;
        mNow = head;
        mLocks.mStepPos = mLocks.mPos;
        const double rise = (mNow[1] - mBefore[1]) / seconds;
        // A landing is a knock, not more weight to carry: never above 1.
        mWeight = std::min(1.0, std::max(0.0, 1 + (mLinear * (rise - mRise)) / seconds / sGravity));
        mRise = rise;
        hide(bodies, surface);
        if (mWind)
            mWind->sample(mLocks, mClock);
        mClock += seconds;
        findNear(bodies, seconds);
        findSurface(surface);
        const bool met = bodies.mCount > 0 || surface != nullptr;
        for (int s = 1; s <= n; ++s)
        {
            mHead = between(mBefore, mNow, static_cast<double>(s) / n);
            lay(bodies, s, n);
            drape(surface, s, n);
            for (std::size_t c = 0; c < mLocks.locks(); ++c)
            {
                predict(c, h, seconds);
                shape(c, h);
                for (int r = 0; r < sRounds; ++r)
                {
                    lengths(c);
                    if (met)
                        touch(c);
                }
            }
            for (std::size_t k = 0; k < mLocks.mVel.size(); ++k)
                mLocks.mVel.set(k, (mLocks.mPos[k] - mLocks.mPrevPos[k]) / h);
            // After the velocities: it moves each joint without its neighbours above, which would make movement out of
            // nothing.
            for (std::size_t c = 0; c < mLocks.locks(); ++c)
                finish(c, bodies.mCount);
        }
        mSkin = nullptr;
    }

    /// Takes hair, bodies and head along by the part of the way that the hair must not feel. After a jump, by all of it
    /// and at rest.
    void HairSolver::hide(Bodies& bodies, Surface* surface)
    {
        const HeadFrame frame(mBefore, mNow, mLinear, mAngular);
        if (!frame.mHides)
            return;
        frame.move(mLocks.mPos, 3, mLocks.mPos.size());
        frame.head(mBefore);
        if (frame.mJumped)
        {
            mLocks.mVel.fill(0);
            mLocks.mStepPos = mLocks.mPos;
            mSeen = mBefore;
            mWeight = 1;
            bodies.mBefore = bodies.mNow;
            if (surface)
                surface->mBefore = surface->mNow;
            return;
        }
        frame.rotate(mLocks.mVel);
        frame.move(bodies.mBefore, 4, static_cast<std::size_t>(bodies.mCount) * Bodies::sStride);
        if (surface)
            frame.move(surface->mBefore, 3, surface->mBefore.size());
    }

    void HairSolver::shift(const Vec3& way, Bodies& bodies, Surface* surface)
    {
        const auto move = [&](Floats& p, std::size_t stride) {
            for (std::size_t k = 0; k + 2 < p.size(); k += stride)
                for (std::size_t d = 0; d < 3; ++d)
                    p.add(k + d, way[d]);
        };
        move(mLocks.mPos, 3);
        move(mLocks.mPrevPos, 3);
        move(mLocks.mStepPos, 3);
        move(bodies.mNow, 4);
        move(bodies.mBefore, 4);
        if (surface)
        {
            move(surface->mNow, 3);
            move(surface->mBefore, 3);
        }
        for (Pose* pose : { &mBefore, &mNow, &mHead, &mSeen })
            for (std::size_t d = 0; d < 3; ++d)
                (*pose)[d] += way[d];
    }

    void HairSolver::predict(std::size_t c, double h, double seconds)
    {
        const std::size_t first = mLocks.mFirst[c], end = mLocks.mFirst[c + 1], hang = mLocks.mHang[c];
        for (std::size_t k = first * 3; k < end * 3; ++k)
            mLocks.mPrevPos.set(k, mLocks.mPos[k]);
        for (std::size_t i = first; i <= hang; ++i)
            place(i, i == first);
        const double keep = std::exp(-mLocks.mFeel[c * 3] * h), air = 1 - std::exp(-mLocks.mFeel[c * 3 + 2] * h);
        const double fall = sGravity * mLocks.mFeel[c * 3 + 1] * h;
        const Floats* wind = mWind ? &mWind->at() : nullptr;
        for (std::size_t k = hang * 3 + 3; k < end * 3; k += 3)
            for (std::size_t d = 0; d < 3; ++d)
            {
                // Rubbing between hairs slows a lock against the head that carries it, not against the room.
                const double own = (mNow[d] - mBefore[d]) / seconds;
                double v = own + (mLocks.mVel[k + d] - own) * keep;
                v += ((wind ? (*wind)[k + d] : 0) - v) * air;
                if (d == 1)
                    v -= fall;
                mLocks.mPos.add(k + d, v * h);
            }
    }

    /// Each piece is drawn to the way it was modelled on the head, whatever the pieces above it do: hair bent by a
    /// shoulder falls again below it. The pull is on both ends of a piece, so it makes no movement of its own. Then no
    /// piece may bend from the one above by more than its cone.
    void HairSolver::shape(std::size_t c, double h)
    {
        const std::size_t root = mLocks.mHang[c], end = mLocks.mFirst[c + 1];
        Quat4 q = headTurn();
        for (std::size_t i = root + 1; i < end; ++i)
        {
            const double stiff = mLocks.mStiffness[i] * h, pull = stiff * stiff;
            if (pull == 0)
                continue;
            const Point s = vec(mLocks.mShape, i), a = vec(mLocks.mAim, i);
            draw(i, turned(q, { s.x + mWeight * (a.x - s.x), s.y + mWeight * (a.y - s.y), s.z + mWeight * (a.z - s.z) }), 1 / pull);
        }
        for (std::size_t i = root + 1; i < end; ++i)
        {
            const Point rest = turned(q, vec(mLocks.mRest, i));
            Point v = rest;
            if (mLocks.mCone[i] < sPi && lean(i, mLocks, v))
                draw(i, v, 0);
            const Point a = vec(mLocks.mPos, i), b = vec(mLocks.mPos, i - 1);
            bend(q, rest, { a.x - b.x, a.y - b.y, a.z - b.z });
        }
    }

    /// Last sweep, root to tip: each joint in its cone, at its length from the one before and outside the bodies. Bodies
    /// come last: where a cone leads into one, the body wins.
    void HairSolver::finish(std::size_t c, int bodies)
    {
        Quat4 q = headTurn();
        for (std::size_t i = mLocks.mHang[c] + 1; i < mLocks.mFirst[c + 1]; ++i)
        {
            const double cone = mLocks.mCone[i];
            const Point rest = turned(q, vec(mLocks.mRest, i));
            take(i);
            for (int turns = 0; turns < sLast; ++turns)
            {
                if (cone < sPi)
                {
                    Point v = rest;
                    put(i);
                    if (lean(i, mLocks, v))
                    {
                        const Point b = vec(mLocks.mPos, i - 1);
                        mLocks.mPos.set(i * 3, b.x + v.x);
                        mLocks.mPos.set(i * 3 + 1, b.y + v.y);
                        mLocks.mPos.set(i * 3 + 2, b.z + v.z);
                        take(i);
                    }
                }
                if (!atLength(i))
                    break;
                reachAll(i, bodies);
                if (!free(i, turns < sDraped))
                    break;
                const bool wedged = turns == sDraped - 1 && mLocks.mBeside[i] >= 0;
                if (turns < sLast - 1 && !wedged)
                    continue;
                if (seek(i, bodies, rest, cone, wedged))
                    break;
            }
            put(i);
            const Point a = vec(mLocks.mPos, i), b = vec(mLocks.mPos, i - 1);
            bend(q, rest, { a.x - b.x, a.y - b.y, a.z - b.z });
        }
    }

    /// Draws joint `i` to `v` from the joint before, and that one the other way, as softly as `give` says.
    void HairSolver::draw(std::size_t i, const Point& v, double give)
    {
        const double own = mLocks.mInvMass[i], near = mLocks.mInvMass[i - 1], push = 1 / (own * give + own + near);
        const double want[3] = { v.x, v.y, v.z };
        const std::size_t k = i * 3;
        for (std::size_t d = 0; d < 3; ++d)
        {
            const double off = (mLocks.mPos[k + d] - mLocks.mPos[k - 3 + d] - want[d]) * push;
            mLocks.mPos.add(k + d, -own * off);
            mLocks.mPos.add(k - 3 + d, near * off);
        }
    }

    /// All lengths of one lock at once: a row for each piece, tied only to its neighbours, swept down and back up.
    void HairSolver::lengths(std::size_t c)
    {
        double dir[sLongest * 3], share[sLongest], lambda[sLongest];
        const Floats& pos = mLocks.mPos;
        const Floats& invMass = mLocks.mInvMass;
        const std::size_t i0 = mLocks.mHang[c], pieces = mLocks.mFirst[c + 1] - i0 - 1;
        double up = 0, sum = 0;
        for (std::size_t p = 0; p < pieces; ++p)
        {
            const std::size_t i = i0 + p + 1, k = i * 3, n = p * 3;
            const double x = pos[k] - pos[k - 3], y = pos[k + 1] - pos[k - 2], z = pos[k + 2] - pos[k - 1];
            const double length = std::sqrt(x * x + y * y + z * z);
            const double one = length > 1e-9 ? 1 / length : 0;
            dir[n] = x * one;
            dir[n + 1] = y * one;
            dir[n + 2] = z * one;
            const double lower
                = p ? -invMass[i - 1] * (dir[n] * dir[n - 3] + dir[n + 1] * dir[n - 2] + dir[n + 2] * dir[n - 1]) : 0;
            const double middle = invMass[i - 1] + invMass[i] - lower * up;
            sum = lambda[p] = (mLocks.mLength[i] - length - lower * sum) / middle;
            // The share above the diagonal needs the direction of the next piece: it is the lower share of that row.
            up = 0;
            if (p + 1 < pieces)
            {
                const double a = pos[k + 3] - pos[k], b = pos[k + 4] - pos[k + 1], e = pos[k + 5] - pos[k + 2];
                const double next = std::sqrt(a * a + b * b + e * e);
                up = next > 1e-9 ? (-invMass[i] * (dir[n] * a + dir[n + 1] * b + dir[n + 2] * e)) / next / middle : 0;
            }
            share[p] = up;
        }
        for (std::size_t p = pieces - 1; p-- > 0;)
            lambda[p] -= share[p] * lambda[p + 1];
        for (std::size_t p = 0; p < pieces; ++p)
        {
            const std::size_t i = i0 + p + 1, k = i * 3, n = p * 3;
            const double own = invMass[i] * lambda[p], next = p + 1 < pieces ? invMass[i] * lambda[p + 1] : 0;
            for (std::size_t d = 0; d < 3; ++d)
                mLocks.mPos.set(k + d, pos[k + d] + own * dir[n + d] - (next != 0 ? next * dir[n + 3 + d] : 0));
        }
    }

    void HairSolver::turns(double share, std::vector<std::array<double, 4>>& out) const
    {
        out.clear();
        const Floats &pos = mLocks.mPos, &was = mLocks.mStepPos;
        // The head as it was at the moment that the picture shows: the actor is drawn a little later, and the hair goes
        // along with its head.
        const Pose head = between(mSeen, mNow, share);
        for (std::size_t c = 0; c < mLocks.locks(); ++c)
        {
            Quat4 q{ head[3], head[4], head[5], head[6] };
            for (std::size_t i = mLocks.mFirst[c] + 1; i < mLocks.mFirst[c + 1]; ++i)
            {
                const std::size_t k = i * 3;
                double way[3];
                for (std::size_t d = 0; d < 3; ++d)
                    way[d] = was[k + d] + (pos[k + d] - was[k + d]) * share - was[k - 3 + d]
                        - (pos[k - 3 + d] - was[k - 3 + d]) * share;
                const Quat4 b = q;
                bend(q, turned(q, vec(mLocks.mRest, i)), { way[0], way[1], way[2] });
                // Seen from the bone before.
                out.push_back({ b.w * q.x - b.x * q.w - b.y * q.z + b.z * q.y, b.w * q.y + b.x * q.z - b.y * q.w - b.z * q.x,
                    b.w * q.z - b.x * q.y + b.y * q.x - b.z * q.w, b.w * q.w + b.x * q.x + b.y * q.y + b.z * q.z });
            }
        }
    }

    // ---- contacts

    /// Bodies each joint can touch in this step. Ways are measured against the body and against the head, so that a run
    /// at full speed looks as calm as standing.
    void HairSolver::findNear(const Bodies& bodies, double seconds)
    {
        std::fill(mLocks.mNear.begin(), mLocks.mNear.end(), 0u);
        if (bodies.mCount == 0)
            return;
        const Floats &now = bodies.mNow, &before = bodies.mBefore, &pos = mLocks.mPos, &vel = mLocks.mVel;
        // The first capsule is the skull: the threads drag a joint the way it goes.
        const double hx = now[0] - before[0], hy = now[1] - before[1], hz = now[2] - before[2];
        for (int c = 0; c < bodies.mCount; ++c)
        {
            const std::size_t o = static_cast<std::size_t>(c) * Bodies::sStride;
            const double bx = (before[o + 4] - before[o]) / 2, by = (before[o + 5] - before[o + 1]) / 2,
                         bz = (before[o + 6] - before[o + 2]) / 2;
            const double x = before[o] + bx, y = before[o + 1] + by, z = before[o + 2] + bz;
            const double one = 1 / std::max(1e-12, bx * bx + by * by + bz * bz);
            const double mx = (now[o] + now[o + 4]) / 2 - x, my = (now[o + 1] + now[o + 5]) / 2 - y,
                         mz = (now[o + 2] + now[o + 6]) / 2 - z;
            // How much further an end goes than the middle: the body turns.
            const double ex = now[o] - before[o] - mx, ey = now[o + 1] - before[o + 1] - my,
                         ez = now[o + 2] - before[o + 2] - mz;
            const double far = std::max(now[o + 3], now[o + 7]) + sReach + std::sqrt(ex * ex + ey * ey + ez * ez);
            for (std::size_t i = 0, k = 0; i < mLocks.mCount; ++i, k += 3)
            {
                double dx = pos[k] - x, dy = pos[k + 1] - y, dz = pos[k + 2] - z;
                const double u = std::min(1.0, std::max(-1.0, (dx * bx + dy * by + dz * bz) * one));
                dx -= u * bx;
                dy -= u * by;
                dz -= u * bz;
                const double vx = seconds * vel[k], vy = seconds * vel[k + 1], vz = seconds * vel[k + 2];
                const double reach = far + mLocks.mRadius[i]
                    + std::sqrt((vx - mx) * (vx - mx) + (vy - my) * (vy - my) + (vz - mz) * (vz - mz))
                    + std::sqrt((vx - hx) * (vx - hx) + (vy - hy) * (vy - hy) + (vz - hz) * (vz - hz));
                if (dx * dx + dy * dy + dz * dz < reach * reach)
                    mLocks.mNear[i] |= 1u << c;
            }
        }
    }

    /// The closest point of the surface to each free joint.
    void HairSolver::findSurface(const Surface* surface)
    {
        if (surface == nullptr)
        {
            std::fill(mLocks.mBeside.begin(), mLocks.mBeside.end(), -1);
            return;
        }
        const Floats &before = surface->mBefore, &pos = mLocks.mPos;
        for (std::size_t c = 0; c < mLocks.locks(); ++c)
            for (std::size_t i = mLocks.mHang[c] + 2; i < mLocks.mFirst[c + 1]; ++i)
            {
                const double x = pos[i * 3], y = pos[i * 3 + 1], z = pos[i * 3 + 2];
                const std::int32_t kept = mLocks.mBeside[i];
                const auto square = [&](std::size_t m) {
                    const double dx = x - before[m], dy = y - before[m + 1], dz = z - before[m + 2];
                    return dx * dx + dy * dy + dz * dz;
                };
                double least = sNear * sNear;
                mLocks.mBeside[i] = -1;
                if (kept >= 0)
                {
                    const double far = square(static_cast<std::size_t>(kept) * 3);
                    if (far < least)
                    {
                        least = far * sKeep;
                        mLocks.mBeside[i] = kept;
                    }
                }
                for (int j = 0; j < surface->mCount; ++j)
                {
                    const std::size_t m = static_cast<std::size_t>(j) * 3;
                    const double dy = y - before[m + 1];
                    if (dy * dy >= least)
                        continue;
                    const double far = square(m);
                    if (far < least)
                    {
                        least = far;
                        mLocks.mBeside[i] = j;
                    }
                }
            }
    }

    /// Puts the surface where it is at the end of sub-step `turn` of `turns`, and says how high above it each joint and
    /// each middle of a piece may be brought in it.
    void HairSolver::drape(const Surface* surface, int turn, int turns)
    {
        mSkin = surface;
        mShare = static_cast<double>(turn) / turns;
        mPart = 1.0 / turns;
        if (surface == nullptr)
            return;
        const Floats &now = surface->mNow, &before = surface->mBefore, &normal = surface->mNormal, &pos = mLocks.mPos;
        const double u = static_cast<double>(turn - 1) / turns;
        for (std::size_t c = 0; c < mLocks.locks(); ++c)
            for (std::size_t i = mLocks.mHang[c] + 2; i < mLocks.mFirst[c + 1]; ++i)
            {
                if (mLocks.mBeside[i] < 0)
                    continue;
                const std::size_t m = static_cast<std::size_t>(mLocks.mBeside[i]) * 3, k = i * 3;
                const double behind = -sBehind[mLocks.mBeside[i] < surface->mPlates ? 0 : 1];
                double high = 0, before1 = 0;
                for (std::size_t d = 0; d < 3; ++d)
                {
                    const double at = before[m + d] + u * (now[m + d] - before[m + d]);
                    high += (pos[k + d] - at) * normal[m + d];
                    before1 += (pos[k - 3 + d] - at) * normal[m + d];
                }
                const double middle = (high + before1) / 2;
                mLocks.mLift.set(k, high < behind ? -1 : high + sSlow);
                mLocks.mLift.set(k + 1, middle < behind ? -1 : middle + sSlow);
            }
    }

    /// Moves the point to the outer side of the patch around point `j` of the surface, no higher than mP[4] allows.
    /// Whether it was behind.
    bool HairSolver::over(std::int32_t j)
    {
        if (j < 0 || mSkin == nullptr)
            return false;
        const Floats &now = mSkin->mNow, &before = mSkin->mBefore, &normal = mSkin->mNormal;
        const std::size_t m = static_cast<std::size_t>(j) * 3;
        const int cloth = j < mSkin->mPlates ? 0 : 1;
        const double u = mShare;
        const double mx = now[m] - before[m], my = now[m + 1] - before[m + 1], mz = now[m + 2] - before[m + 2];
        const double nx = normal[m], ny = normal[m + 1], nz = normal[m + 2];
        const double x = mP[0] - before[m] - u * mx, y = mP[1] - before[m + 1] - u * my, z = mP[2] - before[m + 2] - u * mz;
        const double high = x * nx + y * ny + z * nz;
        const double aside = std::sqrt(std::max(0.0, x * x + y * y + z * z - high * high));
        const double gap = std::min(sGap[cloth] + mP[3] - sFall * std::max(0.0, aside - sFlat[cloth]), mP[4]);
        if (high >= gap - sClose || aside > sBeside[cloth])
            return false;
        const double push = gap - high;
        mP[0] += push * nx;
        mP[1] += push * ny;
        mP[2] += push * nz;
        mN[0] = nx;
        mN[1] = ny;
        mN[2] = nz;
        mS[0] = mx * mPart;
        mS[1] = my * mPart;
        mS[2] = mz * mPart;
        return true;
    }

    /// Puts the capsules where they are at the end of sub-step `turn` of `turns`.
    void HairSolver::lay(const Bodies& bodies, int turn, int turns)
    {
        const Floats &now = bodies.mNow, &before = bodies.mBefore;
        const double to = static_cast<double>(turn) / turns;
        for (int c = 0; c < bodies.mCount; ++c)
        {
            const std::size_t o = static_cast<std::size_t>(c) * Bodies::sStride;
            Bar& bar = mBars[static_cast<std::size_t>(c)];
            double less = now[o + 3] - now[o + 7], square = 0;
            for (std::size_t d = 0; d < 3; ++d)
            {
                const double ma = now[o + d] - before[o + d], mb = now[o + 4 + d] - before[o + 4 + d];
                const double a = before[o + d] + to * ma, axis = before[o + 4 + d] + to * mb - a;
                bar.mA[d] = a;
                bar.mAxis[d] = axis;
                square += axis * axis;
                bar.mTravel[d] = ma / turns;
                bar.mExtra[d] = (mb - ma) / turns;
            }
            bar.mRadius = now[o + 3];
            // One end holds the other: a ball.
            if (square <= less * less || square < 1e-12)
            {
                if (less < 0)
                {
                    bar.mRadius = now[o + 7];
                    for (int d = 0; d < 3; ++d)
                        bar.mA[d] += bar.mAxis[d];
                }
                for (double& axis : bar.mAxis)
                    axis = 0;
                less = square = 0;
            }
            bar.mLess = less;
            bar.mOne = square > 0 ? 1 / square : 0;
            // The side leans, so the nearest ball is not straight across.
            bar.mLean = square > 0 ? less / std::sqrt(square * (square - less * less)) : 0;
        }
    }

    /// Moves the point out of the bodies in `touching`. Whether it was in one.
    bool HairSolver::out(std::uint32_t touching)
    {
        bool any = false;
        for (int round = 0; round < sPushes; ++round)
        {
            bool again = false;
            for (std::uint32_t bits = touching; bits != 0; bits &= bits - 1)
            {
                const Bar& bar = mBars[static_cast<std::size_t>(std::countr_zero(bits))];
                const double bx = bar.mAxis[0], by = bar.mAxis[1], bz = bar.mAxis[2];
                const double x = mP[0] - bar.mA[0], y = mP[1] - bar.mA[1], z = mP[2] - bar.mA[2];
                const double straight = (x * bx + y * by + z * bz) * bar.mOne;
                const double ox = x - straight * bx, oy = y - straight * by, oz = z - straight * bz;
                // Further from the axis than the thicker end: most of the list ends here.
                const double aside = ox * ox + oy * oy + oz * oz;
                const double thick = std::max(bar.mRadius, bar.mRadius - bar.mLess) + mP[3];
                if (aside >= thick * thick)
                    continue;
                const double u = std::min(1.0, std::max(0.0, straight - std::sqrt(aside) * bar.mLean));
                const double nx = x - u * bx, ny = y - u * by, nz = z - u * bz;
                const double reach = bar.mRadius - u * bar.mLess + mP[3], square = nx * nx + ny * ny + nz * nz;
                if (square >= (reach - sClose) * (reach - sClose) || square < 1e-12)
                    continue;
                again = any = true;
                const double far = std::sqrt(square), push = (reach - far) / far;
                mP[0] += push * nx;
                mP[1] += push * ny;
                mP[2] += push * nz;
                mN[0] = nx / far;
                mN[1] = ny / far;
                mN[2] = nz / far;
                for (int d = 0; d < 3; ++d)
                    mS[d] = bar.mTravel[d] + u * bar.mExtra[d];
            }
            if (!again)
                break;
        }
        return any;
    }

    /// Keeps the middles of the pieces and then the joints of a lock outside, with Coulomb's friction: the push stands
    /// for the weight on the surface.
    void HairSolver::touch(std::size_t c)
    {
        Floats &pos = mLocks.mPos, &prevPos = mLocks.mPrevPos;
        const std::size_t root = mLocks.mHang[c], end = mLocks.mFirst[c + 1];
        for (std::size_t i = root + 1; i < end; ++i)
        {
            const std::uint32_t both = mLocks.mNear[i] | mLocks.mNear[i - 1];
            const double own = mLocks.mInvMass[i], before = mLocks.mInvMass[i - 1];
            if (both == 0 && mLocks.mBeside[i] < 0)
                continue;
            const std::size_t k = i * 3;
            double way[3];
            for (std::size_t d = 0; d < 3; ++d)
                mP[d] = way[d] = (pos[k + d] + pos[k - 3 + d]) / 2;
            mP[3] = (mLocks.mRadius[i] + mLocks.mRadius[i - 1]) / 2;
            mP[4] = mLocks.mLift[k + 1];
            const bool hit = over(mLocks.mBeside[i]);
            const double f[3] = { mN[0], mN[1], mN[2] };
            const double thrown = std::max(0.0, mS[0] * f[0] + mS[1] * f[1] + mS[2] * f[2]);
            if (!(both != 0 && out(both)) && !hit)
                continue;
            // Both ends give way by their mass, so that the middle arrives where it must.
            const double part = 2 / (own + before), back = thrown * part;
            for (std::size_t d = 0; d < 3; ++d)
            {
                way[d] = (mP[d] - way[d]) * part;
                pos.add(k + d, own * way[d]);
                pos.add(k - 3 + d, before * way[d]);
            }
            if (!hit)
                continue;
            // Cloth can jerk by a centimetre in one step: with its speed, hair would be thrown off it.
            for (std::size_t d = 0; d < 3; ++d)
            {
                prevPos.add(k + d, own * (back * f[d]));
                prevPos.add(k - 3 + d, before * (back * f[d]));
            }
        }
        const double grips[2] = { mLocks.mFriction[c * 2], mLocks.mFriction[c * 2 + 1] };
        for (std::size_t i = root + 1; i < end; ++i)
        {
            if (mLocks.mNear[i] == 0 && mLocks.mBeside[i] < 0)
                continue;
            const std::size_t k = i * 3;
            take(i);
            mP[4] = mLocks.mLift[k];
            const bool hit = over(mLocks.mBeside[i]);
            if (!(mLocks.mNear[i] != 0 && out(mLocks.mNear[i])) && !hit)
                continue;
            const double nx = mN[0], ny = mN[1], nz = mN[2];
            const double px = mP[0] - pos[k], py = mP[1] - pos[k + 1], pz = mP[2] - pos[k + 2];
            const double deep = std::sqrt(px * px + py * py + pz * pz);
            const double rx = mP[0] - prevPos[k] - mS[0], ry = mP[1] - prevPos[k + 1] - mS[1], rz = mP[2] - prevPos[k + 2] - mS[2];
            const double away = rx * nx + ry * ny + rz * nz;
            // The speed of the push is taken back: hair does not bounce, and is not thrown by cloth.
            const double thrown = hit ? mS[0] * nx + mS[1] * ny + mS[2] * nz : 0;
            const double back = std::max(0.0, away + std::max(0.0, thrown));
            prevPos.add(k, back * nx);
            prevPos.add(k + 1, back * ny);
            prevPos.add(k + 2, back * nz);
            const double tx = rx - away * nx, ty = ry - away * ny, tz = rz - away * nz;
            const double slid = std::sqrt(tx * tx + ty * ty + tz * tz);
            const double grip = (slid <= grips[0] * deep ? grips[0] : grips[1]) * deep, hold = slid <= grip ? 1 : grip / slid;
            pos.set(k, mP[0] - hold * tx);
            pos.set(k + 1, mP[1] - hold * ty);
            pos.set(k + 2, mP[2] - hold * tz);
        }
    }

    /// Moves joint `i`, whose place is in mP, as far from the joint before as it belongs. Whether both are apart.
    bool HairSolver::atLength(std::size_t i)
    {
        const Point b = vec(mLocks.mPos, i - 1);
        const double x = mP[0] - b.x, y = mP[1] - b.y, z = mP[2] - b.z, length = std::sqrt(x * x + y * y + z * z);
        if (length < 1e-9)
            return false;
        const double s = mLocks.mLength[i] / length;
        mP[0] = b.x + s * x;
        mP[1] = b.y + s * y;
        mP[2] = b.z + s * z;
        return true;
    }

    void HairSolver::take(std::size_t i)
    {
        for (std::size_t d = 0; d < 3; ++d)
            mP[d] = mLocks.mPos[i * 3 + d];
        mP[3] = mLocks.mRadius[i];
    }

    void HairSolver::put(std::size_t i)
    {
        for (std::size_t d = 0; d < 3; ++d)
            mLocks.mPos.set(i * 3 + d, mP[d]);
    }

    /// When the point is further from where joint `i` began the step than the head went, by more than sReach, it may be
    /// at bodies that findNear left out: all are looked at.
    void HairSolver::reachAll(std::size_t i, int bodies)
    {
        if (bodies == 0)
            return;
        double square = 0;
        for (std::size_t d = 0; d < 3; ++d)
        {
            const double x = mP[d] - mLocks.mStepPos[i * 3 + d] - mNow[d] + mBefore[d];
            square += x * x;
        }
        if (square > sReach * sReach)
            mLocks.mNear[i] = allOf(bodies);
    }

    /// Moves the point out of the bodies joint `i` can touch, and off the surface if that is asked for. Whether it was
    /// in one.
    bool HairSolver::free(std::size_t i, bool surface)
    {
        mP[4] = mLocks.mLift[i * 3];
        const bool hit = surface && over(mLocks.mBeside[i]);
        return (mLocks.mNear[i] != 0 && out(mLocks.mNear[i])) || hit;
    }

    /// Whether a joint there is in none of the first `count` bodies.
    bool HairSolver::clear(const Point& at, double radius, int count) const
    {
        for (int c = 0; c < count; ++c)
        {
            const Bar& bar = mBars[static_cast<std::size_t>(c)];
            const double bx = bar.mAxis[0], by = bar.mAxis[1], bz = bar.mAxis[2];
            const double px = at.x - bar.mA[0], py = at.y - bar.mA[1], pz = at.z - bar.mA[2];
            const double straight = (px * bx + py * by + pz * bz) * bar.mOne;
            const double ox = px - straight * bx, oy = py - straight * by, oz = pz - straight * bz;
            const double u = std::min(1.0, std::max(0.0, straight - std::sqrt(ox * ox + oy * oy + oz * oz) * bar.mLean));
            const double nx = px - u * bx, ny = py - u * by, nz = pz - u * bz;
            const double reach = bar.mRadius - u * bar.mLess + radius - sClose;
            if (nx * nx + ny * ny + nz * nz < reach * reach)
                return false;
        }
        return true;
    }

    /// Gathers the points of the plates that a piece of this length from there can come upon.
    int HairSolver::gather(const Point& at, double reach)
    {
        const Floats &before = mSkin->mBefore, &now = mSkin->mNow;
        const double most = (reach + sBeside[0]) * (reach + sBeside[0]);
        int count = 0;
        for (int j = 0; j < mSkin->mPlates && count < static_cast<int>(mPatches.size()); ++j)
        {
            const std::size_t m = static_cast<std::size_t>(j) * 3;
            const double dx = before[m] + mShare * (now[m] - before[m]) - at.x;
            const double dy = before[m + 1] + mShare * (now[m + 1] - before[m + 1]) - at.y;
            const double dz = before[m + 2] + mShare * (now[m + 2] - before[m + 2]) - at.z;
            if (dx * dx + dy * dy + dz * dz < most)
                mPatches[static_cast<std::size_t>(count++)] = j;
        }
        return count;
    }

    /// Whether a joint there lies on the outer side of all gathered points, or beside.
    bool HairSolver::above(const Point& at, double radius, int count) const
    {
        const Floats &before = mSkin->mBefore, &now = mSkin->mNow, &normal = mSkin->mNormal;
        for (int p = 0; p < count; ++p)
        {
            const std::size_t m = static_cast<std::size_t>(mPatches[static_cast<std::size_t>(p)]) * 3;
            const double dx = at.x - before[m] - mShare * (now[m] - before[m]);
            const double dy = at.y - before[m + 1] - mShare * (now[m + 1] - before[m + 1]);
            const double dz = at.z - before[m + 2] - mShare * (now[m + 2] - before[m + 2]);
            const double high = dx * normal[m] + dy * normal[m + 1] + dz * normal[m + 2];
            const double aside = std::sqrt(std::max(0.0, dx * dx + dy * dy + dz * dz - high * high));
            if (aside < sBeside[0] && high > -sBehind[0]
                && high < sGap[0] + radius - sFall * std::max(0.0, aside - sFlat[0]))
                return false;
        }
        return true;
    }

    /// For a joint wedged between bodies, which only push it to and fro: turns its piece as little as it takes to come
    /// free. A direction leaning by up to `cone` from `want` is taken before any other. `surface`: of the plates too,
    /// and only then within the cone. Whether there was one.
    bool HairSolver::seek(std::size_t i, int count, const Point& want, double cone, bool surface)
    {
        const Point f = vec(mLocks.mPos, i - 1);
        const double length = mLocks.mLength[i], radius = mLocks.mRadius[i];
        const double least = std::cos(cone) * std::sqrt(want.x * want.x + want.y * want.y + want.z * want.z);
        double x = mP[0] - f.x, y = mP[1] - f.y, z = mP[2] - f.z;
        const double one = 1 / std::max(1e-9, std::sqrt(x * x + y * y + z * z));
        x *= one;
        y *= one;
        z *= one;
        // Two directions across the piece.
        const bool flat = std::abs(x) < 0.6;
        double ax = flat ? 0 : -z, ay = flat ? z : 0, az = flat ? -y : x;
        const double size = 1 / std::sqrt(ax * ax + ay * ay + az * az);
        ax *= size;
        ay *= size;
        az *= size;
        const double bx = y * az - z * ay, by = z * ax - x * az, bz = x * ay - y * ax;
        const int around = surface ? gather(f, length) : 0;
        const auto fits = [&](const Point& at) { return (around == 0 || above(at, radius, around)) && clear(at, radius, count); };
        for (int loose = 0; loose < (surface ? 1 : 2); ++loose)
            for (int r = 1; r <= (surface ? sCloseRings : sRings); ++r)
                for (int p = 0; p < sPlaces; ++p)
                {
                    const double lean = (static_cast<double>(r) / sRings) * sPi;
                    const double turn = ((p + (r & 1) / 2.0) / sPlaces) * 2 * sPi;
                    const double c = std::cos(lean), u = std::sin(lean) * std::cos(turn), v = std::sin(lean) * std::sin(turn);
                    const double dx = c * x + u * ax + v * bx, dy = c * y + u * ay + v * by, dz = c * z + u * az + v * bz;
                    if (loose == 0 && dx * want.x + dy * want.y + dz * want.z < least)
                        continue;
                    const Point at{ f.x + length * dx, f.y + length * dy, f.z + length * dz };
                    if (!fits(at))
                        continue;
                    // The rings are coarse: back towards where the piece was, as far as it stays free, or the lock would
                    // hop from ring to ring.
                    double held = 0, open = 1;
                    mP[0] = at.x;
                    mP[1] = at.y;
                    mP[2] = at.z;
                    for (int half = 0; half < sHalves; ++half)
                    {
                        const double t = (held + open) / 2;
                        const double tx = x + t * (dx - x), ty = y + t * (dy - y), tz = z + t * (dz - z);
                        const double now = std::max(1e-9, std::sqrt(tx * tx + ty * ty + tz * tz)), scale = length / now;
                        const Point back{ f.x + scale * tx, f.y + scale * ty, f.z + scale * tz };
                        if ((loose == 0 && tx * want.x + ty * want.y + tz * want.z < least * now) || !fits(back))
                        {
                            held = t;
                            continue;
                        }
                        open = t;
                        mP[0] = back.x;
                        mP[1] = back.y;
                        mP[2] = back.z;
                    }
                    if (count > 0)
                        mLocks.mNear[i] = allOf(count);
                    return true;
                }
        return false;
    }
}
