#pragma once

#include "GASpatialPoseDiagnostics.h"
#include "GASpatialDisplayBridge.h"
#include "GASpatialOperandDisplay.h"
#include "GASpatialOperandSnapshot.h"
#include "GASpatialMeshSnapshot.h"

// The request owns its coordinate path and either waypoints or explicit operations.
struct GASpatialPreviewMotion
{
    ga::coordinates::FrameId sourceFrame;
    ga::coordinates::FrameTransformSnapshot parentToScene;
    std::vector<ga::coordinates::RigidPose> waypoints;
    GASpatialPoseSequencePolicy policy;
    std::vector<GASpatialPoseOperation> operations;
    // Applied once to the original operand mesh. Omit to use the backend's import policy.
    std::optional<GAGeometryInputPrecision> sourcePrecision;
    ga::coordinates::PoseInputPrecision posePrecision;
};
enum class GASpatialPreviewPoseStatus
{
    Idle,
    Preparing,
    Running,
    Completed,
    Failed,
    Cancelled,
    Stale
};
struct GASpatialTimingAggregate
{
    std::size_t count = 0;
    double totalMs = 0, maximumMs = 0;
};
struct GASpatialPoseTimings
{
    GASpatialTimingAggregate queue, ownerPreparation, backgroundPreparation, computation, publicationWait, publication,
        stepLatency;
};
struct GASpatialPreviewPoseState
{
    GASpatialPreviewPoseStatus status = GASpatialPreviewPoseStatus::Idle;
    std::size_t planned = 0, published = 0, waypoints = 0;
    std::optional<GASpatialPoseSequencePolicy> sampling;
    GASpatialPoseTimings timings;
    std::string message, displayError;
    std::optional<ga::session::StepClock::time_point> accepted, settled;
    std::optional<GASpatialPoseProgress> latest;
    std::optional<GASpatialPoseReport> report;
    std::size_t inputOperations = 0;
    std::optional<GAGeometryInputPrecision> sourcePrecision;
    ga::coordinates::PoseInputPrecision posePrecision;
    GASpatialPoseDiagnostics diagnostics;
};

enum class GASpatialWorkflowStep { Stock, Cutter, Toolpath, MachinedStock };
struct GASpatialWorkflowView
{
    ga::render::MeshFrame frame;
    std::optional<ga::spatial_scene::Bounds> bounds;
    std::string error;
};

// The owner submits immutable inputs and polls for published frames. Busy sessions reject new commands.
class GASpatialPreviewSession
{
public:
    GASpatialPreviewSession(std::shared_ptr<const IGASpatialGeometryBackend> backend,
                            GASpatialSessionPolicy policy = {}, ga::session::Wakeup wakeup = {},
                            std::shared_ptr<const IGASpatialMotionBackend> motion = {},
                            GASpatialPreviewDisplayPolicy displayPolicy = {},
                            GASpatialPoseDiagnosticPolicy diagnosticPolicy = {});
    ~GASpatialPreviewSession();
    GASpatialPreviewSession(const GASpatialPreviewSession&) = delete;
    GASpatialPreviewSession& operator=(const GASpatialPreviewSession&) = delete;
    bool load(std::shared_ptr<const GADataObject> data);
    bool load(std::shared_ptr<const GADataObject> data, GAGeometryInputPrecision precision);
    bool hasInitialStock() const;
    bool restoreInitialStock();
    bool mergePartitions();
    bool setStockPlacement(ga::coordinates::FrameTransformSnapshot placement);
    ga::coordinates::FrameTransformSnapshot stockPlacement() const;
    bool subtract(std::shared_ptr<const GADataObject> data);
    // Absolute scene placement of the original operand, prepared on the worker.
    bool placeOperand(std::shared_ptr<const GADataObject> data, ga::coordinates::FrameTransformSnapshot placement);
    bool repositionOperand(ga::coordinates::FrameTransformSnapshot placement);
    bool subtractPositionedOperand();
    // Settled endpoint of the most recently published cut, including a published miss.
    std::optional<GASpatialOperandSnapshot> captureOperand() const;
    std::optional<GASpatialOperandSnapshot> capturePositionedOperand() const;
    bool runPoses(std::shared_ptr<const GADataObject> data, GASpatialPreviewMotion motion);
    bool runNativePoses(GASpatialGeometry source, GASpatialPreviewMotion motion);
    // Increments for every accepted scene or operand change, including cuts that miss the stock.
    std::uint64_t requestRevision() const;
    GASpatialPreviewPoseState poseState() const;
    bool subdivide(unsigned depth = 1);
    bool poll();   // True when a new frame is available.
    void wait();   // For headless consumers draining background work.
    void cancel(); // Keep published work and discard unfinished operations.
    bool pending() const;
    std::optional<GASpatialOperandDisplay> operandDisplay() const;
    std::string operandDisplayError() const;
    GASpatialMeshSnapshot captureMesh() const;
    GASpatialMeshSnapshot captureWorldMesh() const;
    ga::render::MeshFrame frame() const;
    GASpatialWorkflowView workflowView(GASpatialWorkflowStep step) const;
    std::optional<ga::spatial_scene::Bounds> bounds() const;
    GASpatialDisplayStatistics displayStatistics() const;
    std::string error() const;

private:
    bool submit(std::shared_ptr<const GADataObject> data, bool replace,
                std::optional<GASpatialPreviewMotion> motion = {},
                std::optional<GAGeometryInputPrecision> precision = {}, GASpatialGeometry source = {});
    bool submitPlacement(std::shared_ptr<const GADataObject> data, GASpatialGeometry source,
                         ga::coordinates::FrameTransformSnapshot placement, bool cut);
    void settlePoseReport();
    class Impl;
    std::unique_ptr<Impl> impl_;
};
