#ifndef OPENMW_COMPONENTS_SCENEUTIL_HAIRSOLVER_H
#define OPENMW_COMPONENTS_SCENEUTIL_HAIRSOLVER_H

// NerevarMoon: simulated hair. Locks as threads that do not stretch, pulled back to the shape they were modelled in, and
// kept outside the bodies and shoulder plates of the actor. Extended position based dynamics in fixed sub-steps.
//
// A translation of HairChainSolver.ts and contacts.ts of nmtools/cloth-studio, checked against it number by number
// (testhairsolver.cpp). Numbers are stored as floats and worked out in doubles, as there: change both or neither.
//
// Metres, Y up. No scene graph: hairphysics.cpp reads the actor and turns its bones.

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "hairdocument.hpp"

namespace SceneUtil::Hair
{
    /// Floats that are read as doubles, so that no sum is rounded before it is stored.
    class Floats
    {
    public:
        Floats() = default;
        explicit Floats(std::size_t size, float value = 0.f)
            : mData(size, value)
        {
        }
        double operator[](std::size_t i) const { return mData[i]; }
        void set(std::size_t i, double value) { mData[i] = static_cast<float>(value); }
        void add(std::size_t i, double value) { set(i, mData[i] + value); }
        void fill(float value) { mData.assign(mData.size(), value); }
        std::size_t size() const { return mData.size(); }
        const std::vector<float>& data() const { return mData; }

    private:
        std::vector<float> mData;
    };

    /// Place x y z in metres and turn x y z w.
    using Pose = std::array<double, 7>;
    /// From a matrix of 16 numbers with the place in 12, 13, 14 (as osg::Matrixd keeps it). Its size is left out.
    Pose poseOf(const double* matrix);
    /// `share` of the way from one to the other, 0 to 1.
    Pose between(const Pose& from, const Pose& to, double share);

    /// The capsules around the actor at the start and at the end of a step: ax ay az ra bx by bz rb for each.
    struct Bodies
    {
        static constexpr int sStride = 8;
        int mCount = 0;
        Floats mNow;
        Floats mBefore;

        void resize(int count);
    };

    /// Points of a surface that hair lies on: shoulder plates first, then cloth. Each stands for the patch around it.
    struct Surface
    {
        int mCount = 0;
        int mPlates = 0;
        Floats mNow; // x3
        Floats mBefore; // x3
        Floats mNormal; // x3, away from the body

        void resize(int count, int plates);
    };

    /// Joints of all locks in a row. The first of each lock is held by the head, the last is its tip and has no bone.
    struct Locks
    {
        std::size_t mCount = 0;
        std::vector<std::uint32_t> mFirst; // where each lock begins, and the end of the last
        std::vector<std::uint32_t> mHang; // for each lock, the last joint that the head carries
        Floats mPos; // x3
        Floats mPrevPos; // x3, at the start of the sub-step
        Floats mStepPos; // x3, at the start of the step: pictures lie between the two
        Floats mVel; // x3
        Floats mInvMass; // 0 at the root
        Floats mLength; // of the piece up to this joint; 0 at the root
        Floats mRest; // x3, along the axes of the head as modelled: a root from the head, others from the joint before
        Floats mShape; // x3, as mRest, but as the lock lies on what is worn
        Floats mAim; // x3, beyond mShape by what the weight takes back: hair at rest hangs as modelled
        Floats mStiffness; // radians a second
        Floats mCone; // most that a piece leans from the shape, radians
        Floats mRadius;
        std::vector<std::uint32_t> mNear; // one bit for each body the joint can touch in this step
        std::vector<std::int32_t> mBeside; // point of the surface the joint can touch in this step, or -1
        Floats mLift; // x3, how far above that point joint and middle of the piece may be brought in this sub-step
        Floats mFriction; // x2 for each lock: static, kinetic
        Floats mFeel; // x3 for each lock: damping, gravity, wind
        std::vector<Vec3> mFall; // for each lock, its weight for a kilogram, along the axes of the head as modelled

        std::size_t locks() const { return mHang.size(); }
        std::size_t bones() const { return mCount - locks(); }

        /// Throws std::runtime_error with the name of the bone when the document does not hold together.
        static Locks create(const Document& document);
        /// Works mAim out again after mShape has changed.
        void balance();
    };

    struct WindSettings
    {
        double mHeading = 20; // degrees: 0 blows towards +Z, 90 towards +X
        double mSpeed = 2.5; // m/s
        double mGust = 0.8; // what a gust adds, share of the speed
        double mGustPeriod = 4; // seconds
        double mTurbulence = 0.45; // share of the speed
        double mEddy = 2.4; // metres across the largest eddies
        std::uint32_t mSeed = 1;
    };

    /// The wind as each lock feels it in its own place, so that neighbours do not swing as one.
    class Wind
    {
    public:
        explicit Wind(const Locks& locks);
        WindSettings mSettings;
        /// Once a step.
        void sample(const Locks& locks, double time);
        const Floats& at() const { return mAt; } // x3 for each joint, m/s

