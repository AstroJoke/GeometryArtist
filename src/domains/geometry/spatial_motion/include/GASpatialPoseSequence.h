#pragma once
#include "GAPoseSampling.h"
#include "IGASpatialMotionBackend.h"

#include <span>

enum class GASpatialPoseSequenceMode
{
    SampledMotion,
    IndependentPlacements,
    ExplicitOperations
};

// The displacement is measured in scene coordinates from the supplied starting pose.
struct GASpatialPoseOperation
{
    ga::coordinates::RigidPose pose;
    GASpatialMotionOperation operation = GASpatialMotionOperation::Placement;
    ga::coordinates::Vector3 translation{};
    bool cut = true;
    // Original scene-space positions for an explicit fixed-orientation sweep.
    std::optional<GASpatialTranslationEndpoints> translationEndpoints = std::nullopt;
};

struct GASpatialPoseSequencePolicy
{
    static constexpr std::size_t DefaultMaximumSamples = 65'536;
    ga::coordinates::PoseSamplingPolicy sampling;
    std::size_t maximumSamples = DefaultMaximumSamples;
    GASpatialPoseSequenceMode mode = GASpatialPoseSequenceMode::SampledMotion;
};
// Immutable replayable samples. Place the original source each time, never cumulatively transform it.
// Poses map source-local coordinates to parentToScene.from, then follow the captured edges into the scene.
class GASpatialPoseSequence
{
public:
    GASpatialPoseSequence(GASpatialGeometry source, ga::coordinates::FrameId sourceFrame,
                          ga::coordinates::FrameTransformSnapshot parentToScene,
                          std::span<const ga::coordinates::RigidPose> waypoints,
                          GASpatialPoseSequencePolicy policy = {}, ga::coordinates::PoseInputPrecision precision = {});
    GASpatialPoseSequence(GASpatialGeometry source, ga::coordinates::FrameId sourceFrame,
                          ga::coordinates::FrameTransformSnapshot parentToScene,
                          std::span<const GASpatialPoseOperation> operations, std::size_t maximumSamples,
                          ga::coordinates::PoseInputPrecision precision = {});
    GASpatialPoseSequence(const GASpatialPoseSequence&) = default;
    GASpatialPoseSequence& operator=(const GASpatialPoseSequence&) = delete;
    std::size_t size() const noexcept
    {
        return operations_.size();
    }
    const ga::coordinates::RigidPose& pose(std::size_t index) const
    {
        return operation(index).pose;
    }
    const GASpatialPoseOperation& operation(std::size_t index) const
    {
        return operations_.at(index);
    }
    GASpatialMotionRequest request(std::size_t index) const;

private:
    ga::coordinates::PoseInputPrecision precision_;
    GASpatialGeometry source_;
    ga::coordinates::FrameId sourceFrame_;
    ga::coordinates::FrameTransformSnapshot parentToScene_;
    std::vector<GASpatialPoseOperation> operations_;
};
