#pragma once
#include "GASpatialPreviewSession.h"

#include <array>
#include <map>
#include <variant>
using GADemoReportValue = std::variant<std::uint64_t, double, bool, std::string>;
using GADemoReportFields = std::map<std::string, GADemoReportValue>;
struct GADemoRunMetadata
{
    std::string scenario;
    GADemoReportFields parameters;
};
enum class GADemoRunStatus
{
    Idle,
    Running,
    Completed,
    Cancelled,
    Failed
};
enum class GADemoRunStage : std::size_t
{
    Recipe,
    Planning,
    Loading,
    Partitioning,
    Cutting,
    Count
};
struct GADemoRunReport
{
    GADemoRunMetadata metadata;
    GADemoRunStatus status = GADemoRunStatus::Idle;
    // Owner-observed wall time includes pending display work. Skipped stages have no value.
    std::array<std::optional<double>, static_cast<std::size_t>(GADemoRunStage::Count)> phaseWallMs{};
    std::optional<double> requestToSettledMs;
    std::string message;
    GADemoReportFields planningStatistics;
    // The settled snapshot belongs to the cut sequence started by this demo.
    std::optional<GASpatialPreviewPoseState> pose;
};
class GADemoRunRecorder
{
public:
    using Clock = ga::session::StepClock;
    void start(GADemoRunMetadata metadata, GADemoRunStage stage, Clock::time_point now = Clock::now());
    void metadata(GADemoRunMetadata metadata);
    void enter(GADemoRunStage stage, Clock::time_point now = Clock::now());
    void finish(GADemoRunStatus status, std::string message = {}, Clock::time_point now = Clock::now());
    void planningStatistics(GADemoReportFields values);
    void settle(const GASpatialPreviewSession& preview, GADemoRunStatus status, std::string message);
    const GADemoRunReport& report() const noexcept
    {
        return report_;
    }

private:
    void closeStage(Clock::time_point now);
    GADemoRunReport report_;
    Clock::time_point started_{}, stageStarted_{};
    std::optional<GADemoRunStage> stage_;
};

bool gaDemoReportTerminal(GADemoRunStatus status) noexcept;
std::string gaDemoReportJson(const GADemoRunReport& report);
std::string gaDemoReportMarkdown(const GADemoRunReport& report);
