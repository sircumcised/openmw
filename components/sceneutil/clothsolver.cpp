#include "clothsolver.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <utility>

namespace SceneUtil::Cloth
{
    namespace
    {
        constexpr double sPi = std::numbers::pi;

        float f(double x)
        {
            return static_cast<float>(x);
        }
        double d(float x)
        {
            return x;
        }
        /// As JavaScript rounds.
        double rounded(double x)
        {
            return std::floor(x + 0.5);
        }
        double orOne(double x)
        {
            return x == 0 ? 1 : x;
        }

        // Solver
        constexpr double sBall = 0.4; // metres: the backstop is a ball this wide behind the anchor
        constexpr double sTaut = 1.01; // a piece of thread this many times its own length is short enough
        constexpr double sFurther = 1.25; // share of the way back of a particle that a body has pushed
        constexpr std::size_t sHinge = 10;
        constexpr std::size_t sPair = 4;

        // Contacts
        constexpr double sReach = 0.15; // room for what a particle may gain within a step
        constexpr int sRounds = 32;
        constexpr double sClose = 0.04;
        constexpr double sCloseSeen = 0.09;
        constexpr double sStay = (sClose - 0.001) * (sClose - 0.001);
        constexpr double sStaySeen = (sCloseSeen - 0.001) * (sCloseSeen - 0.001);

        // Self contact
        constexpr double sSelfReach = 0.03;
        constexpr double sSelfShare = 0.5;

        // Air
        constexpr double sAir = 1.2; // kg a cubic metre
        constexpr double sSide = 32;
        constexpr double sWander = 0.45;
        constexpr double sWake = 0.9;
        constexpr double sWakeWide = 0.5;
        constexpr double sWakeLong = 1.6;

        // Seen mesh
        constexpr double sSkin = 0.022;
        constexpr double sOpen = 0.9;
        constexpr double sClosed = 0.7;

        // Bones
        constexpr std::size_t sSums = 16;
        constexpr std::size_t sHang = 8; // bones of a vertex, the first half of the body
        constexpr std::size_t sOfBody = 4;
        constexpr std::size_t sSparse = 3;
        constexpr int sTurns = 6;
        constexpr int sPlaces = 6;
        constexpr int sClears = 3;
        constexpr double sBoneMargin = 0.03;

        /// Triangles or constraints in an order the processor likes is worked out by the page; here only looked up.
        std::vector<std::uint32_t> airOrder(const Document& document)
        {
            std::vector<std::uint32_t> out;
            out.reserve(document.mAirOrder.size() * 4);
            for (const std::uint32_t t : document.mAirOrder)
            {
                for (std::size_t c = 0; c < 3; ++c)
                    out.push_back(document.mTriangles[t * 3 + c] * 3);
                out.push_back(t * 3);
            }
            return out;
        }

        double shortWay(double turn)
        {
            return turn - 2 * sPi * rounded(turn / (2 * sPi));
        }
    }

    void between(const Moment& a, const Moment& b, double share, Moment& out)
    {
        for (std::size_t k = 0; k < 3; ++k)
            out.mRoot[k] = a.mRoot[k] + share * (b.mRoot[k] - a.mRoot[k]);
        out.mRoot[3] = a.mRoot[3] + share * shortWay(b.mRoot[3] - a.mRoot[3]);
        out.mGround = a.mGround + share * (b.mGround - a.mGround);
        out.mPose.resize(b.mPose.size());
        for (std::size_t k = 0; k < b.mPose.size(); ++k)
            out.mPose[k] = a.mPose[k] + share * (b.mPose[k] - a.mPose[k]);
        out.mBodies.resize(b.mBodies.size());
        for (std::size_t k = 0; k < b.mBodies.size(); ++k)
            out.mBodies[k] = f(d(a.mBodies[k]) + share * (d(b.mBodies[k]) - d(a.mBodies[k])));
    }

    // ---- contacts

    std::uint32_t Contacts::closeTo(const float* p, std::uint32_t among) const
    {
        const double px = p[0], py = p[1], pz = p[2];
        std::uint32_t found = 0;
        for (std::uint32_t bits = among; bits != 0; bits &= bits - 1)
        {
            const double* bar = &mBars[static_cast<std::size_t>(std::countr_zero(bits)) * sBar];
            const double bx = bar[3], by = bar[4], bz = bar[5];
            const double x = px - bar[0], y = py - bar[1], z = pz - bar[2];
            const double along = (x * bx + y * by + z * bz) * bar[8];
            const double ox = x - along * bx, oy = y - along * by, oz = z - along * bz;
            if (ox * ox + oy * oy + oz * oz >= bar[17])
                continue;
            found |= bits & (~bits + 1);
        }
        return found;
    }

    void Contacts::findNear(Particles& data, const std::vector<std::uint32_t>& mask, const Bodies& bodies, double margin)
    {
        std::fill(data.mNear.begin(), data.mNear.end(), 0u);
        const std::size_t count = bodies.count();
        if (count == 0)
            return;
        const std::vector<float>& now = bodies.mNow;
        const std::vector<float>& before = bodies.mBefore;
        // The threads can drag a still particle as fast as the fastest thing that pulls on them.
        double drag = 0;
        for (std::size_t c = 0; c < count; ++c)
        {
            const float* n = &now[c * sBodyStride];
            const float* o = &before[c * sBodyStride];
            double* bar = &mBars[c * sBar];
            double moved = 0;
            for (std::size_t e = 0; e < 8; e += 4)
            {
                const double x = d(n[e]) - o[e], y = d(n[e + 1]) - o[e + 1], z = d(n[e + 2]) - o[e + 2];
                moved = std::max(moved, x * x + y * y + z * z);
            }
            drag = std::max(drag, moved);
            const double bx = (d(n[4]) - n[0]) / 2, by = (d(n[5]) - n[1]) / 2, bz = (d(n[6]) - n[2]) / 2;
            const double half = bx * bx + by * by + bz * bz;
            bar[0] = n[0] + bx;
            bar[1] = n[1] + by;
            bar[2] = n[2] + bz;
            bar[3] = bx;
            bar[4] = by;
            bar[5] = bz;
            bar[6] = half > 0 ? 1 / half : 0;
            bar[7] = std::sqrt(half);
            bar[8] = d(std::max(n[3], n[7])) + margin + sReach + std::sqrt(moved);
        }
        const std::size_t particles = data.mInvMass.size();
        for (std::size_t i = 0, k = 0; i < particles; ++i, k += 3)
        {
            if (data.mInvMass[i] != 0)
                continue;
            const double x = d(data.mAnchor[k]) - data.mAnchorPrev[k], y = d(data.mAnchor[k + 1]) - data.mAnchorPrev[k + 1],
                         z = d(data.mAnchor[k + 2]) - data.mAnchorPrev[k + 2];
            drag = std::max(drag, x * x + y * y + z * z);
        }
        drag = std::sqrt(drag);
        for (std::size_t i = 0, k = 0; i < particles; ++i, k += 3)
        {
            const std::uint32_t wanted = mask[i];
            if (data.mInvMass[i] == 0 || wanted == 0)
                continue;
            const double px = data.mPos[k], py = data.mPos[k + 1], pz = data.mPos[k + 2];
            const double vx = data.mVel[k], vy = data.mVel[k + 1], vz = data.mVel[k + 2];
            const double way = std::max(drag, sStep * std::sqrt(vx * vx + vy * vy + vz * vz));
            std::uint32_t found = 0;
            for (std::size_t c = 0; c < count; ++c)
            {
                const double* bar = &mBars[c * sBar];
                const double x = px - bar[0], y = py - bar[1], z = pz - bar[2];
                const double far = bar[8] + way, ball = far + bar[7];
                if (x * x + y * y + z * z >= ball * ball)
                    continue;
                const double bx = bar[3], by = bar[4], bz = bar[5];
                const double u = std::min(1.0, std::max(-1.0, (x * bx + y * by + z * bz) * bar[6]));
                const double dx = x - u * bx, dy = y - u * by, dz = z - u * bz;
                if (dx * dx + dy * dy + dz * dz < far * far)
                    found |= 1u << c;
            }
            data.mNear[i] |= found & wanted;
        }
    }

    void Contacts::lay(const Bodies& bodies, double margin, double to, int turns, double room)
    {
        for (std::size_t c = 0; c < bodies.count(); ++c)
        {
            const float* now = &bodies.mNow[c * sBodyStride];
            const float* before = &bodies.mBefore[c * sBodyStride];
            double* bar = &mBars[c * sBar];
            double less = d(now[3]) - now[7];
            double length = 0;
            for (std::size_t k = 0; k < 3; ++k)
            {
                const double ma = d(now[k]) - before[k], mb = d(now[4 + k]) - before[4 + k];
                const double pa = before[k] + to * ma, axis = before[4 + k] + to * mb - pa;
                bar[k] = pa;
                bar[3 + k] = axis;
                bar[10 + k] = ma / turns;
                bar[13 + k] = (mb - ma) / turns;
                length += axis * axis;
            }
            bar[6] = now[3] + margin;
            if (length <= less * less)
            {
                // One end swallows the other: what is left is the larger ball.
                if (less < 0)
                {
                    for (std::size_t k = 0; k < 3; ++k)
                    {
                        bar[k] += bar[3 + k];
                        bar[10 + k] += bar[13 + k];
                    }
                    bar[6] = now[7] + margin;
                }
                for (std::size_t k = 0; k < 3; ++k)
                {
                    bar[3 + k] = 0;
                    bar[13 + k] = 0;
                }
                less = 0;
                length = 0;
            }
            bar[7] = less;
            bar[8] = length > 0 ? 1 / length : 0;
            // The side leans, so the nearest ball is not straight across.
            bar[9] = length > 0 ? less / std::sqrt(length * (length - less * less)) : 0;
            const double thick = std::max(bar[6], bar[6] - less);
            bar[16] = thick * thick;
            bar[17] = (thick + room) * (thick + room);
        }
    }