    private:
        Floats mAt;
        Floats mLock; // x3 for each lock, between -1 and 1
    };

    /// Curl noise of the wind, a cube that repeats on every side. Shared with the cloth.
    const std::vector<float>& windEddies(std::uint32_t seed);
    /// The wind of it at a place, in cells.
    void windLook(const std::vector<float>& cube, const double (&at)[3], double (&out)[3]);

    class HairSolver
    {
    public:
        explicit HairSolver(const Document& document);

        int mSubSteps = 6;
        /// Air that moves. Null: still air.
        std::shared_ptr<Wind> mWind;

        /// Puts the locks as modelled on a head, at rest.
        void reset(const Pose& head);
        /// Fits the shape to what is worn: the hair sinks onto it without swinging, and what it comes to is what it is
        /// pulled to from now on. `bodies` and `surface` must stand still. Call reset after it. 120 steps long.
        void fit(const Pose& head, double seconds, Bodies& bodies, Surface* surface);
        /// One step, always of the same length. `head`, `bodies` and `surface` as they are at its end; the start of
        /// bodies and surface is moved with the part of the head's way that the hair does not feel.
        void step(const Pose& head, double seconds, Bodies& bodies, Surface* surface);
        /// The wind blows from its beginning again.
        void rewind() { mClock = 0; }

        /// For each bone in the order of the document, its turn x y z w seen from the bone before, both without their
        /// rest turns. `share`: how far the picture lies between the last two steps.
        void turns(double share, std::vector<std::array<double, 4>>& out) const;

        /// Moves everything along by the same way: keeps numbers small far from the middle of the world.
        void shift(const Vec3& way, Bodies& bodies, Surface* surface);

        const Locks& locks() const { return mLocks; }
        const Pose& head() const { return mNow; }
        /// Takes over the shape that another solver of the same document was fitted to.
        void setShape(const Floats& shape);

    private:
        struct Quat4
        {
            double x = 0, y = 0, z = 0, w = 1;
        };
        struct Point
        {
            double x = 0, y = 0, z = 0;
        };
        /// A capsule in this sub-step.
        struct Bar
        {
            double mA[3];
            double mAxis[3];
            double mRadius; // at a
            double mLess; // loss of radius to b
            double mOne; // 1 / axis^2
            double mLean;
            double mTravel[3]; // of a in the sub-step
            double mExtra[3]; // more travel of b
        };

        static Point turned(const Quat4& q, const Point& v);
        static void bend(Quat4& q, const Point& from, const Point& to);
        static bool lean(std::size_t i, const Locks& locks, Point& v);
        Point vec(const Floats& v, std::size_t i) const { return { v[i * 3], v[i * 3 + 1], v[i * 3 + 2] }; }
        Quat4 headTurn() const { return { mHead[3], mHead[4], mHead[5], mHead[6] }; }

        void place(std::size_t i, bool root);
        void hide(Bodies& bodies, Surface* surface);
        void predict(std::size_t c, double h, double seconds);
        void shape(std::size_t c, double h);
        void draw(std::size_t i, const Point& v, double give);
        void lengths(std::size_t c);
        void finish(std::size_t c, int bodies);

        // contacts
        void findNear(const Bodies& bodies, double seconds);
        void findSurface(const Surface* surface);
        void drape(const Surface* surface, int turn, int turns);
        void lay(const Bodies& bodies, int turn, int turns);
        bool over(std::int32_t j);
        bool out(std::uint32_t touching);
        void touch(std::size_t c);
        bool atLength(std::size_t i);
        void take(std::size_t i);
        void put(std::size_t i);
        void reachAll(std::size_t i, int bodies);
        bool free(std::size_t i, bool surface);
        bool clear(const Point& at, double radius, int count) const;
        int gather(const Point& at, double reach);
        bool above(const Point& at, double radius, int count) const;
        bool seek(std::size_t i, int count, const Point& want, double cone, bool surface);

        Locks mLocks;
        double mLinear = 1;
        double mAngular = 1;
        Pose mBefore{ 0, 0, 0, 0, 0, 0, 1 }; // head at the start of the step
        Pose mNow{ 0, 0, 0, 0, 0, 0, 1 }; // at its end
        Pose mSeen{ 0, 0, 0, 0, 0, 0, 1 }; // head that Locks::mStepPos belongs to
        Pose mHead{ 0, 0, 0, 0, 0, 0, 1 }; // in the sub-step in hand
        double mRise = 0; // m/s the head rose with in the last step
        double mWeight = 1; // share of its weight that the hair feels: none in a fall
        double mClock = 0;

        std::array<Bar, sMostBodies> mBars{};
        const Surface* mSkin = nullptr; // what the joints lie on in this sub-step
        double mShare = 0; // how far into the step it is
        double mPart = 1; // share of the step that a sub-step takes
        double mP[5]{}; // point being moved, its radius, and how high above a surface it may be brought
        double mN[3]{}; // way out of the last body
        double mS[3]{}; // travel of its surface there
        std::array<std::int32_t, 64> mPatches{};
    };
}

#endif
