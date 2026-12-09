#include "GASpatialPoseDiagnostics.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

GASpatialPoseDiagnostics::GASpatialPoseDiagnostics(GASpatialPoseDiagnosticPolicy policy)
    : limit_(policy.maximumSlowSteps)
{
    if (limit_ > GASpatialPoseDiagnosticPolicy::MaximumSlowSteps)
        throw std::invalid_argument("Slow-step diagnostic limit exceeds the supported bound");
    records_.reserve(limit_);
}
void GASpatialPoseDiagnostics::clear() noexcept
{
    observed_ = untimed_ = 0;
    records_.clear();
}
void GASpatialPoseDiagnostics::record(const GASpatialPoseProgress& progress)
{
    ++observed_;
    const auto& step = progress.step;
    const double latency = std::chrono::duration<double, std::milli>(step.completed - step.timeline.submitted).count();
    if (step.completed < step.timeline.submitted || !std::isfinite(latency))
    {
        ++untimed_;
        return;
    }
    if (!limit_)
        return;
    GASpatialSlowStep row{progress.sequence, step.sceneRevision, progress.index, step.status,     progress.operation,
                          latency,           step.timeline,      step.completed, step.statistics, progress.cut};
    // Keep descending latency, retaining earlier observations for ties.
    const auto at = std::find_if(records_.begin(), records_.end(),
                                 [&](const auto& existing)
                                 {
                                     return existing.latencyMs < latency;
                                 });
    const auto index = static_cast<std::size_t>(at - records_.begin());
    if (index == limit_)
        return;
    if (records_.size() == limit_)
        records_.pop_back();
    records_.insert(records_.begin() + index, row);
}
