#pragma once
#include "GATaskQueue.h"
#include "GASpatialOctree.h"
#include "GASpatialSubdivisionPolicy.h"
#include "IGASpatialGeometryBackend.h"

#include <functional>
#include <memory>
#include <optional>
#include <vector>

inline constexpr std::size_t GAAutomaticSpatialWorkerLimit = 0;
struct GASpatialSessionPolicy
{
    ga::session::SessionPolicy queue;
    std::size_t maxWorkers = GAAutomaticSpatialWorkerLimit;
    ga::spatial_scene::SubdivisionPolicy subdivision;
    GASpatialCandidateFilterPolicy candidateFilter;
};
enum class GASpatialStepStatus
{
    Published,
    Failed,
    Cancelled,
    Stale
};
struct GASpatialStepStatistics
{
    std::size_t candidates = 0, visitedCells = 0, testedObjects = 0;
    std::size_t preparedBoundsRejected = 0;
    std::size_t preparedWorkers = 0, usedWorkers = 0;
    std::size_t booleans = 0, updated = 0, erased = 0;
    std::size_t halfspacePlanes = 0, halfspaceTested = 0, halfspaceRejected = 0;
    std::size_t filterFailures = 0, booleanCandidates = 0;
    double filterPreparationMs = 0, filterEvaluationMs = 0;
};
struct GASpatialStepReport
{
    ga::session::StepTicket ticket;
    GASpatialStepStatus status = GASpatialStepStatus::Failed;
    ga::session::StepTimeline timeline;
    ga::session::StepClock::time_point completed;
    std::uint64_t sceneRevision = 0;
    GASpatialStepStatistics statistics;
    std::string message;
};
using GASpatialStepCompletion = std::function<void(const GASpatialStepReport&)>;
struct GASpatialSubdivisionReport
{
    ga::spatial_scene::SubdivisionTicket ticket;
    GASpatialStepStatus status = GASpatialStepStatus::Failed;
    ga::session::StepTimeline timeline;
    ga::session::StepClock::time_point completed;
    std::uint64_t sceneRevision = 0;
    std::vector<ga::spatial_scene::ObjectId> children;
    std::string message;
};
using GASpatialSubdivisionCompletion = std::function<void(const GASpatialSubdivisionReport&)>;
struct GASpatialBody
{
    ga::spatial_scene::Object object;
    GASpatialGeometry geometry;
};
// Owner-thread API; callbacks must not re-enter. Workers only access snapshots.
class GASpatialBooleanSession
{
public:
    explicit GASpatialBooleanSession(std::shared_ptr<const IGASpatialGeometryBackend> backend,
                                     GASpatialSessionPolicy policy = {}, ga::session::Wakeup wakeup = {});
    ~GASpatialBooleanSession();
    GASpatialBooleanSession(const GASpatialBooleanSession&) = delete;
    GASpatialBooleanSession& operator=(const GASpatialBooleanSession&) = delete;
    ga::spatial_scene::ObjectId insert(GASpatialGeometry geometry);
    bool erase(ga::spatial_scene::ObjectId id);
    void clear();
    std::optional<GASpatialBody> get(ga::spatial_scene::ObjectId id) const;
    std::vector<ga::spatial_scene::ObjectId> ids() const;
    std::uint64_t revision() const;
    std::optional<ga::spatial_scene::OctreeCell> cell(ga::spatial_scene::ObjectId id) const;
    // Target depth is measured from each fixed root. Zero withdraws the request.
    void requestPrepartition(unsigned targetDepth = 1);
    void setSubdivisionCompletion(GASpatialSubdivisionCompletion complete);
    std::optional<ga::session::StepTicket> submitDifference(GASpatialGeometry operand,
                                                            GASpatialStepCompletion complete);
    std::optional<ga::session::StepTicket>
    submitPreparedDifference(std::shared_ptr<const IGASpatialOperandPreparation> operand,
                             GASpatialStepCompletion complete);
    bool poll();
    void wait();
    void cancel();
    bool pending() const;
    bool betweenSteps() const;
    static bool openMpEnabled() noexcept;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