    void Contacts::collide(Particles& data, const Bodies& bodies, const ContactRules& rules, int turn, int turns,
        std::vector<std::uint8_t>* hit, bool again)
    {
        const double floor = rules.mGround + rules.mMargin;
        if (!again)
            lay(bodies, rules.mMargin, static_cast<double>(turn) / turns, turns, sClose);
        const std::size_t particles = data.mInvMass.size();
        if (mClose.size() < particles)
        {
            mClose.resize(particles);
            mSeenAt.resize(particles * 3);
        }
        const int left = turns - turn + 1;
        for (std::size_t i = 0, k = 0; i < particles; ++i, k += 3)
        {
            if (data.mInvMass[i] == 0 || (again && hit != nullptr && (*hit)[i] == 0))
                continue;
            float* const pos = &data.mPos[k];
            float* const prev = &data.mPrev[k];
            float* const seen = &mSeenAt[k];
            bool known = again;
            // The way out of the last thing it was in.
            double lx = 0, ly = 0, lz = 0;
            // Where it was and came from when the round before began, and the way out then.
            double ax = 0, ay = 0, az = 0, cx = 0, cy = 0, cz = 0, mx = 0, my = 0, mz = 0;
            for (int round = 0; round < sRounds; ++round)
            {
                double px = pos[0], py = pos[1], pz = pos[2];
                const double fx = prev[0], fy = prev[1], fz = prev[2];
                if (round > 0 && px == ax && py == ay && pz == az && lx == mx && ly == my && lz == mz && fx == cx
                    && fy == cy && fz == cz)
                    break;
                ax = px;
                ay = py;
                az = pz;
                cx = fx;
                cy = fy;
                cz = fz;
                mx = lx;
                my = ly;
                mz = lz;
                const double low = floor - py;
                if (low > 0)
                {
                    pos[1] = f(floor);
                    const double tx = d(pos[0]) - prev[0], tz = d(pos[2]) - prev[2];
                    const double slid = std::sqrt(tx * tx + tz * tz);
                    const double hold = slid <= rules.mGroundFriction * low ? 1 : (rules.mGroundFriction * low) / slid;
                    pos[0] = f(pos[0] - hold * tx);
                    pos[2] = f(pos[2] - hold * tz);
                    if (prev[1] < pos[1])
                        prev[1] = pos[1];
                    lx = 0;
                    ly = 1;
                    lz = 0;
                    px = pos[0];
                    py = pos[1];
                    pz = pos[2];
                }
                bool touched = false;
                double wx = px - seen[0], wy = py - seen[1], wz = pz - seen[2];
                const auto look = [&] {
                    mClose[i] = closeTo(pos, data.mNear[i]);
                    seen[0] = f(px);
                    seen[1] = f(py);
                    seen[2] = f(pz);
                };
                if (!known || !(wx * wx + wy * wy + wz * wz < sStay))
                {
                    known = true;
                    look();
                }
                for (std::uint32_t bits = mClose[i]; bits != 0; bits &= bits - 1)
                {
                    const std::uint32_t bit = bits & (~bits + 1);
                    const double* bar = &mBars[static_cast<std::size_t>(std::countr_zero(bits)) * sBar];
                    const double bx = bar[3], by = bar[4], bz = bar[5];
                    const double x = px - bar[0], y = py - bar[1], z = pz - bar[2];
                    const double along = (x * bx + y * by + z * bz) * bar[8];
                    const double ox = x - along * bx, oy = y - along * by, oz = z - along * bz;
                    const double aside = ox * ox + oy * oy + oz * oz;
                    if (aside >= bar[16])
                        continue;
                    const double u = std::min(1.0, std::max(0.0, along - std::sqrt(aside) * bar[9]));
                    double nx = x - u * bx, ny = y - u * by, nz = z - u * bz;
                    const double reach = bar[6] - u * bar[7];
                    const double square = nx * nx + ny * ny + nz * nz;
                    if (square >= reach * reach)
                        continue;
                    touched = true;
                    const double far = std::sqrt(square);
                    double deep = reach - far;
                    if (far > 1e-7)
                    {
                        nx /= far;
                        ny /= far;
                        nz /= far;
                    }
                    else
                    {
                        // Right on the axis: out through the side, upwards if the axis lets it.
                        const double part = bar[8];
                        const bool flat = by * by * part < 0.99;
                        const double up = (flat ? by : bx) * part;
                        nx = (flat ? 0 : 1) - up * bx;
                        ny = (flat ? 1 : 0) - up * by;
                        nz = -up * bz;
                        const double lean = bar[7] * part;
                        const double side = std::sqrt((1 - lean * bar[7]) / (nx * nx + ny * ny + nz * nz));
                        nx = side * nx + lean * bx;
                        ny = side * ny + lean * by;
                        nz = side * nz + lean * bz;
                    }
                    // Between two bodies the short way out of one leads back into the other: slide along the first
                    // until out of the second.
                    const double facing = nx * lx + ny * ly + nz * lz;
                    const bool wedged = facing < 0 && facing > -0.9999;
                    const double qx = lx, qy = ly, qz = lz;
                    lx = nx;
                    ly = ny;
                    lz = nz;
                    if (wedged)
                    {
                        const double part = std::sqrt(1 - facing * facing);
                        nx = (nx - facing * qx) / part;
                        ny = (ny - facing * qy) / part;
                        nz = (nz - facing * qz) / part;
                        deep = std::sqrt(reach * reach - far * far * facing * facing) - far * part;
                    }
                    pos[0] = f(px + deep * nx);
                    pos[1] = f(py + deep * ny);
                    pos[2] = f(pz + deep * nz);
                    px = pos[0];
                    py = pos[1];
                    pz = pos[2];
                    // How far the surface under the particle goes in this sub-step.
                    const double sx = bar[10] + u * bar[13], sy = bar[11] + u * bar[14], sz = bar[12] + u * bar[15];
                    const double rx = px - prev[0] - sx, ry = py - prev[1] - sy, rz = pz - prev[2] - sz;
                    const double out = rx * nx + ry * ny + rz * nz;
                    const double back = out > 0 ? out : 0;
                    prev[0] = f(prev[0] + back * nx);
                    prev[1] = f(prev[1] + back * ny);
                    prev[2] = f(prev[2] + back * nz);
                    if (!wedged)
                    {
                        const double tx = rx - out * nx, ty = ry - out * ny, tz = rz - out * nz;
                        const double slid = std::sqrt(tx * tx + ty * ty + tz * tz);
                        const double grip = (slid <= rules.mStaticFriction * deep * left ? rules.mStaticFriction
                                                                                         : rules.mKineticFriction)
                            * deep;
                        const double hold = slid <= grip ? 1 : grip / slid;
                        pos[0] = f(px - hold * tx);
                        pos[1] = f(py - hold * ty);
                        pos[2] = f(pz - hold * tz);
                        px = pos[0];
                        py = pos[1];
                        pz = pos[2];
                    }
                    wx = px - seen[0];
                    wy = py - seen[1];
                    wz = pz - seen[2];
                    // Pushed that far, the bodies still to come may be others.
                    if (!(wx * wx + wy * wy + wz * wz < sStay))
                    {
                        look();
                        bits = bit | (mClose[i] & (~(bit << 1) + 1));
                    }
                }
                if (!touched)
                    break;
                if (hit != nullptr)
                    (*hit)[i] = 1;
            }
            if (pos[1] < floor)
                pos[1] = f(floor);
        }
    }

    void Contacts::uncover(std::vector<float>& points, const std::vector<std::uint32_t>& touch,
        const std::vector<float>& share, const Bodies& bodies, double margin, double to)
    {
        lay(bodies, margin, to, 1, sCloseSeen);
        // Of the bodies `known`, the ones close to the place s.
        std::uint32_t known = 0, found = 0;
        double sx = 0, sy = 0, sz = 0;
        for (std::size_t i = 0, k = 0; i < touch.size(); ++i, k += 3)
        {
            const std::uint32_t among = touch[i];
            float* const p = &points[k];
            // Twice if it was in one: out of that can be into the next.
            bool more = among != 0;
            for (int round = 0; round < 2 && more; ++round)
            {
                more = false;
                double px = p[0], py = p[1], pz = p[2];
                double wx = px - sx, wy = py - sy, wz = pz - sz;
                const auto look = [&] {
                    known = among;
                    found = closeTo(p, among);
                    sx = px;
                    sy = py;
                    sz = pz;
                };
                if ((among & ~known) != 0 || !(wx * wx + wy * wy + wz * wz < sStaySeen))
                    look();
                for (std::uint32_t bits = found & among; bits != 0; bits &= bits - 1)
                {
                    const std::uint32_t bit = bits & (~bits + 1);
                    const double* bar = &mBars[static_cast<std::size_t>(std::countr_zero(bits)) * sBar];
                    const double bx = bar[3], by = bar[4], bz = bar[5];
                    const double x = px - bar[0], y = py - bar[1], z = pz - bar[2];
                    const double along = (x * bx + y * by + z * bz) * bar[8];
                    const double ox = x - along * bx, oy = y - along * by, oz = z - along * bz;
                    const double aside = ox * ox + oy * oy + oz * oz;
                    if (aside >= bar[16])
                        continue;
                    const double u = std::min(1.0, std::max(0.0, along - std::sqrt(aside) * bar[9]));
                    const double nx = x - u * bx, ny = y - u * by, nz = z - u * bz;
                    const double reach = bar[6] - u * bar[7], square = nx * nx + ny * ny + nz * nz;
                    if (square >= reach * reach || square < 1e-12)
                        continue;
                    const double push = share[i] * (reach / std::sqrt(square) - 1);
                    p[0] = f(px + push * nx);
                    p[1] = f(py + push * ny);
                    p[2] = f(pz + push * nz);
                    px = p[0];
                    py = p[1];
                    pz = p[2];
                    more = true;
                    wx = px - sx;
                    wy = py - sy;
                    wz = pz - sz;
                    if (!(wx * wx + wy * wy + wz * wz < sStaySeen))
                    {
                        look();
                        bits = bit | (found & (~(bit << 1) + 1));
                    }
                }
            }
        }
    }

    // ---- air

    Air::Air(const Document& document)
        : mAt(document.mTriangles.size())
        , mTriangles(document.mTriangles)
        , mOrder(airOrder(document))
    {
    }

    void Air::shelter(const std::array<double, 4>& body)
    {
        mBody = body;
        mSheltered = true;
    }

