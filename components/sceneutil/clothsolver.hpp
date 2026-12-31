#ifndef OPENMW_COMPONENTS_SCENEUTIL_CLOTHSOLVER_H
#define OPENMW_COMPONENTS_SCENEUTIL_CLOTHSOLVER_H

// NerevarMoon: simulated cloaks. Port of cloth-studio/src/xpbd (XPBDSolver, SelfContact, collisions, Inertia,
// AerodynamicsField, SkinBinding, WeaveSurface, BoneBinding), line by line: change both, then compare them with
// nmtools/cloth-engine-test. Particles are floats and what is worked out with them doubles, as in JavaScript: the
// results are then the same bit for bit. No scene graph.
//
// Metres, seconds, Y up. Matrices of 12 numbers go row by row, for columns: three of the turn, then the way.

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "clothdocument.hpp"
#include "hairsolver.hpp"

namespace SceneUtil::Cloth
{
    constexpr double sStep = 1.0 / 60;
    constexpr std::size_t sMostBodies = 32; // one bit of a mask each
    constexpr std::size_t sBodyStride = 8; // ax ay az ra bx by bz rb
    constexpr std::size_t sMatrix = 12;

    /// Tapered capsules at the end of a step and at its start.
    struct Bodies
    {
        std::vector<float> mNow;
        std::vector<float> mBefore;
        std::size_t count() const { return mNow.size() / sBodyStride; }
    };

    /// The actor at one moment.
    struct Moment
    {
        std::array<double, 4> mRoot{}; // x, y, z, turn around Y
        double mGround = 0; // height of the floor
        std::vector<double> mPose; // x12 a bone of Document::mBodyBones: from the cut cloth to the world
        std::vector<float> mBodies; // as Bodies has them
    };

    /// `share` 0: a, 1: b. The turn goes the short way.
    void between(const Moment& a, const Moment& b, double share, Moment& out);

    struct Particles
    {
        std::vector<float> mPos; // x3, as all but the inverse masses
        std::vector<float> mPrev;
        std::vector<float> mVel;
        std::vector<float> mInvMass; // 0: follows its anchor
        std::vector<float> mAnchor; // where the body holds it at the end of the step
        std::vector<float> mAnchorPrev;
        std::vector<float> mAnchorNormal;
        std::vector<std::uint32_t> mNear; // bodies that can be touched in this step
    };

    struct ContactRules
    {
        double mMargin = 0;
        double mStaticFriction = 0;
        double mKineticFriction = 0;
        double mGround = 0;
        double mGroundFriction = 0;
    };

    /// Keeps points outside the bodies.
    class Contacts
    {
    public:
        void findNear(Particles& data, const std::vector<std::uint32_t>& mask, const Bodies& bodies, double margin);
        /// `turn` counts the sub-steps from 1 to `turns`. `hit` gets a 1 for each particle that was pushed. `again`: the
        /// bodies are those of the call before; with `hit` only particles that have a 1 are looked at.
        void collide(Particles& data, const Bodies& bodies, const ContactRules& rules, int turn, int turns,
            std::vector<std::uint8_t>* hit, bool again);
        /// For what is seen. `touch`: bodies each point may be in. `share`: how far each comes out. `to`: how far the
        /// step has come, 0 to 1.
        void uncover(std::vector<float>& points, const std::vector<std::uint32_t>& touch,
            const std::vector<float>& share, const Bodies& bodies, double margin, double to);

    private:
        void lay(const Bodies& bodies, double margin, double to, int turns, double room);
        std::uint32_t closeTo(const float* p, std::uint32_t among) const;

        static constexpr std::size_t sBar = 18;
        std::array<double, sMostBodies * sBar> mBars{};
        std::vector<std::uint32_t> mClose;
        std::vector<float> mSeenAt;
    };

    /// Wind at each triangle and the force it leaves on the cloth.
    class Air
    {
    public:
        explicit Air(const Document& document);
        Hair::WindSettings mWind;
        /// Place of the actor that breaks the wind and its speed: x, z, and the same of the speed.
        void shelter(const std::array<double, 4>& body);
        void sample(const Particles& data, double time);
        void apply(Particles& data, const Material& material, double step) const;
        std::vector<float> mAt; // x3 a triangle, m/s
        std::array<double, 3> mOrigin{}; // where 0 lies in the world: eddies stay in their place when it is moved

    private:
        const std::vector<std::uint32_t>& mTriangles;
        std::vector<std::uint32_t> mOrder; // x4: corners times 3, and the place in mAt
        std::array<double, 4> mBody{};
        bool mSheltered = false;
    };

    /// Hides a part of the actor's way from the cloth.
    class Inertia
    {
    public:
        explicit Inertia(const InertiaSettings& settings);
        void forget();
        void read(const std::array<double, 4>& root);
        bool isTeleported() const { return mTeleported; }
        std::array<double, 4> place() const { return { mWas[0], mWas[2], mFelt[0], mFelt[2] }; }
        void shiftBodies(Bodies& bodies) const;
        void shift(Particles& data) const;
        /// The numbers of the world have changed by this much.
        void rebase(const std::array<double, 3>& way);

    private:
        void move(float* p) const;
        InertiaSettings mSettings;
        std::array<double, 4> mWas{};
        std::array<double, 4> mWay{};
        std::array<double, 3> mFelt{};
        std::array<double, 2> mPivot{};
        std::array<double, 3> mMove{};
        double mCos = 1;
        double mSin = 0;
        bool mKnown = false;
        bool mTeleported = false;
    };

    /// Keeps the folds of a cloth apart.
    class SelfContact
    {
    public:
        SelfContact(const Document& document);
        void find(const Particles& data);
        void apply(Particles& data) const;

