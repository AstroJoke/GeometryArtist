#pragma once
#include "GASpatialPoseSession.h"

#include <span>
#include <vector>

struct GASpatialPoseDiagnosticPolicy
{
    static constexpr std::size_t DefaultSlowSteps = 32;
    static constexpr std::size_t MaximumSlowSteps = 1024;
    std::size_t maximumSlowSteps = DefaultSlowSteps; // Zero disables retention.
};
struct GASpatialSlowStep
{
    std::uint64_t sequence = 0, sceneRevision = 0;
    std::size_t index = 0;
    GASpatialStepStatus status = GASpatialStepStatus::Failed;
    GASpatialMotionOperation operation = GASpatialMotionOperation::Placement;
    double latencyMs = 0;
    ga::session::StepTimeline timeline;
    ga::session::StepClock::time_point completed;
    GASpatialStepStatistics statistics;
    bool cut = true;
};
// Bounded diagnostic values only, no mesh/source leases or unbounded messages.
class GASpatialPoseDiagnostics
{
public:
    GASpatialPoseDiagnostics(GASpatialPoseDiagnosticPolicy policy = {});
    void record(const GASpatialPoseProgress& progress);
    void clear() noexcept;
    std::span<const GASpatialSlowStep> slowest() const noexcept
    {
        return records_;
    }
    std::size_t limit() const noexcept
    {
        return limit_;
    }
    std::size_t observed() const noexcept
    {
        return observed_;
    }
    std::size_t untimed() const noexcept
    {
        return untimed_;
    }
    std::size_t omitted() const noexcept
    {
        return observed_ - untimed_ - records_.size();
    }

private:
    std::size_t limit_, observed_ = 0, untimed_ = 0;
    std::vector<GASpatialSlowStep> records_;
};