    void Air::sample(const Particles& data, double time)
    {
        const std::vector<float>& cube = Hair::windEddies(mWind.mSeed);
        const std::vector<float>& pos = data.mPos;
        const double seed = mWind.mSeed, speed = mWind.mSpeed, gust = mWind.mGust;
        const double t = (2 * sPi * time) / mWind.mGustPeriod;
        // Three waves that never line up again: calm between gusts, and now and then a strong one.
        const double swell = 0.5 + 0.5 * std::sin(t + seed) * std::sin(0.37 * t + 1.7 * seed)
            + 0.25 * std::sin(2.3 * t + 0.6 * seed);
        const double blow = speed * (1 + gust * (swell * 2 - 1));
        const double heading = (mWind.mHeading * sPi) / 180;
        const double turn = heading + sWander * std::sin(0.31 * t + 2.1 * seed) * gust;
        const double wx = blow * std::sin(turn), wz = blow * std::cos(turn);
        const double rough = speed * mWind.mTurbulence;
        const double cells = sSide / (mWind.mEddy * 2);
        const double dx = speed * std::sin(heading) * time, dz = speed * std::cos(heading) * time;
        const double px = mBody[0], pz = mBody[1], bvx = mBody[2], bvz = mBody[3];
        const double rx = wx - bvx, rz = wz - bvz, rush = std::sqrt(rx * rx + rz * rz);
        const bool wake = mSheltered && rush > 0.1;
        for (std::size_t k = 0; k < mTriangles.size(); k += 3)
        {
            const std::size_t a = mTriangles[k] * std::size_t{ 3 }, b = mTriangles[k + 1] * std::size_t{ 3 },
                              c = mTriangles[k + 2] * std::size_t{ 3 };
            const double x = (d(pos[a]) + pos[b] + pos[c]) / 3, y = (d(pos[a + 1]) + pos[b + 1] + pos[c + 1]) / 3,
                         z = (d(pos[a + 2]) + pos[b + 2] + pos[c + 2]) / 3;
            double e[3]{};
            if (rough > 0)
            {
                const double gx = x + mOrigin[0], gy = y + mOrigin[1], gz = z + mOrigin[2];
                double more[3];
                Hair::windLook(cube, { (gx - dx) * cells, gy * cells, (gz - dz) * cells }, e);
                Hair::windLook(cube,
                    { (gx - 1.4 * dx) * cells * 2.3 + 11, (gy + 0.3 * time) * cells * 2.3 + 5,
                        (gz - 1.4 * dz) * cells * 2.3 + 17 },
                    more);
                for (int n = 0; n < 3; ++n)
                    e[n] += 0.5 * more[n];
            }
            float* const at = &mAt[k];
            at[0] = f(wx + rough * e[0]);
            at[1] = f(rough * e[1]);
            at[2] = f(wz + rough * e[2]);
            if (!wake)
                continue;
            const double lx = x - px, lz = z - pz;
            const double behind = (lx * rx + lz * rz) / rush, aside = (lx * rz - lz * rx) / rush / sWakeWide;
            if (behind <= 0 || behind >= sWakeLong || aside >= 1 || aside <= -1)
                continue;
            const double near = 1 - behind / sWakeLong, middle = 1 - aside * aside;
            const double part = sWake * std::min(1.0, behind * 10) * near * middle;
            at[0] = f(at[0] + part * (bvx - at[0]));
            at[1] = f((1 - part) * at[1]);
            at[2] = f(at[2] + part * (bvz - at[2]));
        }
    }

    void Air::apply(Particles& data, const Material& material, double h) const
    {
        const std::vector<float>& pos = data.mPos;
        std::vector<float>& vel = data.mVel;
        const double density = material.mDensity;
        for (std::size_t n = 0; n < mOrder.size(); n += 4)
        {
            const std::size_t i = mOrder[n], j = mOrder[n + 1], l = mOrder[n + 2], k = mOrder[n + 3];
            const double ux = d(pos[j]) - pos[i], uy = d(pos[j + 1]) - pos[i + 1], uz = d(pos[j + 2]) - pos[i + 2];
            const double vx = d(pos[l]) - pos[i], vy = d(pos[l + 1]) - pos[i + 1], vz = d(pos[l + 2]) - pos[i + 2];
            double nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
            const double twice = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (twice < 1e-10)
                continue;
            nx /= twice;
            ny /= twice;
            nz /= twice;
            const double rx = (d(vel[i]) + vel[j] + vel[l]) / 3 - mAt[k],
                         ry = (d(vel[i + 1]) + vel[j + 1] + vel[l + 1]) / 3 - mAt[k + 1],
                         rz = (d(vel[i + 2]) + vel[j + 2] + vel[l + 2]) / 3 - mAt[k + 2];
            const double speed = std::sqrt(rx * rx + ry * ry + rz * rz);
            if (speed < 1e-6)
                continue;
            const double into = rx * nx + ry * ny + rz * nz;
            const double s = into / speed;
            // Speed lost in the sub-step for each unit of speed into the triangle.
            const double hit = (0.5 * sAir * material.mDrag * speed * h) / density;
            const double side = (0.5 * sAir * material.mLift * speed * h) / density;
            const double press = -into * hit / (1 + hit), rise = -into * side / (1 + side);
            const double gx = press * nx + rise * (nx - s * rx / speed), gy = press * ny + rise * (ny - s * ry / speed),
                         gz = press * nz + rise * (nz - s * rz / speed);
            // A third of the push to each corner, by the share of its mass that lies in this triangle.
            const double third = (twice / 6) * density;
            for (const std::size_t corner : { i, j, l })
            {
                const double w = third * data.mInvMass[corner / 3];
                vel[corner] = f(vel[corner] + w * gx);
                vel[corner + 1] = f(vel[corner + 1] + w * gy);
                vel[corner + 2] = f(vel[corner + 2] + w * gz);
            }
        }
    }

    // ---- inertia

    Inertia::Inertia(const InertiaSettings& settings)
        : mSettings(settings)
    {
    }

    void Inertia::forget()
    {
        mKnown = false;
        mFelt = {};
    }

    void Inertia::read(const std::array<double, 4>& root)
    {
        if (!mKnown)
        {
            mWas = root;
            mKnown = true;
        }
        for (std::size_t k = 0; k < 3; ++k)
            mWay[k] = root[k] - mWas[k];
        mWay[3] = shortWay(root[3] - mWas[3]);
        const double w = mSettings.mWorld;
        mTeleported = mWay[0] * mWay[0] + mWay[1] * mWay[1] + mWay[2] * mWay[2]
                > mSettings.mTeleportDistance * mSettings.mTeleportDistance
            || std::abs(mWay[3]) > mSettings.mTeleportAngle;
        const double around = mTeleported ? 1 : 1 - mSettings.mAngular;
        mCos = std::cos(around * mWay[3]);
        mSin = std::sin(around * mWay[3]);
        if (mTeleported)
            mFelt = {};
        else
        {
            double far = 0;
            for (std::size_t k = 0; k < 3; ++k)
            {
                const double more = (w * mWay[k]) / sStep - mFelt[k];
                far += more * more;
            }
            const double most = mSettings.mMostAcceleration * sStep;
            const double share = far > most * most ? most / std::sqrt(far) : 1;
            for (std::size_t k = 0; k < 3; ++k)
                mFelt[k] = mFelt[k] + share * ((w * mWay[k]) / sStep - mFelt[k]);
        }
        mMove = { mWas[0] + mWay[0] - mFelt[0] * sStep, mWay[1] - mFelt[1] * sStep, mWas[2] + mWay[2] - mFelt[2] * sStep };
        mPivot = { mWas[0], mWas[2] };
        mWas = root;
    }

    void Inertia::rebase(const std::array<double, 3>& way)
    {
        for (std::size_t k = 0; k < 3; ++k)
            mWas[k] += way[k];
    }

    void Inertia::move(float* p) const
    {
        const double x = p[0] - mPivot[0], z = p[2] - mPivot[1];
        p[0] = f(mCos * x + mSin * z + mMove[0]);
        p[1] = f(p[1] + mMove[1]);
        p[2] = f(mCos * z - mSin * x + mMove[2]);
    }

    void Inertia::shiftBodies(Bodies& bodies) const
    {
        for (std::size_t o = 0; o < bodies.mBefore.size(); o += 4)
            move(&bodies.mBefore[o]);
    }

    void Inertia::shift(Particles& data) const
    {
        const double drag = 1 - std::exp(-mSettings.mCentrifugalDrag * std::abs(mWay[3]));
        const double spin = mWay[3] / sStep, vx = mWay[0] / sStep, vy = mWay[1] / sStep, vz = mWay[2] / sStep;
        for (std::size_t k = 0; k < data.mPos.size(); k += 3)
        {
            float* const vel = &data.mVel[k];
            move(&data.mPos[k]);
            move(&data.mAnchor[k]);
            if (mTeleported)
            {
                vel[0] = vel[1] = vel[2] = 0;
                continue;
            }
            const double x = vel[0], z = vel[2];
            vel[0] = f(mCos * x + mSin * z);
            vel[2] = f(mCos * z - mSin * x);
            if (drag == 0 || data.mInvMass[k / 3] == 0)
                continue;
            const double rx = data.mPos[k] - mWas[0], rz = data.mPos[k + 2] - mWas[2];
            vel[0] = f(vel[0] + drag * (vx + spin * rz - vel[0]));
            vel[1] = f(vel[1] + drag * (vy - vel[1]));
            vel[2] = f(vel[2] + drag * (vz - spin * rx - vel[2]));
        }
    }

    // ---- self contact

    SelfContact::SelfContact(const Document& document)
        : mRest(document.mRest)
        , mJoined(document.particles() * document.particles())
        , mOrder(document.particles())
    {
        const std::size_t count = document.particles();
        const std::vector<std::uint32_t>& triangles = document.mTriangles;
        std::iota(mOrder.begin(), mOrder.end(), 0u);
        double sum = 0;
        for (std::size_t t = 0; t < triangles.size(); t += 3)
            for (std::size_t a = 0; a < 3; ++a)
            {
                for (std::size_t b = 0; b < 3; ++b)
                    mJoined[triangles[t + a] * count + triangles[t + b]] = 1;
                const std::size_t k = triangles[t + a] * std::size_t{ 3 }, l = triangles[t + (a + 1) % 3] * std::size_t{ 3 };
                const double x = d(mRest[l]) - mRest[k], y = d(mRest[l + 1]) - mRest[k + 1],
                             z = d(mRest[l + 2]) - mRest[k + 2];
                sum += std::sqrt(x * x + y * y + z * z);
            }
        mMost = std::min(document.mSettings.mSelfDistance, sum / static_cast<double>(triangles.size()));
    }

