#pragma once
#include "GASpatialBooleanSession.h"
#include "GASpatialPoseSequence.h"

enum class GASpatialPoseStatus
{
    Completed,
    Failed,
    Cancelled,
    Stale
};
struct GASpatialPoseProgress
{
    std::uint64_t sequence = 0;
    std::size_t index = 0;
    ga::coordinates::RigidPose pose;
    GASpatialStepReport step;
    GASpatialMotionOperation operation = GASpatialMotionOperation::Placement;
    ga::coordinates::Vector3 translation{};
    bool cut = true;
    std::optional<GASpatialTranslationEndpoints> translationEndpoints = std::nullopt;
};
struct GASpatialPoseOperationCounts
{
    std::size_t placements = 0, convexTranslations = 0, nonCutPlacements = 0;
};
struct GASpatialPoseReport
{
    std::uint64_t sequence = 0;
    GASpatialPoseStatus status = GASpatialPoseStatus::Failed;
    std::size_t planned = 0, published = 0;
    GASpatialStepStatistics totals;
    ga::session::StepClock::time_point started, completed;
    std::optional<GASpatialStepReport> lastStep;
    std::string message;
    GASpatialPoseOperationCounts plannedOperations, publishedOperations;
};
using GASpatialPoseCompletion = std::function<void(const GASpatialPoseReport&)>;
using GASpatialPoseProgressCallback = std::function<void(const GASpatialPoseProgress&)>;
// Domain runner owns its foreground queue, submitting the next sample only after publication.
// Preserve completed cuts on failure; no rollback. Owner-only, non-reentrant callbacks; read-only scene access.
class GASpatialPoseSession
{
public:
    GASpatialPoseSession(std::shared_ptr<const IGASpatialGeometryBackend> geometry,
                         std::shared_ptr<const IGASpatialMotionBackend> motion, GASpatialSessionPolicy policy = {},
                         ga::session::Wakeup wakeup = {});
    // A static-only session supports edits and differences without a motion backend.
    explicit GASpatialPoseSession(std::shared_ptr<const IGASpatialGeometryBackend> geometry,
                                  GASpatialSessionPolicy policy = {}, ga::session::Wakeup wakeup = {});
    ~GASpatialPoseSession();
    GASpatialPoseSession(const GASpatialPoseSession&) = delete;
    GASpatialPoseSession& operator=(const GASpatialPoseSession&) = delete;
    const GASpatialBooleanSession& scene() const;
    ga::spatial_scene::ObjectId insert(GASpatialGeometry geometry);
    bool erase(ga::spatial_scene::ObjectId id);
    void clear();
    bool submitDifference(GASpatialGeometry operand, GASpatialStepCompletion complete = {});
    void requestPrepartition(unsigned depth = 1);
    void setSubdivisionCompletion(GASpatialSubdivisionCompletion complete);
    bool start(std::shared_ptr<const GASpatialPoseSequence> sequence, GASpatialPoseCompletion complete,
               GASpatialPoseProgressCallback progress = {},
               ga::coordinates::FrameTransformSnapshot outputFromScene = {});
    bool poll();
    void wait();
    void cancel();
    bool active() const;
    bool pending() const;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
