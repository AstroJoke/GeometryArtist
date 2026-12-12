#include "GASpatialPoseSequence.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

using namespace ga::coordinates;
namespace
{
constexpr std::size_t MaximumSequenceSamples = 1'000'000;
void validateVector(Vector3 v)
{
    if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z))
        throw std::invalid_argument("Non-finite sequence translation");
}
RigidPose validated(RigidPose pose)
{
    validateVector(pose.translation);
    pose.rotation = normalized(pose.rotation);
    return pose;
}
void validateSequence(const GASpatialGeometry& source, const FrameTransformSnapshot& parent, std::size_t count,
                      std::size_t maximum)
{
    if (!source || !count || !maximum || maximum > MaximumSequenceSamples || count > maximum)
        throw std::invalid_argument("Invalid pose sequence or sample budget");
    // Validate edges separately, preserving exact large-coordinate cancellation without double composition.
    for (const auto& edge : parent.steps)
        (void)validated(edge.localToParent);
}
} // namespace
GASpatialPoseSequence::GASpatialPoseSequence(GASpatialGeometry source, FrameId sourceFrame,
                                             FrameTransformSnapshot parentToScene, std::span<const RigidPose> waypoints,
                                             GASpatialPoseSequencePolicy policy, PoseInputPrecision precision)
    : precision_(precision)
    , source_(std::move(source))
    , sourceFrame_(sourceFrame)
    , parentToScene_(std::move(parentToScene))
{
    validateSequence(source_, parentToScene_, waypoints.size(), policy.maximumSamples);
    if (policy.mode == GASpatialPoseSequenceMode::IndependentPlacements)
    {
        operations_.reserve(waypoints.size());
        for (auto pose : waypoints)
            operations_.push_back({validated(pose)});
        return;
    }
    if (policy.mode != GASpatialPoseSequenceMode::SampledMotion)
        throw std::invalid_argument("Waypoint input requires a waypoint sequence mode");
    for (auto pose : samplePoseMotion(waypoints.front(), waypoints.front(), policy.sampling))
        operations_.push_back({pose});
    for (std::size_t i = 1; i < waypoints.size(); ++i)
    {
        auto sampling = policy.sampling;
        const auto remaining = policy.maximumSamples - operations_.size();
        sampling.maximumSegments = std::min(sampling.maximumSegments, std::max(remaining, std::size_t{1}));
        auto segment = samplePoseMotion(waypoints[i - 1], waypoints[i], sampling);
        const auto added = segment.size() - 1;
        if (added > remaining)
            throw std::length_error("Pose sequence exceeds its total sample budget");
        // Only connected sampling drops shared endpoints; independent operations retain order and duplicates.
        for (auto it = segment.begin() + 1; it != segment.end(); ++it)
            operations_.push_back({*it});
    }
}
GASpatialPoseSequence::GASpatialPoseSequence(GASpatialGeometry source, FrameId sourceFrame,
                                             FrameTransformSnapshot parentToScene,
                                             std::span<const GASpatialPoseOperation> operations,
                                             std::size_t maximumSamples, PoseInputPrecision precision)
    : precision_(precision)
    , source_(std::move(source))
    , sourceFrame_(sourceFrame)
    , parentToScene_(std::move(parentToScene))
{
    validateSequence(source_, parentToScene_, operations.size(), maximumSamples);
    operations_.reserve(operations.size());
    for (auto op : operations)
    {
        op.pose = validated(op.pose);
        if (!op.cut && op.operation != GASpatialMotionOperation::Placement)
            throw std::invalid_argument("Non-cutting sequence steps must be placements");
        validateVector(op.translation);
        if (op.operation != GASpatialMotionOperation::Placement &&
            op.operation != GASpatialMotionOperation::ConvexTranslation)
            throw std::invalid_argument("Unknown sequence operation");
        if (op.operation == GASpatialMotionOperation::Placement &&
            (op.translation.x != 0 || op.translation.y != 0 || op.translation.z != 0))
            throw std::invalid_argument("Placement cannot ignore displacement");
        if (op.translationEndpoints)
        {
            if (op.operation != GASpatialMotionOperation::ConvexTranslation || op.translation.x != 0 ||
                op.translation.y != 0 || op.translation.z != 0)
                throw std::invalid_argument("Endpoint operation requires convex translation and zero displacement");
            validateVector(op.translationEndpoints->from);
            validateVector(op.translationEndpoints->to);
        }
        operations_.push_back(op);
    }
}
GASpatialMotionRequest GASpatialPoseSequence::request(std::size_t index) const
{
    const auto& op = operations_.at(index);
    GASpatialMotionRequest result;
    result.source = source_;
    result.localToScene = parentToScene_;
    result.localToScene.from = sourceFrame_;
    result.localToScene.steps.insert(result.localToScene.steps.begin(), {op.pose, false, precision_});
    result.operation = op.operation;
    result.translation = op.translation;
    result.translationEndpoints = op.translationEndpoints;
    result.translationDenominator = precision_.translationDenominator;
    return result;
}