    void SelfContact::find(const Particles& data)
    {
        const std::vector<float>& pos = data.mPos;
        const std::size_t count = mOrder.size();
        sort(pos);
        const double high = mMost + sSelfReach;
        mPairs.clear();
        for (std::size_t a = 0; a < count; ++a)
        {
            const std::uint32_t i = mOrder[a], k = i * 3;
            const double x = pos[k], y = pos[k + 1], z = pos[k + 2], w = data.mInvMass[i];
            for (std::size_t b = a + 1; b < count; ++b)
            {
                const std::uint32_t j = mOrder[b], l = j * 3;
                const double dy = pos[l + 1] - y;
                if (dy >= high)
                    break;
                const double dx = pos[l] - x, dz = pos[l + 2] - z, far = dx * dx + dy * dy + dz * dz;
                if (far >= high * high || w + data.mInvMass[j] == 0 || mJoined[i * count + j] == 1)
                    continue;
                const double rx = d(mRest[l]) - mRest[k], ry = d(mRest[l + 1]) - mRest[k + 1],
                             rz = d(mRest[l + 2]) - mRest[k + 2];
                const double least = std::min(mMost, sSelfShare * std::sqrt(rx * rx + ry * ry + rz * rz));
                if (far >= (least + sSelfReach) * (least + sSelfReach))
                    continue;
                mPairs.push_back({ k, l, f(least) });
            }
        }
    }

    void SelfContact::apply(Particles& data) const
    {
        for (const Pair& pair : mPairs)
        {
            float* const a = &data.mPos[pair.mA];
            float* const b = &data.mPos[pair.mB];
            const double least = pair.mKeep;
            const double x = d(b[0]) - a[0], y = d(b[1]) - a[1], z = d(b[2]) - a[2];
            const double far = x * x + y * y + z * z;
            if (far >= least * least || far < 1e-10)
                continue;
            const double wi = data.mInvMass[pair.mA / 3], wj = data.mInvMass[pair.mB / 3];
            const double push = (least / std::sqrt(far) - 1) / (wi + wj);
            a[0] = f(a[0] - wi * push * x);
            a[1] = f(a[1] - wi * push * y);
            a[2] = f(a[2] - wi * push * z);
            b[0] = f(b[0] + wj * push * x);
            b[1] = f(b[1] + wj * push * y);
            b[2] = f(b[2] + wj * push * z);
        }
    }

    void SelfContact::sort(const std::vector<float>& pos)
    {
        // By height, from the order of the step before. The number decides between equal heights.
        for (std::size_t a = 1; a < mOrder.size(); ++a)
        {
            const std::uint32_t i = mOrder[a];
            const float y = pos[i * 3 + 1];
            std::size_t b = a;
            for (; b > 0; --b)
            {
                const std::uint32_t j = mOrder[b - 1];
                const float other = pos[j * 3 + 1];
                if (other < y || (other == y && j < i))
                    break;
                mOrder[b] = j;
            }
            mOrder[b] = i;
        }
    }

    // ---- solver

    Solver::Solver(const Document& document)
        : mDocument(document)
        , mHit(document.particles())
        , mSelf(document)
    {
        const std::size_t count = document.particles();
        const Material& material = document.mMaterial;
        mData.mPos = document.mRest;
        mData.mPrev = document.mRest;
        mData.mAnchor = document.mRest;
        mData.mAnchorPrev = document.mRest;
        mData.mAnchorNormal.resize(count * 3);
        mData.mVel.resize(count * 3);
        mData.mNear.resize(count);
        mData.mInvMass.resize(count);
        for (std::size_t i = 0; i < count; ++i)
        {
            if (document.mFreedom[i] > 0)
                mData.mInvMass[i] = f(1 / (document.mArea[i] * material.mDensity));
            if (document.mFreedom[i] > 0 && document.mMaxDistance[i] < std::numeric_limits<float>::infinity())
                mTied.push_back(static_cast<std::uint32_t>(i));
        }
        std::size_t longest = 0;
        for (const Block& block : document.mBlocks)
        {
            Work work;
            switch (block.mKind)
            {
                case Kind::Stretch:
                    work.mCompliance = material.mStretchCompliance;
                    break;
                case Kind::Shear:
                    work.mCompliance = material.mShearCompliance;
                    break;
                case Kind::Bend:
                    work.mCompliance = material.mBendingCompliance;
                    break;
                case Kind::Tether:
                    break;
            }
            for (const std::uint32_t i : block.mIndex)
                work.mPlaces.push_back(i * 3);
            for (std::size_t c = 0; c < block.count(); ++c)
            {
                work.mTerms.push_back(block.mRest[c]);
                work.mTerms.push_back(block.mScale[c]);
                for (std::size_t e = 0; e < block.mArity; ++e)
                    work.mTerms.push_back(mData.mInvMass[block.mIndex[c * block.mArity + e]]);
                for (std::size_t e = 0; e < block.mArity && !block.mWeights.empty(); ++e)
                    work.mTerms.push_back(block.mWeights[c * 4 + e]);
            }
            work.mLambda.resize(block.count());
            for (std::size_t c = 1; c < block.mChains.size(); ++c)
                longest = std::max<std::size_t>(longest, block.mChains[c] - block.mChains[c - 1]);
            mWork.push_back(std::move(work));
        }
        mLine.resize(longest * 5);
    }

    void Solver::reset(const std::vector<float>& places)
    {
        mData.mPos = places;
        mData.mPrev = places;
        std::fill(mData.mVel.begin(), mData.mVel.end(), 0.f);
    }

    void Solver::step(Air& air, const Bodies& bodies)
    {
        const Settings& settings = mDocument.mSettings;
        const std::vector<Block>& blocks = mDocument.mBlocks;
        mSmooth = { settings.mMargin, 0, 0, mGround, 0 };
        mRules = { settings.mMargin, mDocument.mMaterial.mStaticFriction, mDocument.mMaterial.mKineticFriction, mGround,
            settings.mGroundFriction };
        mContacts.findNear(mData, mDocument.mMask, bodies, settings.mMargin);
        const bool itself = settings.mSelfDistance > 0;
        if (itself)
            mSelf.find(mData);
        const double h = sStep / settings.mSubSteps;
        for (Work& work : mWork)
            work.mSoft = work.mCompliance / (h * h);
        // With one round only the threads are solved twice in a sub-step: the others start from 0.
        mAgain = settings.mPasses > 1;
        const auto threads = [&] {
            for (std::size_t b = 0; b < blocks.size(); ++b)
                if (!blocks[b].mChains.empty())
                    chains(b, false);
        };
        for (int s = 1; s <= settings.mSubSteps; ++s)
        {
            air.apply(mData, mDocument.mMaterial, h);
            predict(s);
            for (std::size_t b = 0; b < blocks.size(); ++b)
                if (mAgain || !blocks[b].mChains.empty())
                    std::fill(mWork[b].mLambda.begin(), mWork[b].mLambda.end(), 0.f);
            for (int k = 0; k < settings.mPasses; ++k)
            {
                // Before the threads: it gives the shape, and they have the last word on the length.
                if (!mTied.empty())
                    limit(s);
                if (itself)
                    mSelf.apply(mData);
                for (std::size_t b = 0; b < blocks.size(); ++b)
                    solve(b);
                for (int r = 1; r < settings.mThreadRounds; ++r)
                    threads();
            }
            for (int r = 0; r < settings.mContactRounds; ++r)
            {
                std::fill(mHit.begin(), mHit.end(), std::uint8_t{ 0 });
                mContacts.collide(mData, bodies, mSmooth, s, settings.mSubSteps, &mHit, false);
                threads();
            }
            for (int r = 0; settings.mContactRounds > 0 && r < settings.mTouchedRounds; ++r)
            {
                mContacts.collide(mData, bodies, mSmooth, s, settings.mSubSteps, &mHit, true);
                for (std::size_t b = 0; b < blocks.size(); ++b)
                    if (!blocks[b].mChains.empty())
                        chains(b, true);
            }
            mContacts.collide(mData, bodies, mRules, s, settings.mSubSteps, nullptr, settings.mContactRounds > 0);
            follow(bodies, s);
            velocities(h);
        }
    }

    void Solver::clear(const Bodies& bodies)
    {
        const double margin = mDocument.mSettings.mMargin;
        mContacts.findNear(mData, mDocument.mMask, bodies, margin);
        mSmooth = { margin, 0, 0, mGround, 0 };
        mContacts.collide(mData, bodies, mSmooth, 1, 1, nullptr, false);
    }

    /// Every particle comes back to the one above it, from the held edge down, so that a push out of an arm is not left
    /// in a single piece of thread. The way back gives no speed.
    void Solver::follow(const Bodies& bodies, int turn)
    {
        const double floor = mSmooth.mGround + mSmooth.mMargin;
        // The threads that hang are the last of the constraints, each stored from its upper end.
        const Block& block = mDocument.mBlocks.back();
        if (block.mChains.empty())
            return;
        const std::vector<std::uint32_t>& places = mWork.back().mPlaces;
        for (int r = 0; r < mDocument.mSettings.mFollowRounds; ++r)
        {
            bool again = false;
            std::fill(mHit.begin(), mHit.end(), std::uint8_t{ 0 });
            for (std::size_t c = 0; c < block.count(); ++c)
            {
                const std::size_t j = places[c * 2 + 1], b = j / 3;
                if (mData.mInvMass[b] == 0)
                    continue;
                const float* const from = &mData.mPos[places[c * 2]];
                float* const pos = &mData.mPos[j];
                const double x = d(pos[0]) - from[0], y = d(pos[1]) - from[1], z = d(pos[2]) - from[2];
                const double far = x * x + y * y + z * z, most = sTaut * block.mRest[c];
                if (far <= most * most)
                    continue;
                const std::uint32_t near = mData.mNear[b];
                const double back
                    = std::max(-0.5, (r == 0 || near == 0 ? 1 : sFurther) * (most / std::sqrt(far) - 1));
                float* const prev = &mData.mPrev[j];
                pos[0] = f(pos[0] + back * x);
                pos[1] = f(pos[1] + back * y);
                pos[2] = f(pos[2] + back * z);
                prev[0] = f(prev[0] + back * x);
                prev[1] = f(prev[1] + back * y);
                prev[2] = f(prev[2] + back * z);
                if (near == 0 && pos[1] >= floor)
                    continue;
                mHit[b] = 1;
                again = true;
            }
            // No body can push any of them: every thread is as long as it should be.
            if (!again)
                return;
            mContacts.collide(mData, bodies, mSmooth, turn, mDocument.mSettings.mSubSteps, &mHit, true);
        }
    }