    private:
        void sort(const std::vector<float>& pos);
        struct Pair
        {
            std::uint32_t mA; // times 3
            std::uint32_t mB;
            float mKeep;
        };
        const std::vector<float>& mRest;
        double mMost;
        std::vector<std::uint8_t> mJoined;
        std::vector<std::uint32_t> mOrder;
        std::vector<Pair> mPairs;
    };

    class Solver
    {
    public:
        explicit Solver(const Document& document);
        Particles mData;
        double mGround = 0; // height of the floor
        /// At rest in these places.
        void reset(const std::vector<float>& places);
        void step(Air& air, const Bodies& bodies);
        /// Out of the bodies and the floor after something else has moved the cloth.
        void clear(const Bodies& bodies);
        /// Length of the most stretched piece of thread, as a share of its own.
        double longestThread() const;
        Contacts& contacts() { return mContacts; }

    private:
        void solve(std::size_t block);
        void predict(int turn);
        void limit(int turn);
        void follow(const Bodies& bodies, int turn);
        void velocities(double h);
        void distance(std::size_t block);
        void bend(std::size_t block);
        void chains(std::size_t block, bool touched);

        const Document& mDocument;
        struct Work
        {
            double mCompliance = 0;
            double mSoft = 0;
            std::vector<std::uint32_t> mPlaces; // particles times 3
            std::vector<float> mTerms; // rest, scale, inverse masses, and for a hinge its weights
            std::vector<float> mLambda;
        };
        std::vector<Work> mWork;
        std::vector<double> mLine;
        std::vector<std::uint32_t> mTied;
        std::vector<std::uint8_t> mHit;
        SelfContact mSelf;
        Contacts mContacts;
        ContactRules mSmooth;
        ContactRules mRules;
        bool mAgain = false;
    };

    /// The outer side of the seen mesh, bent with the particles.
    class Surface
    {
    public:
        explicit Surface(const Document& document);
        /// `particles` x3. `to`: how far the step has come.
        void update(const std::vector<float>& particles, const std::vector<std::uint32_t>& near, const Bodies& bodies,
            Contacts& contacts, double to);
        std::vector<float> mPosition; // x3
        std::vector<std::uint32_t> mTouch;

    private:
        void bend(const std::vector<float>& p);
        void axes();
        void calm(const std::vector<float>& p);
        void lay();
        const Document& mDocument;
        std::vector<float> mThreads;
        std::vector<float> mNormal;
        std::vector<float> mSide;
        std::vector<float> mCalm;
    };

    /// Bones laid on the surface so that a mesh hung on them comes nearest to it.
    class Bones
    {
    public:
        explicit Bones(const Document& document);
        /// `pose`: as in Moment.
        void update(const Surface& surface, const std::vector<double>& pose, const Bodies& bodies, Contacts& contacts,
            double to);
        /// x12 a bone: from the cut cloth to where it is.
        const double* matrix(std::size_t bone) const { return &mAll[(mBody + bone) * sMatrix]; }

    private:
        void lay(const std::vector<float>& p);
        void turn(const std::vector<float>& p);
        void shift(const std::vector<float>& p);
        void clear(const Surface& surface, const Bodies& bodies, Contacts& contacts, double to);
        const Document& mDocument;
        std::size_t mBody;
        std::vector<float> mMiddle;
        std::vector<float> mNow;
        std::vector<double> mSum;
        std::vector<double> mAll;
        std::vector<float> mPut;
        std::vector<float> mOut;
        std::vector<std::uint32_t> mTouch;
        std::vector<float> mLoose;
    };

    /// A cloak on an actor.
    class Cloak
    {
    public:
        explicit Cloak(std::shared_ptr<const Document> document);

        /// Lays the cloth on the actor as it was modelled, at rest.
        void reset(const Moment& at);
        /// One step of sStep, `at` its end.
        void step(const Moment& at);
        /// Moves everything, when the numbers become too large.
        void shift(const std::array<double, 3>& way);
        /// Other capsules on the same body: `at` holds them where they were in the last step.
        void setBodies(const std::vector<float>& bodies);

        /// Works out the bones for a moment between the last two steps, 0 to 1, as they are when the actor stands at
        /// `root`: the cloth is seen a step late, and would trail behind an actor who runs.
        /// `out`: x12 a bone, from the cut cloth to the world.
        void bones(double share, const std::array<double, 4>& root, std::vector<double>& out);
        /// The same for a cloth that only follows the body: for actors far away.
        void stiffBones(const std::vector<double>& pose, std::vector<double>& out) const;

        Air& air() { return mAir; }
        const Solver& solver() const { return mSolver; }
        const Document& document() const { return *mDocument; }

    private:
        void readAnchors(const std::vector<double>& pose);
        void skin(const std::vector<double>& pose, std::size_t particle, float* out) const;

        std::shared_ptr<const Document> mDocument;
        Solver mSolver;
        Air mAir;
        Inertia mInertia;
        Bodies mBodies;
        Surface mSurface;
        Bones mBones;
        std::vector<std::uint32_t> mFollowing; // particles whose place on the body counts
        std::vector<std::uint32_t> mCarrier; // for each bone the particle nearest to it
        std::vector<float> mSeenBodies;
        std::vector<float> mBefore; // the particles a step ago
        std::vector<float> mBetween;
        std::array<double, 4> mRootBefore{};
        std::array<double, 4> mRoot{};
        std::vector<double> mPoseBefore;
        std::vector<double> mPose;
        std::vector<double> mPoseBetween;
        std::uint64_t mSteps = 0;
    };
}

#endif
