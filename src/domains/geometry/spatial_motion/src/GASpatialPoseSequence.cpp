#include "GASpatialPoseSequence.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

using namespace ga::coordinates;
namespace
{
constexpr std::size_t MaximumSequenceSamples = 1'000'000;
}

GASpatialPoseSequence::GASpatialPoseSequence(GASpatialGeometry source, FrameId sourceFrame,
                                             FrameTransformSnapshot parentToScene, std::span<const RigidPose> waypoints,
                                             GASpatialPoseSequencePolicy policy)
    : source_(std::move(source))
    , sourceFrame_(sourceFrame)
    , parentToScene_(std::move(parentToScene))
{
    if (!source_ || waypoints.empty() || !policy.maximumSamples || policy.maximumSamples > MaximumSequenceSamples ||
        waypoints.size() > policy.maximumSamples)
        throw std::invalid_argument("Invalid pose sequence or sample budget");
    for (const auto& edge : parentToScene_.steps)
    {
        const auto& t = edge.localToParent.translation;
        if (!std::isfinite(t.x) || !std::isfinite(t.y) || !std::isfinite(t.z))
            throw std::invalid_argument("Non-finite parent translation");
        (void)normalized(edge.localToParent.rotation);
    }
    samples_ = samplePoseMotion(waypoints.front(), waypoints.front(), policy.sampling);
    for (std::size_t i = 1; i < waypoints.size(); ++i)
    {
        auto sampling = policy.sampling;
        const auto remaining = policy.maximumSamples - samples_.size();
        sampling.maximumSegments = std::min(sampling.maximumSegments, std::max(remaining, std::size_t{1}));
        const auto segment = samplePoseMotion(waypoints[i - 1], waypoints[i], sampling);
        if (segment.size() - 1 > remaining)
            throw std::length_error("Pose sequence exceeds its total sample budget");
        samples_.insert(samples_.end(), segment.begin() + 1, segment.end());
    }
}
GASpatialMotionRequest GASpatialPoseSequence::request(std::size_t index) const
{
    GASpatialMotionRequest result;
    result.source = source_;
    result.localToScene = parentToScene_;
    result.localToScene.from = sourceFrame_;
    result.localToScene.steps.insert(result.localToScene.steps.begin(), {samples_.at(index), false, {}});
    return result;
}