    void Solver::solve(std::size_t block)
    {
        if (mDocument.mBlocks[block].mKind == Kind::Bend)
            bend(block);
        else if (!mDocument.mBlocks[block].mChains.empty())
            chains(block, false);
        else
            distance(block);
    }

    void Solver::predict(int turn)
    {
        const int subSteps = mDocument.mSettings.mSubSteps;
        const double u = static_cast<double>(turn) / subSteps, h = sStep / subSteps;
        const double keep = std::exp(-mDocument.mMaterial.mDamping * h);
        const double fall = mDocument.mSettings.mGravity * h;
        mData.mPrev = mData.mPos;
        for (std::size_t i = 0, k = 0; i < mData.mInvMass.size(); ++i, k += 3)
        {
            float* const pos = &mData.mPos[k];
            if (mData.mInvMass[i] == 0)
            {
                for (std::size_t n = 0; n < 3; ++n)
                    pos[n] = f(mData.mAnchorPrev[k + n] + u * (d(mData.mAnchor[k + n]) - mData.mAnchorPrev[k + n]));
                continue;
            }
            float* const vel = &mData.mVel[k];
            vel[0] = f(vel[0] * keep);
            vel[1] = f((vel[1] - fall) * keep);
            vel[2] = f(vel[2] * keep);
            pos[0] = f(pos[0] + h * vel[0]);
            pos[1] = f(pos[1] + h * vel[1]);
            pos[2] = f(pos[2] + h * vel[2]);
        }
    }

    /// Keeps what hangs from the shoulders near the place the body gives it, and out of the back.
    void Solver::limit(int turn)
    {
        const double u = static_cast<double>(turn) / mDocument.mSettings.mSubSteps;
        for (const std::uint32_t i : mTied)
        {
            const std::size_t k = i * std::size_t{ 3 };
            float* const pos = &mData.mPos[k];
            const float* const anchor = &mData.mAnchor[k];
            const float* const before = &mData.mAnchorPrev[k];
            const float* const normal = &mData.mAnchorNormal[k];
            const double ax = before[0] + u * (d(anchor[0]) - before[0]), ay = before[1] + u * (d(anchor[1]) - before[1]),
                         az = before[2] + u * (d(anchor[2]) - before[2]);
            const double far = mDocument.mMaxDistance[i];
            double x = pos[0] - ax, y = pos[1] - ay, z = pos[2] - az;
            const double l = std::sqrt(x * x + y * y + z * z);
            if (l > far)
            {
                const double m = far / l;
                x *= m;
                y *= m;
                z *= m;
            }
            // From the middle of the ball.
            const double deep = sBall + mDocument.mBackstop[i];
            const double nx = normal[0], ny = normal[1], nz = normal[2];
            const double bx = x + deep * nx, by = y + deep * ny, bz = z + deep * nz;
            const double r = std::sqrt(bx * bx + by * by + bz * bz);
            if (r < sBall && r > 1e-6)
            {
                const double out = (sBall - r) / r;
                x += out * bx;
                y += out * by;
                z += out * bz;
            }
            pos[0] = f(ax + x);
            pos[1] = f(ay + y);
            pos[2] = f(az + z);
        }
    }

    void Solver::velocities(double h)
    {
        const double most = mDocument.mSettings.mMaxSpeed;
        for (std::size_t k = 0; k < mData.mPos.size(); k += 3)
        {
            const double x = (d(mData.mPos[k]) - mData.mPrev[k]) / h, y = (d(mData.mPos[k + 1]) - mData.mPrev[k + 1]) / h,
                         z = (d(mData.mPos[k + 2]) - mData.mPrev[k + 2]) / h;
            const double l = std::sqrt(x * x + y * y + z * z);
            const double m = l > most ? most / l : 1;
            mData.mVel[k] = f(x * m);
            mData.mVel[k + 1] = f(y * m);
            mData.mVel[k + 2] = f(z * m);
        }
    }

    void Solver::distance(std::size_t block)
    {
        Work& work = mWork[block];
        const bool oneSided = mDocument.mBlocks[block].mOneSided;
        for (std::size_t c = 0; c < work.mLambda.size(); ++c)
        {
            const float* const terms = &work.mTerms[c * sPair];
            const double wa = terms[2], wb = terms[3];
            const double w = wa + wb;
            if (w == 0)
                continue;
            float* const a = &mData.mPos[work.mPlaces[c * 2]];
            float* const b = &mData.mPos[work.mPlaces[c * 2 + 1]];
            const double x = d(b[0]) - a[0], y = d(b[1]) - a[1], z = d(b[2]) - a[2];
            const double square = x * x + y * y + z * z, own = terms[0];
            // Most tethers hang loose: shorter by more than any rounding, no root to take.
            if (oneSided && square < own * own * 0.999999)
                continue;
            const double l = std::sqrt(square);
            const double off = l - own;
            if (l < 1e-9 || (oneSided && off <= 0))
                continue;
            const double alpha = work.mSoft * terms[1], was = mAgain ? d(work.mLambda[c]) : 0;
            const double more = (-off - alpha * was) / (w + alpha);
            if (mAgain)
                work.mLambda[c] = f(was + more);
            const double ka = (-more * wa) / l, kb = (more * wb) / l;
            a[0] = f(a[0] + ka * x);
            a[1] = f(a[1] + ka * y);
            a[2] = f(a[2] + ka * z);
            b[0] = f(b[0] + kb * x);
            b[1] = f(b[1] + kb * y);
            b[2] = f(b[2] + kb * z);
        }
    }

    /// Every thread is solved whole: its pieces touch only their neighbours, so the system has three diagonals and two
    /// sweeps solve it. `touched`: only threads with a particle that a body has pushed.
    void Solver::chains(std::size_t block, bool touched)
    {
        const std::vector<std::uint32_t>& starts = mDocument.mBlocks[block].mChains;
        Work& work = mWork[block];
        std::vector<float>& pos = mData.mPos;
        const std::vector<std::uint32_t>& places = work.mPlaces;
        for (std::size_t t = 0; t + 1 < starts.size(); ++t)
        {
            const std::size_t from = starts[t], to = starts[t + 1];
            if (touched)
            {
                bool any = mHit[places[from * 2] / 3] != 0;
                for (std::size_t c = from; c < to && !any; ++c)
                    any = mHit[places[c * 2 + 1] / 3] != 0;
                if (!any)
                    continue;
            }
            // Before the first piece there is none: a way of 0 shares nothing with it.
            double px = 0, py = 0, pz = 0, pivot = 0, value = 0;
            const std::size_t first = places[from * 2];
            double ax = pos[first], ay = pos[first + 1], az = pos[first + 2];
            for (std::size_t c = from; c < to; ++c)
            {
                double* const line = &mLine[(c - from) * 5];
                const float* const terms = &work.mTerms[c * sPair];
                const std::size_t j = places[c * 2 + 1];
                const double bx = pos[j], by = pos[j + 1], bz = pos[j + 2];
                double x = bx - ax, y = by - ay, z = bz - az;
                double l = std::sqrt(x * x + y * y + z * z);
                if (l == 0)
                    l = 1e-9;
                x /= l;
                y /= l;
                z /= l;
                const double alpha = work.mSoft * terms[1], wi = terms[2], both = wi + terms[3];
                // Shared with the piece before, through the particle between them.
                const double shared = -wi * (x * px + y * py + z * pz);
                const double share = shared * pivot;
                // Two held ends leave nothing to solve.
                pivot = both == 0 ? 0 : 1 / (both + alpha - shared * share);
                value = (terms[0] - l - alpha * work.mLambda[c] - shared * value) * pivot;
                line[0] = x;
                line[1] = y;
                line[2] = z;
                line[3] = value;
                line[4] = share;
                px = x;
                py = y;
                pz = z;
                ax = bx;
                ay = by;
                az = bz;
            }
            // Each particle moves once, by the piece before it less the piece after.
            double more = 0, share = 0;
            px = py = pz = 0;
            for (std::size_t c = to; c-- > from;)
            {
                const double* const line = &mLine[(c - from) * 5];
                more = line[3] - share * more;
                share = line[4];
                work.mLambda[c] = f(work.mLambda[c] + more);
                const double x = line[0] * more, y = line[1] * more, z = line[2] * more;
                const std::size_t j = places[c * 2 + 1];
                const double w = work.mTerms[c * sPair + 3];
                pos[j] = f(pos[j] + w * (x - px));
                pos[j + 1] = f(pos[j + 1] + w * (y - py));
                pos[j + 2] = f(pos[j + 2] + w * (z - pz));
                px = x;
                py = y;
                pz = z;
            }
            const double w = work.mTerms[from * sPair + 2];
            pos[first] = f(pos[first] + w * (0 - px));
            pos[first + 1] = f(pos[first + 1] + w * (0 - py));
            pos[first + 2] = f(pos[first + 2] + w * (0 - pz));
        }
    }

    void Solver::bend(std::size_t block)
    {
        Work& work = mWork[block];
        for (std::size_t c = 0; c < work.mLambda.size(); ++c)
        {
            const float* const terms = &work.mTerms[c * sHinge];
            const double ka = terms[6], kb = terms[7], kd = terms[8], ke = terms[9];
            const double wa = terms[2] * ka, wb = terms[3] * kb, wd = terms[4] * kd, we = terms[5] * ke;
            const double w = wa * ka + wb * kb + wd * kd + we * ke;
            if (w == 0)
                continue;
            float* const i = &mData.mPos[work.mPlaces[c * 4]];
            float* const j = &mData.mPos[work.mPlaces[c * 4 + 1]];
            float* const k = &mData.mPos[work.mPlaces[c * 4 + 2]];
            float* const l = &mData.mPos[work.mPlaces[c * 4 + 3]];
            const double x = ka * i[0] + kb * j[0] + kd * k[0] + ke * l[0];
            const double y = ka * i[1] + kb * j[1] + kd * k[1] + ke * l[1];
            const double z = ka * i[2] + kb * j[2] + kd * k[2] + ke * l[2];
            const double bow = std::sqrt(x * x + y * y + z * z);
            if (bow < 1e-9)
                continue;
            const double kept = terms[0];
            double fold = bow;
            if (kept != 0)
            {
                const double ux = d(j[0]) - i[0], uy = d(j[1]) - i[1], uz = d(j[2]) - i[2];
                const double vx = d(k[0]) - i[0], vy = d(k[1]) - i[1], vz = d(k[2]) - i[2];
                if (x * (uy * vz - uz * vy) + y * (uz * vx - ux * vz) + z * (ux * vy - uy * vx) < 0)
                    fold = -bow;
            }
            const double alpha = work.mSoft * terms[1], was = mAgain ? d(work.mLambda[c]) : 0;
            const double more = (kept - fold - alpha * was) / (w + alpha);
            if (mAgain)
                work.mLambda[c] = f(was + more);
            const double m = more / fold;
            const std::pair<float*, double> ways[]{ { i, m * wa }, { j, m * wb }, { k, m * wd }, { l, m * we } };
            for (const auto& [p, by] : ways)
            {
                p[0] = f(p[0] + by * x);
                p[1] = f(p[1] + by * y);
                p[2] = f(p[2] + by * z);
            }
        }
    }

