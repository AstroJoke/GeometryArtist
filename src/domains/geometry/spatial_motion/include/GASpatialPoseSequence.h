#pragma once
#include "GAPoseSampling.h"
#include "IGASpatialMotionBackend.h"

#include <span>

enum class GASpatialPoseSequenceMode
{
    SampledMotion,
    IndependentPlacements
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
                          GASpatialPoseSequencePolicy policy = {});
    GASpatialPoseSequence(const GASpatialPoseSequence&) = default;
    GASpatialPoseSequence& operator=(const GASpatialPoseSequence&) = delete;
    std::size_t size() const noexcept
    {
        return samples_.size();
    }
    const ga::coordinates::RigidPose& pose(std::size_t index) const
    {
        return samples_.at(index);
    }
    GASpatialMotionRequest request(std::size_t index) const;

private:
    GASpatialGeometry source_;
    ga::coordinates::FrameId sourceFrame_;
    ga::coordinates::FrameTransformSnapshot parentToScene_;
    std::vector<ga::coordinates::RigidPose> samples_;
};
