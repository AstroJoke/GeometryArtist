#pragma once
#include "GASpatialGrid.h"

#include <map>

namespace ga::spatial_scene
{
// Limits control scheduling, not geometric tolerance; zero disables a face/time trigger.
struct SubdivisionPolicy
{
    // Central defaults remain overridable per instance; real-model calibration is pending.
    static constexpr std::size_t kDefaultFaceLimit = 20'000;
    static constexpr double kDefaultBooleanTimeLimitMs = 100.0;
    static constexpr std::uint64_t kDefaultIdleSteps = 8;
    static constexpr unsigned kDefaultMaxDepth = 4;
    static constexpr std::size_t kDefaultMaxObjects = 4'096;
    static constexpr std::size_t kDefaultMaxSnapshotFaces = 200'000;

    unsigned maxDepth = kDefaultMaxDepth;
    std::size_t maxObjects = kDefaultMaxObjects;
    std::size_t maxSnapshotFaces = kDefaultMaxSnapshotFaces;
    double minChildExtent = 0.0;
    bool enabled = true;
    // Honor explicit host requests (one level by default); propagate deeper requests on commit.
    bool prepartitionOnLoad = true;
    std::size_t faceLimit = kDefaultFaceLimit;
    double booleanTimeLimitMs = kDefaultBooleanTimeLimitMs;
    std::uint64_t idleSteps = kDefaultIdleSteps;
};
enum class SubdivisionReason
{
    Overload,
    Prepartition
};
struct SubdivisionTicket
{
    ObjectId id = 0;
    std::uint64_t revision = 0;
    unsigned depth = 0;
    unsigned targetDepth = 1;
    std::uint64_t lastUsed = 0;
    SubdivisionReason reason = SubdivisionReason::Prepartition;
};
// Each foreground Boolean request advances one step; polling does not age objects.
// Calls are externally serialized; workers receive only a selected ticket and snapshot.
class DeferredSubdivision
{
public:
    explicit DeferredSubdivision(SubdivisionPolicy policy = {});
    void beginStep();
    void observe(const Object& object, std::size_t faces, double booleanMs, bool used, unsigned initialDepth = 0);
    void requestPrepartition(ObjectId id, unsigned targetDepth = 1);
    bool pending(std::size_t objectCount) const;
    void erase(ObjectId id);
    void clear();
    std::optional<SubdivisionTicket> select(std::size_t objectCount);
    bool current(const SubdivisionTicket& ticket) const;

private:
    struct State
    {
        SubdivisionTicket ticket;
        Bounds bounds;
        std::size_t faces = 0;
        bool overLimit = false;
        bool prepartitionRequested = false;
        std::uint64_t attemptedRevision = 0;
    };
    bool eligible(const State& state) const;
    SubdivisionPolicy policy_;
    std::uint64_t step_ = 0;
    std::map<ObjectId, State> states_;
};
} // namespace ga::spatial_scene