    double Solver::longestThread() const
    {
        double most = 0;
        for (const Block& block : mDocument.mBlocks)
            for (std::size_t c = 0; block.mKind == Kind::Stretch && c < block.count(); ++c)
            {
                const std::size_t a = block.mIndex[c * 2], b = block.mIndex[c * 2 + 1];
                if (mData.mInvMass[a] + mData.mInvMass[b] == 0)
                    continue;
                const double x = d(mData.mPos[b * 3]) - mData.mPos[a * 3],
                             y = d(mData.mPos[b * 3 + 1]) - mData.mPos[a * 3 + 1],
                             z = d(mData.mPos[b * 3 + 2]) - mData.mPos[a * 3 + 2];
                most = std::max(most, std::sqrt(x * x + y * y + z * z) / block.mRest[c]);
            }
        return most;
    }

    // ---- seen mesh

    Surface::Surface(const Document& document)
        : mPosition(document.vertices() * 3)
        , mTouch(document.vertices())
        , mDocument(document)
        , mThreads(std::size_t{ document.mWide } * document.mRows * 3)
        , mNormal(document.vertices() * 3)
        , mSide(document.vertices() * 3)
        , mCalm(document.particles())
    {
    }

    void Surface::update(const std::vector<float>& particles, const std::vector<std::uint32_t>& near,
        const Bodies& bodies, Contacts& contacts, double to)
    {
        bend(particles);
        axes();
        calm(particles);
        lay();
        const std::size_t columns = mDocument.mColumns, deep = mDocument.mDeep;
        for (std::size_t c = 0, i = 0; c < mDocument.mWide; ++c)
        {
            const std::size_t left = mDocument.mColumnOf[c * 4 + 1], right = mDocument.mColumnOf[c * 4 + 2];
            for (std::size_t r = 0; r < deep; ++r, ++i)
            {
                const std::size_t up = mDocument.mRowOf[i * 4 + 1] * columns, low = mDocument.mRowOf[i * 4 + 2] * columns;
                mTouch[i] = near[up + left] | near[up + right] | near[low + left] | near[low + right];
            }
        }
        contacts.uncover(mPosition, mTouch, mDocument.mLoose, bodies, sSkin, to);
    }

    /// The smooth surface. First across, for the few simulated rows, then down each thread.
    void Surface::bend(const std::vector<float>& p)
    {
        const std::size_t columns = mDocument.mColumns, rows = mDocument.mRows, deep = mDocument.mDeep;
        for (std::size_t c = 0, o = 0; c < mDocument.mWide; ++c)
        {
            const std::uint32_t* const of = &mDocument.mColumnOf[c * 4];
            const float* const s = &mDocument.mColumnShare[c * 4];
            for (std::size_t r = 0; r < rows; ++r, o += 3)
            {
                const std::size_t row = r * columns;
                const float* const i = &p[(row + of[0]) * 3];
                const float* const j = &p[(row + of[1]) * 3];
                const float* const l = &p[(row + of[2]) * 3];
                const float* const m = &p[(row + of[3]) * 3];
                for (std::size_t n = 0; n < 3; ++n)
                    mThreads[o + n] = f(d(s[0]) * i[n] + d(s[1]) * j[n] + d(s[2]) * l[n] + d(s[3]) * m[n]);
            }
        }
        for (std::size_t c = 0, v = 0; c < mDocument.mWide; ++c)
        {
            const float* const thread = &mThreads[c * rows * 3];
            for (std::size_t r = 0; r < deep; ++r, ++v)
            {
                const std::uint32_t* const of = &mDocument.mRowOf[v * 4];
                const float* const s = &mDocument.mRowShare[v * 4];
                const float* const i = thread + of[0] * std::size_t{ 3 };
                const float* const j = thread + of[1] * std::size_t{ 3 };
                const float* const l = thread + of[2] * std::size_t{ 3 };
                const float* const m = thread + of[3] * std::size_t{ 3 };
                for (std::size_t n = 0; n < 3; ++n)
                    mPosition[v * 3 + n] = f(d(s[0]) * i[n] + d(s[1]) * j[n] + d(s[2]) * l[n] + d(s[3]) * m[n]);
            }
        }
    }

    /// Normal and side of the mesh as it lies now, from the neighbours of each vertex.
    void Surface::axes()
    {
        const std::size_t wide = mDocument.mWide, deep = mDocument.mDeep;
        for (std::size_t c = 0, k = 0; c < wide; ++c)
            for (std::size_t r = 0; r < deep; ++r, k += 3)
            {
                const float* const left = &mPosition[c > 0 ? k - deep * 3 : k];
                const float* const right = &mPosition[c + 1 < wide ? k + deep * 3 : k];
                const float* const up = &mPosition[r > 0 ? k - 3 : k];
                const float* const low = &mPosition[r + 1 < deep ? k + 3 : k];
                const double ax = d(right[0]) - left[0], ay = d(right[1]) - left[1], az = d(right[2]) - left[2];
                const double dx = d(low[0]) - up[0], dy = d(low[1]) - up[1], dz = d(low[2]) - up[2];
                const double nx = dy * az - dz * ay, ny = dz * ax - dx * az, nz = dx * ay - dy * ax;
                // Two vertices in one place, at a corner of the model: the axes of the one before.
                if (k > 0 && nx * nx + ny * ny + nz * nz < 1e-12)
                {
                    for (std::size_t n = k; n < k + 3; ++n)
                    {
                        mNormal[n] = mNormal[n - 3];
                        mSide[n] = mSide[n - 3];
                    }
                    continue;
                }
                const double n = 1 / orOne(std::sqrt(nx * nx + ny * ny + nz * nz)),
                             s = 1 / orOne(std::sqrt(ax * ax + ay * ay + az * az));
                mNormal[k] = f(nx * n);
                mNormal[k + 1] = f(ny * n);
                mNormal[k + 2] = f(nz * n);
                mSide[k] = f(ax * s);
                mSide[k + 1] = f(ay * s);
                mSide[k + 2] = f(az * s);
            }
        // The first vertex has none before it: the axes of the next.
        if (d(mNormal[0]) * mNormal[0] + d(mNormal[1]) * mNormal[1] + d(mNormal[2]) * mNormal[2] < 0.5)
            for (std::size_t n = 0; n < 3; ++n)
            {
                mNormal[n] = mNormal[n + 3];
                mSide[n] = mSide[n + 3];
            }
    }

    /// Share of the modelled folds that stand: where the cloth folds, its neighbours come closer than they were cut.
    void Surface::calm(const std::vector<float>& p)
    {
        const std::size_t columns = mDocument.mColumns, rows = mDocument.mRows;
        const auto length = [&](std::size_t a, std::size_t b) {
            const double x = d(p[b]) - p[a], y = d(p[b + 1]) - p[a + 1], z = d(p[b + 2]) - p[a + 2];
            return std::sqrt(x * x + y * y + z * z);
        };
        for (std::size_t r = 0, i = 0; r < rows; ++r)
            for (std::size_t c = 0; c < columns; ++c, ++i)
            {
                const std::size_t k = i * 3;
                const double across = length(c > 0 ? k - 3 : k, c + 1 < columns ? k + 3 : k);
                const double along = length(r > 0 ? k - columns * 3 : k, r + 1 < rows ? k + columns * 3 : k);
                mCalm[i] = f(std::min(1.0,
                    std::max(0.0,
                        (std::min(across / mDocument.mOpen[i * 2], along / mDocument.mOpen[i * 2 + 1]) - sClosed)
                            / (sOpen - sClosed))));
            }
    }

    /// Puts the modelled folds on the smooth surface.
    void Surface::lay()
    {
        const std::size_t columns = mDocument.mColumns, deep = mDocument.mDeep;
        for (std::size_t c = 0, i = 0; c < mDocument.mWide; ++c)
        {
            const std::size_t left = mDocument.mColumnOf[c * 4 + 1], right = mDocument.mColumnOf[c * 4 + 2];
            const double u = mDocument.mAcross[c] - static_cast<double>(left);
            for (std::size_t r = 0; r < deep; ++r, ++i)
            {
                const std::size_t k = i * 3;
                const std::size_t up = mDocument.mRowOf[i * 4 + 1], low = mDocument.mRowOf[i * 4 + 2] * columns,
                                  top = up * columns;
                const double v = mDocument.mDown[i] - static_cast<double>(up);
                const double most = (1 - v) * ((1 - u) * mCalm[top + left] + u * mCalm[top + right])
                    + v * ((1 - u) * mCalm[low + left] + u * mCalm[low + right]);
                const double sx = mSide[k], sy = mSide[k + 1], sz = mSide[k + 2];
                const double nx = mNormal[k], ny = mNormal[k + 1], nz = mNormal[k + 2];
                const double a = most * mDocument.mFold[k], b = most * mDocument.mFold[k + 1],
                             e = most * mDocument.mFold[k + 2];
                float* const p = &mPosition[k];
                p[0] = f(p[0] + a * sx + b * (ny * sz - nz * sy) + e * nx);
                p[1] = f(p[1] + a * sy + b * (nz * sx - nx * sz) + e * ny);
                p[2] = f(p[2] + a * sz + b * (nx * sy - ny * sx) + e * nz);
            }
        }
    }

    // ---- bones

