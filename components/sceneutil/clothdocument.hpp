#ifndef OPENMW_COMPONENTS_SCENEUTIL_CLOTHDOCUMENT_H
#define OPENMW_COMPONENTS_SCENEUTIL_CLOTHDOCUMENT_H

// NerevarMoon: simulated cloaks. What a cloak is made of ("<model>.cloth", written by nmtools/cloth-studio/tools/
// cloth_engine.ts). Plain data with no scene graph, so that the solver can be tested on its own.
// Metres, kilograms, seconds, Y up, the actor at rest with the feet at 0 facing -Z.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace SceneUtil::Cloth
{
    struct Settings
    {
        int mSubSteps = 4;
        int mPasses = 1;
        int mThreadRounds = 1;
        double mGravity = 9.81;
        int mContactRounds = 1;
        int mTouchedRounds = 4;
        int mFollowRounds = 6;
        double mSelfDistance = 0.1; // metres that folds keep from each other, 0: they pass through
        double mMaxSpeed = 18;
        double mMargin = 0.022; // metres between the cloth and what it lies on
        double mGroundFriction = 0.6;
    };

    struct Material
    {
        double mDensity = 0; // kg a square metre
        double mStretchCompliance = 0;
        double mShearCompliance = 0;
        double mBendingCompliance = 0;
        double mDamping = 0;
        double mDrag = 0;
        double mLift = 0;
        double mStaticFriction = 0;
        double mKineticFriction = 0;
    };

    struct InertiaSettings
    {
        double mWorld = 0.6; // share of the way of the actor that the cloth feels
        double mAngular = 0.3; // the same for its turns
        double mCentrifugalDrag = 0;
        double mMostAcceleration = 10;
        double mTeleportDistance = 1; // metres in one step
        double mTeleportAngle = 2.0943951023931953; // radians
    };

    enum class Kind : std::uint32_t
    {
        Stretch,
        Shear,
        Bend,
        Tether
    };

    /// Constraints of one kind, solved in the order they are stored.
    struct Block
    {
        Kind mKind = Kind::Stretch;
        std::size_t mArity = 2;
        bool mOneSided = false; // pulls and never pushes
        std::vector<std::uint32_t> mIndex; // particles, mArity for each
        std::vector<float> mRest;
        std::vector<float> mScale; // compliance for a compliance of 1 of the cloth
        std::vector<float> mWeights; // x4, Bend only
        std::vector<std::uint32_t> mChains; // whole threads: where each starts, and the end of the last

        std::size_t count() const { return mRest.size(); }
    };

    struct Document
    {
        Settings mSettings;
        Material mMaterial;
        InertiaSettings mInertia;

        // Particles
        std::vector<float> mRest; // x3
        std::vector<float> mFreedom; // 0 held, 1 free
        std::vector<float> mArea; // square metres
        std::vector<float> mMaxDistance; // metres from its place on the body, infinity: anywhere
        std::vector<float> mBackstop;
        std::vector<std::uint32_t> mMask; // bit c: the particle meets capsule c
        std::vector<std::uint32_t> mTriangles; // x3
        std::vector<float> mFacing; // x3, normals at rest
        std::vector<std::uint32_t> mAirOrder; // triangles in the order the wind goes over them
        std::vector<Block> mBlocks;

        // What the held particles hang from
        std::vector<std::string> mBodyBones;
        std::vector<float> mOffsets; // x16 a bone, column by column: from the cut cloth to the space of the bone
        std::vector<std::uint8_t> mJoints; // x4
        std::vector<float> mWeights; // x4

        // The outer side of the seen mesh, laid over the particles: vertex (column c, row r) is c * mDeep + r
        std::uint32_t mColumns = 0;
        std::uint32_t mRows = 0;
        std::uint32_t mWide = 0;
        std::uint32_t mDeep = 0;
        std::vector<float> mAcross; // a column
        std::vector<float> mDown; // a vertex
        std::vector<std::uint32_t> mColumnOf; // x4 a column
        std::vector<float> mColumnShare;
        std::vector<std::uint32_t> mRowOf; // x4 a vertex
        std::vector<float> mRowShare;
        std::vector<float> mOpen; // x2 a particle
        std::vector<float> mFold; // x3 a vertex
        std::vector<float> mLoose; // how far a vertex is let go, 0 to 1

        // Bones laid on it
        std::uint32_t mBonesAcross = 0;
        std::uint32_t mBonesDown = 0;
        std::vector<std::uint32_t> mBoneStart; // vertices each bone is the mean of
        std::vector<std::uint32_t> mBoneNear;
        std::vector<float> mBoneCut; // x12 a bone, row by row: where it stands in the cut cloth
        std::vector<float> mSeenRest; // x3
        std::vector<std::uint8_t> mHang; // x8: up to 4 bones of the body, then 4 of the cloth (counted after those)
        std::vector<float> mHangWeights; // x8

        std::size_t particles() const { return mFreedom.size(); }
        std::size_t vertices() const { return mLoose.size(); }
        std::size_t bones() const { return static_cast<std::size_t>(mBonesAcross) * mBonesDown; }
    };

    /// "NMCloth 07"
    std::string boneName(std::size_t bone);

    /// Reads a "<model>.cloth". Throws std::exception with what is wrong in it: afterwards every index is in range.
    Document parseDocument(std::string_view bytes);

    /// Reads a "<model>.cuts": lines of a key and a model. Returns the model of the first key that is a part of the
    /// lower-case id of the cuirass, "-" stands for no cuirass and "*" for any other. Empty when none fits.
    std::string findCut(std::string_view text, std::string_view cuirass);
}

#endif
