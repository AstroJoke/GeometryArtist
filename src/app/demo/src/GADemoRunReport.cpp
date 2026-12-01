#include "GADemoRunReport.h"

#include <stdexcept>
#include <utility>

namespace
{
std::optional<double> duration(GADemoRunRecorder::Clock::time_point a, GADemoRunRecorder::Clock::time_point b)
{
    if (b < a)
        return {};
    return std::chrono::duration<double, std::milli>(b - a).count();
}
bool gaDemoReportTerminal(GADemoRunStatus status) noexcept
{
    return status == GADemoRunStatus::Completed || status == GADemoRunStatus::Cancelled ||
           status == GADemoRunStatus::Failed;
}
} // namespace

void GADemoRunRecorder::start(GADemoRunMetadata metadata, GADemoRunStage stage, Clock::time_point now)
{
    if (static_cast<std::size_t>(stage) >= static_cast<std::size_t>(GADemoRunStage::Count))
        throw std::invalid_argument("Invalid demo phase");
    report_ = {};
    report_.metadata = std::move(metadata);
    report_.status = GADemoRunStatus::Running;
    started_ = stageStarted_ = now;
    stage_ = stage;
}
void GADemoRunRecorder::closeStage(Clock::time_point now)
{
    if (stage_)
        report_.phaseWallMs.at(static_cast<std::size_t>(*stage_)) = duration(stageStarted_, now);
}
void GADemoRunRecorder::enter(GADemoRunStage stage, Clock::time_point now)
{
    if (report_.status != GADemoRunStatus::Running ||
        static_cast<std::size_t>(stage) >= static_cast<std::size_t>(GADemoRunStage::Count))
        throw std::logic_error("Invalid demo phase transition");
    closeStage(now);
    stage_ = stage;
    stageStarted_ = now;
}
void GADemoRunRecorder::finish(GADemoRunStatus status, std::string message, Clock::time_point now)
{
    if (report_.status != GADemoRunStatus::Running || !gaDemoReportTerminal(status))
        return;
    closeStage(now);
    stage_.reset();
    report_.status = status;
    report_.message = std::move(message);
    report_.requestToSettledMs = duration(started_, now);
}

void GADemoRunRecorder::finishCut(const GASpatialPreviewPoseState& pose)
{
    if (pose.status == GASpatialPreviewPoseStatus::Cancelled)
        finish(GADemoRunStatus::Cancelled, pose.message);
    else if (pose.status != GASpatialPreviewPoseStatus::Completed || !pose.displayError.empty())
        finish(GADemoRunStatus::Failed, pose.displayError.empty() ? pose.message : pose.displayError);
    else
        finish(GADemoRunStatus::Completed);
}