    Bones::Bones(const Document& document)
        : mDocument(document)
        , mBody(document.mBodyBones.size())
        , mMiddle(document.bones() * 3)
        , mNow(document.bones() * sMatrix)
        , mSum(document.bones() * sSums)
        , mAll((mBody + document.bones()) * sMatrix)
    {
        const std::size_t some = (document.vertices() + sSparse - 1) / sSparse;
        mPut.resize(some * 3);
        mOut.resize(some * 3);
        mTouch.resize(some);
        for (std::size_t i = 0; i < some; ++i)
            mLoose.push_back(document.mLoose[i * sSparse]);
    }

    void Bones::update(const Surface& surface, const std::vector<double>& pose, const Bodies& bodies,
        Contacts& contacts, double to)
    {
        lay(surface.mPosition);
        const std::size_t own = mBody * sMatrix;
        std::copy_n(pose.begin(), own, mAll.begin());
        for (std::size_t m = 0; m < mNow.size(); m += sMatrix)
            for (std::size_t r = m; r < m + sMatrix; r += 4)
            {
                // Now times the turn back from the cut: its rows are the columns of the cut.
                double way = mNow[r + 3];
                for (std::size_t c = 0; c < 3; ++c)
                {
                    const float* const cut = &mDocument.mBoneCut[m + c * 4];
                    const double t = d(mNow[r]) * cut[0] + d(mNow[r + 1]) * cut[1] + d(mNow[r + 2]) * cut[2];
                    mAll[own + r + c] = t;
                    way -= t * cut[3];
                }
                mAll[own + r + 3] = way;
            }
        turn(surface.mPosition);
        for (int n = 0; n < sPlaces; ++n)
            shift(surface.mPosition);
        for (int n = 0; n < sClears; ++n)
            clear(surface, bodies, contacts, to);
    }

    /// Every bone lies in the middle of the cloth around it, along the thread and across.
    void Bones::lay(const std::vector<float>& p)
    {
        const std::size_t across = mDocument.mBonesAcross, down = mDocument.mBonesDown;
        for (std::size_t b = 0; b < across * down; ++b)
        {
            double x = 0, y = 0, z = 0;
            const std::size_t start = mDocument.mBoneStart[b], end = mDocument.mBoneStart[b + 1];
            for (std::size_t n = start; n < end; ++n)
            {
                const float* const at = &p[mDocument.mBoneNear[n] * std::size_t{ 3 }];
                x += at[0];
                y += at[1];
                z += at[2];
            }
            const double part = 1 / static_cast<double>(end - start);
            mMiddle[b * 3] = f(x * part);
            mMiddle[b * 3 + 1] = f(y * part);
            mMiddle[b * 3 + 2] = f(z * part);
        }
        for (std::size_t r = 0, b = 0; r < down; ++r)
            for (std::size_t c = 0; c < across; ++c, ++b)
            {
                const float* const up = &mMiddle[(r > 0 ? b - across : b) * 3];
                const float* const low = &mMiddle[(r + 1 < down ? b + across : b) * 3];
                const float* const left = &mMiddle[(c > 0 ? b - 1 : b) * 3];
                const float* const right = &mMiddle[(c + 1 < across ? b + 1 : b) * 3];
                double zx = d(low[0]) - up[0], zy = d(low[1]) - up[1], zz = d(low[2]) - up[2];
                const double zl = 1 / orOne(std::sqrt(zx * zx + zy * zy + zz * zz));
                zx *= zl;
                zy *= zl;
                zz *= zl;
                double xx = d(right[0]) - left[0], xy = d(right[1]) - left[1], xz = d(right[2]) - left[2];
                const double along = xx * zx + xy * zy + xz * zz;
                xx -= along * zx;
                xy -= along * zy;
                xz -= along * zz;
                const double xl = 1 / orOne(std::sqrt(xx * xx + xy * xy + xz * xz));
                xx *= xl;
                xy *= xl;
                xz *= xl;
                float* const out = &mNow[b * sMatrix];
                const float* const middle = &mMiddle[b * 3];
                out[0] = f(xx);
                out[1] = f(zy * xz - zz * xy);
                out[2] = f(zx);
                out[3] = middle[0];
                out[4] = f(xy);
                out[5] = f(zz * xx - zx * xz);
                out[6] = f(zy);
                out[7] = middle[1];
                out[8] = f(xz);
                out[9] = f(zx * xy - zy * xx);
                out[10] = f(zz);
                out[11] = middle[2];
            }
    }

    /// The turn of every bone that brings the cut cloth nearest to the cloth of now, for the vertices that hang on it.
    void Bones::turn(const std::vector<float>& now)
    {
        const std::vector<float>& rest = mDocument.mSeenRest;
        std::fill(mSum.begin(), mSum.end(), 0.0);
        const auto each = [&](auto&& visit) {
            for (std::size_t v = 0; v < mDocument.vertices(); v += sSparse)
                for (std::size_t j = v * sHang + sOfBody; j < (v + 1) * sHang; ++j)
                    if (const double w = mDocument.mHangWeights[j]; w != 0)
                        visit(w, &mSum[(mDocument.mHang[j] - mBody) * sSums], v * 3);
        };
        // First the middles, then the sums around them.
        each([&](double w, double* sum, std::size_t k) {
            for (std::size_t n = 0; n < 3; ++n)
            {
                sum[9 + n] += w * now[k + n];
                sum[12 + n] += w * rest[k + n];
            }
            sum[15] += w;
        });
        for (std::size_t s = 0; s < mSum.size(); s += sSums)
            for (std::size_t n = 9; n < 15; ++n)
                mSum[s + n] = mSum[s + n] / orOne(mSum[s + 15]);
        each([&](double w, double* sum, std::size_t k) {
            for (std::size_t a = 0; a < 3; ++a)
            {
                const double p = w * (now[k + a] - sum[9 + a]);
                for (std::size_t b = 0; b < 3; ++b)
                    sum[a * 3 + b] += p * (rest[k + b] - sum[12 + b]);
            }
        });
        for (std::size_t b = 0; b < mDocument.bones(); ++b)
        {
            const double* const sum = &mSum[b * sSums];
            double* const m = &mAll[(mBody + b) * sMatrix];
            for (int n = 0; n < sTurns; ++n)
            {
                // The turn that is still missing, from how far the columns point away from the sums (Mueller 2016).
                double ox = 0, oy = 0, oz = 0, all = 1e-9;
                for (std::size_t c = 0; c < 3; ++c)
                {
                    const double rx = m[c], ry = m[4 + c], rz = m[8 + c], ax = sum[c], ay = sum[3 + c], az = sum[6 + c];
                    ox += ry * az - rz * ay;
                    oy += rz * ax - rx * az;
                    oz += rx * ay - ry * ax;
                    all += rx * ax + ry * ay + rz * az;
                }
                const double part = 1 / std::abs(all);
                ox *= part;
                oy *= part;
                oz *= part;
                const double angle = std::sqrt(ox * ox + oy * oy + oz * oz);
                if (angle < 1e-6)
                    break;
                const double u = 1 / angle, x = ox * u, y = oy * u, z = oz * u, by = std::min(angle, 1.0),
                             cos = std::cos(by), sin = std::sin(by), rest1 = 1 - cos;
                for (std::size_t c = 0; c < 3; ++c)
                {
                    const double rx = m[c], ry = m[4 + c], rz = m[8 + c], dot = rest1 * (x * rx + y * ry + z * rz);
                    m[c] = cos * rx + sin * (y * rz - z * ry) + dot * x;
                    m[4 + c] = cos * ry + sin * (z * rx - x * rz) + dot * y;
                    m[8 + c] = cos * rz + sin * (x * ry - y * rx) + dot * z;
                }
            }
            for (std::size_t n = 0; n < 3; ++n)
                m[n * 4 + 3] = sum[9 + n] - m[n * 4] * sum[12] - m[n * 4 + 1] * sum[13] - m[n * 4 + 2] * sum[14];
        }
    }

    namespace
    {
        /// Where the bones put a vertex, added to `out` times `sign`.
        void put(const Document& document, const std::vector<double>& all, std::size_t vertex, double sign, double (&out)[3])
        {
            const double x = document.mSeenRest[vertex * 3], y = document.mSeenRest[vertex * 3 + 1],
                         z = document.mSeenRest[vertex * 3 + 2];
            for (std::size_t j = vertex * sHang; j < (vertex + 1) * sHang; ++j)
            {
                const double w = document.mHangWeights[j];
                if (w == 0)
                    continue;
                const double* const m = &all[document.mHang[j] * sMatrix];
                out[0] += sign * (w * (m[0] * x + m[1] * y + m[2] * z + m[3]));
                out[1] += sign * (w * (m[4] * x + m[5] * y + m[6] * z + m[7]));
                out[2] += sign * (w * (m[8] * x + m[9] * y + m[10] * z + m[11]));
            }
        }
    }

    /// Every bone goes by the mean of what is still missing around it.
    void Bones::shift(const std::vector<float>& now)
    {
        std::fill(mSum.begin(), mSum.end(), 0.0);
        for (std::size_t v = 0; v < mDocument.vertices(); v += sSparse)
        {
            double p[3]{ now[v * 3], now[v * 3 + 1], now[v * 3 + 2] };
            put(mDocument, mAll, v, -1, p);
            for (std::size_t j = v * sHang + sOfBody; j < (v + 1) * sHang; ++j)
            {
                const double w = mDocument.mHangWeights[j];
                if (w == 0)
                    continue;
                double* const sum = &mSum[(mDocument.mHang[j] - mBody) * sSums];
                sum[0] += w * p[0];
                sum[1] += w * p[1];
                sum[2] += w * p[2];
                sum[3] += w;
            }
        }
        for (std::size_t b = 0; b < mDocument.bones(); ++b)
            for (std::size_t n = 0; n < 3; ++n)
                mAll[(mBody + b) * sMatrix + n * 4 + 3] += mSum[b * sSums + n] / orOne(mSum[b * sSums + 3]);
    }

