#include "GADemoRunReport.h"

#include "GASpatialPoseReportWriter.h"

#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace
{
constexpr unsigned ReportSchema = 1;
constexpr std::array<const char*, static_cast<std::size_t>(GADemoRunStage::Count)> StageNames{
    "recipe", "planning", "loading", "partitioning", "cutting_and_display"};
std::optional<double> duration(GADemoRunRecorder::Clock::time_point a, GADemoRunRecorder::Clock::time_point b)
{
    if (b < a)
        return {};
    return std::chrono::duration<double, std::milli>(b - a).count();
}
std::ostringstream stream()
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(17);
    return out;
}
std::string quote(std::string_view text)
{
    auto out = stream();
    out << '"';
    for (unsigned char c : text)
    {
        if (c == '"' || c == '\\')
            out << '\\' << c;
        else if (c < 0x20)
            out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << unsigned(c) << std::dec;
        else
            out << char(c);
    }
    out << '"';
    return out.str();
}
const char* statusName(GADemoRunStatus status)
{
    switch (status)
    {
    case GADemoRunStatus::Completed:
        return "completed";
    case GADemoRunStatus::Cancelled:
        return "cancelled";
    case GADemoRunStatus::Failed:
        return "failed";
    default:
        throw std::invalid_argument("Demo report requires a settled terminal state");
    }
}
void number(std::ostream& out, std::optional<double> value)
{
    if (value && std::isfinite(*value))
        out << *value;
    else
        out << "null";
}
void fields(std::ostream& out, const GADemoReportFields& values)
{
    out << '{';
    bool first = true;
    for (const auto& [name, value] : values)
    {
        if (!first)
            out << ", ";
        first = false;
        out << quote(name) << ": ";
        std::visit(
            [&](const auto& v)
            {
                using T = std::decay_t<decltype(v)>;
                if constexpr (std::is_same_v<T, std::string>)
                    out << quote(v);
                else if constexpr (std::is_same_v<T, bool>)
                    out << (v ? "true" : "false");
                else if constexpr (std::is_same_v<T, double>)
                    number(out, v);
                else
                    out << v;
            },
            value);
    }
    out << '}';
}
} // namespace
bool gaDemoReportTerminal(GADemoRunStatus status) noexcept
{
    return status == GADemoRunStatus::Completed || status == GADemoRunStatus::Cancelled ||
           status == GADemoRunStatus::Failed;
}

void GADemoRunRecorder::metadata(GADemoRunMetadata metadata)
{
    if (report_.status == GADemoRunStatus::Running)
        report_.metadata = std::move(metadata);
}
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

void GADemoRunRecorder::planningStatistics(GADemoReportFields values)
{
    report_.planningStatistics = std::move(values);
}

void GADemoRunRecorder::settle(const GASpatialPreviewSession& preview, GADemoRunStatus status, std::string message)
{
    if (stage_ == GADemoRunStage::Cutting)
    {
        report_.pose = preview.poseState();
        const auto& pose = *report_.pose;
        if (status == GADemoRunStatus::Completed)
        {
            if (pose.status == GASpatialPreviewPoseStatus::Cancelled)
                status = GADemoRunStatus::Cancelled;
            else if (pose.status != GASpatialPreviewPoseStatus::Completed || !pose.displayError.empty())
                status = GADemoRunStatus::Failed;
            message = pose.displayError.empty() ? pose.message : pose.displayError;
        }
    }
    finish(status, std::move(message));
}

std::string gaDemoReportJson(const GADemoRunReport& report)
{
    const auto status = statusName(report.status);
    auto out = stream();
    out << "{\n  \"schema_version\": " << ReportSchema
        << ",\n  \"kind\": \"cutting_demo\",\n  \"scenario\": " << quote(report.metadata.scenario)
        << ",\n  \"status\": " << quote(status) << ",\n  \"message\": " << quote(report.message)
        << ",\n  \"parameters\": ";
    fields(out, report.metadata.parameters);
    out << ",\n  \"planning_statistics\": ";
    fields(out, report.planningStatistics);
    out << ",\n  \"request_to_settled_ms\": ";
    number(out, report.requestToSettledMs);
    out << ",\n  \"phase_wall_ms\": {";
    for (std::size_t i = 0; i < StageNames.size(); ++i)
    {
        if (i)
            out << ", ";
        out << quote(StageNames[i]) << ": ";
        number(out, report.phaseWallMs[i]);
    }
    out << "},\n  \"pose_report\": ";
    if (report.pose && gaPoseReportTerminal(report.pose->status))
        out << gaPoseReportJson(*report.pose);
    else
        out << "null";
    out << "\n}\n";
    return out.str();
}
std::string gaDemoReportMarkdown(const GADemoRunReport& report)
{
    auto out = stream();
    out << "# Demo summary\n\n"
        << "Status: " << statusName(report.status) << "\n\n"
        << "| Phase | Wall time (ms) |\n|---|---:|\n";
    for (std::size_t i = 0; i < StageNames.size(); ++i)
    {
        out << "| " << StageNames[i] << " | ";
        number(out, report.phaseWallMs[i]);
        out << " |\n";
    }
    out << "\nTotal: ";
    number(out, report.requestToSettledMs);
    out << " ms\n\nSkipped phases are null. Cutting includes display drain. "
           "The pose report measures work within those phases.\n\n## Run details\n\n";
    std::istringstream json(gaDemoReportJson(report));
    std::string line;
    while (std::getline(json, line))
        out << "    " << line << '\n';
    return out.str();
}