    /// Every bone goes out of the bodies with the vertices that hang on it: the deeper one is, the more it counts.
    void Bones::clear(const Surface& surface, const Bodies& bodies, Contacts& contacts, double to)
    {
        const std::size_t some = mTouch.size();
        for (std::size_t i = 0; i < some; ++i)
        {
            mTouch[i] = surface.mTouch[i * sSparse];
            if (mTouch[i] == 0)
                continue;
            double p[3]{};
            put(mDocument, mAll, i * sSparse, 1, p);
            for (std::size_t n = 0; n < 3; ++n)
                mPut[i * 3 + n] = f(p[n]);
        }
        mOut = mPut;
        contacts.uncover(mOut, mTouch, mLoose, bodies, sBoneMargin, to);
        std::fill(mSum.begin(), mSum.end(), 0.0);
        for (std::size_t i = 0; i < some; ++i)
        {
            if (mTouch[i] == 0)
                continue;
            const std::size_t k = i * 3;
            const double x = d(mOut[k]) - mPut[k], y = d(mOut[k + 1]) - mPut[k + 1], z = d(mOut[k + 2]) - mPut[k + 2];
            const double deep = std::sqrt(x * x + y * y + z * z);
            if (deep == 0)
                continue;
            for (std::size_t j = i * sSparse * sHang + sOfBody; j < (i * sSparse + 1) * sHang; ++j)
            {
                const double w = mDocument.mHangWeights[j] * deep;
                if (w == 0)
                    continue;
                double* const sum = &mSum[(mDocument.mHang[j] - mBody) * sSums];
                sum[0] += w * x;
                sum[1] += w * y;
                sum[2] += w * z;
                sum[3] += w;
            }
        }
        for (std::size_t b = 0; b < mDocument.bones(); ++b)
            if (const double part = mSum[b * sSums + 3]; part > 0)
                for (std::size_t n = 0; n < 3; ++n)
                    mAll[(mBody + b) * sMatrix + n * 4 + 3] += mSum[b * sSums + n] / part;
    }

    // ---- cloak

    Cloak::Cloak(std::shared_ptr<const Document> document)
        : mDocument(std::move(document))
        , mSolver(*mDocument)
        , mAir(*mDocument)
        , mInertia(mDocument->mInertia)
        , mSurface(*mDocument)
        , mBones(*mDocument)
        , mBefore(mDocument->mRest)
        , mBetween(mDocument->mRest.size())
    {
        const std::size_t count = mDocument->particles();
        for (std::size_t i = 0; i < count; ++i)
            if (mDocument->mFreedom[i] == 0 || mDocument->mMaxDistance[i] < std::numeric_limits<float>::infinity())
                mFollowing.push_back(static_cast<std::uint32_t>(i));
        for (std::size_t b = 0; b < mDocument->bones(); ++b)
        {
            const float* const cut = &mDocument->mBoneCut[b * sMatrix];
            double least = std::numeric_limits<double>::infinity();
            std::uint32_t at = 0;
            for (std::size_t i = 0; i < count; ++i)
            {
                double far = 0;
                for (std::size_t n = 0; n < 3; ++n)
                    far += (d(mDocument->mRest[i * 3 + n]) - cut[n * 4 + 3]) * (d(mDocument->mRest[i * 3 + n]) - cut[n * 4 + 3]);
                if (far < least)
                {
                    least = far;
                    at = static_cast<std::uint32_t>(i);
                }
            }
            mCarrier.push_back(at);
        }
    }

    void Cloak::skin(const std::vector<double>& pose, std::size_t i, float* out) const
    {
        const double x = mDocument->mRest[i * 3], y = mDocument->mRest[i * 3 + 1], z = mDocument->mRest[i * 3 + 2];
        double px = 0, py = 0, pz = 0;
        for (std::size_t j = i * 4; j < i * 4 + 4; ++j)
        {
            const double w = mDocument->mWeights[j];
            if (w == 0)
                continue;
            const double* const p = &pose[mDocument->mJoints[j] * sMatrix];
            px += w * (p[0] * x + p[1] * y + p[2] * z + p[3]);
            py += w * (p[4] * x + p[5] * y + p[6] * z + p[7]);
            pz += w * (p[8] * x + p[9] * y + p[10] * z + p[11]);
        }
        out[0] = f(px);
        out[1] = f(py);
        out[2] = f(pz);
    }

    void Cloak::readAnchors(const std::vector<double>& pose)
    {
        Particles& data = mSolver.mData;
        data.mAnchorPrev = data.mAnchor;
        for (const std::uint32_t i : mFollowing)
        {
            const std::size_t k = i * std::size_t{ 3 };
            skin(pose, i, &data.mAnchor[k]);
            if (data.mInvMass[i] == 0)
                continue;
            const double x = mDocument->mFacing[k], y = mDocument->mFacing[k + 1], z = mDocument->mFacing[k + 2];
            double px = 0, py = 0, pz = 0;
            for (std::size_t j = i * std::size_t{ 4 }; j < i * std::size_t{ 4 } + 4; ++j)
            {
                const double w = mDocument->mWeights[j];
                const double* const p = &pose[mDocument->mJoints[j] * sMatrix];
                px += w * (p[0] * x + p[1] * y + p[2] * z);
                py += w * (p[4] * x + p[5] * y + p[6] * z);
                pz += w * (p[8] * x + p[9] * y + p[10] * z);
            }
            const double l = 1 / orOne(std::sqrt(px * px + py * py + pz * pz));
            data.mAnchorNormal[k] = f(px * l);
            data.mAnchorNormal[k + 1] = f(py * l);
            data.mAnchorNormal[k + 2] = f(pz * l);
        }
    }

    void Cloak::reset(const Moment& at)
    {
        mInertia.forget();
        mSteps = 0;
        mBodies.mNow = at.mBodies;
        mBodies.mBefore = at.mBodies;
        readAnchors(at.mPose);
        readAnchors(at.mPose);
        std::vector<float> places(mDocument->mRest.size());
        for (std::size_t i = 0; i < mDocument->particles(); ++i)
            skin(at.mPose, i, &places[i * 3]);
        mSolver.reset(places);
        mSolver.mGround = at.mGround;
        mSolver.clear(mBodies);
        mBefore = mSolver.mData.mPos;
        mRootBefore = mRoot = at.mRoot;
        mPoseBefore = mPose = at.mPose;
    }

    void Cloak::setBodies(const std::vector<float>& bodies)
    {
        mBodies.mNow = bodies;
        mBodies.mBefore = bodies;
    }

    void Cloak::step(const Moment& at)
    {
        Particles& data = mSolver.mData;
        const double time = static_cast<double>(mSteps) * sStep;
        mBefore = data.mPos;
        mRootBefore = mRoot;
        mRoot = at.mRoot;
        mPoseBefore = mPose;
        mPose = at.mPose;
        mSeenBodies = mBodies.mNow;
        mInertia.read(at.mRoot);
        mBodies.mBefore = mBodies.mNow;
        mBodies.mNow = at.mBodies;
        if (mInertia.isTeleported())
            mBodies.mBefore = mBodies.mNow;
        else
            mInertia.shiftBodies(mBodies);
        mInertia.shift(data);
        readAnchors(at.mPose);
        mAir.shelter(mInertia.place());
        mAir.sample(data, time);
        mSolver.mGround = at.mGround;
        mSolver.step(mAir, mBodies);
        mBodies.mBefore = mSeenBodies;
        ++mSteps;
        if (mInertia.isTeleported())
        {
            // Nothing is seen on the way from one place to the other.
            mBefore = data.mPos;
            mRootBefore = mRoot;
            mPoseBefore = mPose;
            mBodies.mBefore = mBodies.mNow;
        }
    }

    void Cloak::shift(const std::array<double, 3>& way)
    {
        Particles& data = mSolver.mData;
        for (std::vector<float>* list : { &data.mPos, &data.mPrev, &data.mAnchor, &data.mAnchorPrev, &mBefore })
            for (std::size_t k = 0; k < list->size(); ++k)
                (*list)[k] = f((*list)[k] + way[k % 3]);
        for (std::vector<float>* list : { &mBodies.mNow, &mBodies.mBefore })
            for (std::size_t k = 0; k < list->size(); ++k)
                if (k % 4 < 3)
                    (*list)[k] = f((*list)[k] + way[k % 4]);
        for (std::vector<double>* list : { &mPose, &mPoseBefore })
            for (std::size_t k = 3; k < list->size(); k += 4)
                (*list)[k] += way[k / 4 % 3];
        for (std::size_t n = 0; n < 3; ++n)
        {
            mRoot[n] += way[n];
            mRootBefore[n] += way[n];
            mAir.mOrigin[n] -= way[n];
        }
        mInertia.rebase(way);
    }

    void Cloak::bones(double share, const std::array<double, 4>& root, std::vector<double>& out)
    {
        const std::vector<float>& pos = mSolver.mData.mPos;
        for (std::size_t k = 0; k < pos.size(); ++k)
            mBetween[k] = f(mBefore[k] + share * (d(pos[k]) - mBefore[k]));
        mPoseBetween.resize(mPose.size());
        for (std::size_t k = 0; k < mPose.size(); ++k)
            mPoseBetween[k] = mPoseBefore[k] + share * (mPose[k] - mPoseBefore[k]);
        mSurface.update(mBetween, mSolver.mData.mNear, mBodies, mSolver.contacts(), share);
        mBones.update(mSurface, mPoseBetween, mBodies, mSolver.contacts(), share);

        // From where the actor stood at that moment to where it stands.
        std::array<double, 3> from;
        for (std::size_t n = 0; n < 3; ++n)
            from[n] = mRootBefore[n] + share * (mRoot[n] - mRootBefore[n]);
        const double turn = root[3] - (mRootBefore[3] + share * shortWay(mRoot[3] - mRootBefore[3]));
        const double c = std::cos(turn), s = std::sin(turn);
        out.resize(mDocument->bones() * sMatrix);
        for (std::size_t b = 0; b < mDocument->bones(); ++b)
        {
            const double* const m = mBones.matrix(b);
            double* const to = &out[b * sMatrix];
            for (std::size_t k = 0; k < 4; ++k)
            {
                const double less = k == 3 ? 1 : 0;
                const double x = m[k] - less * from[0], y = m[4 + k] - less * from[1], z = m[8 + k] - less * from[2];
                to[k] = c * x + s * z + less * root[0];
                to[4 + k] = y + less * root[1];
                to[8 + k] = c * z - s * x + less * root[2];
            }
        }
    }

    void Cloak::stiffBones(const std::vector<double>& pose, std::vector<double>& out) const
    {
        out.assign(mDocument->bones() * sMatrix, 0.0);
        for (std::size_t b = 0; b < mCarrier.size(); ++b)
            for (std::size_t j = mCarrier[b] * std::size_t{ 4 }; j < mCarrier[b] * std::size_t{ 4 } + 4; ++j)
                for (std::size_t k = 0; k < sMatrix; ++k)
                    out[b * sMatrix + k] += mDocument->mWeights[j] * pose[mDocument->mJoints[j] * sMatrix + k];
    }
}
