#include "GASpatialPoseReportWriter.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace
{
using Time = ga::session::StepClock::time_point;
constexpr unsigned ReportSchema = 1;
constexpr unsigned CsvSchema = 2;

std::optional<double> duration(std::optional<Time> begin, std::optional<Time> end)
{
    if (!begin || !end || *end < *begin)
        return {};
    const double ms = std::chrono::duration<double, std::milli>(*end - *begin).count();
    return std::isfinite(ms) ? std::optional(ms) : std::nullopt;
}
void accumulate(GASpatialTimingAggregate& total, std::optional<Time> begin, std::optional<Time> end)
{
    if (auto ms = duration(begin, end))
    {
        ++total.count;
        total.totalMs += *ms;
        total.maximumMs = std::max(total.maximumMs, *ms);
    }
}
std::ostringstream stream()
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(17);
    return out;
}
std::string quoted(const std::string& text)
{
    auto out = stream();
    out << '"';
    for (unsigned char c : text)
    {
        switch (c)
        {
        case '"':
            out << "\\\"";
            break;
        case '\\':
            out << "\\\\";
            break;
        case '\n':
            out << "\\n";
            break;
        case '\r':
            out << "\\r";
            break;
        case '\t':
            out << "\\t";
            break;
        default:
            if (c < 0x20)
                out << "\\u" << std::hex << std::setw(4) << std::setfill('0') << unsigned(c) << std::dec;
            else
                out << char(c);
        }
    }
    out << '"';
    return out.str();
}
const char* status(GASpatialPreviewPoseStatus value)
{
    switch (value)
    {
    case GASpatialPreviewPoseStatus::Completed:
        return "completed";
    case GASpatialPreviewPoseStatus::Failed:
        return "failed";
    case GASpatialPreviewPoseStatus::Cancelled:
        return "cancelled";
    case GASpatialPreviewPoseStatus::Stale:
        return "stale";
    default:
        throw std::invalid_argument("Pose report requires a terminal state");
    }
}
const char* mode(GASpatialPoseSequenceMode value)
{
    switch (value)
    {
    case GASpatialPoseSequenceMode::SampledMotion:
        return "sampled_motion";
    case GASpatialPoseSequenceMode::IndependentPlacements:
        return "independent_placements";
    case GASpatialPoseSequenceMode::ExplicitOperations:
        return "explicit_operations";
    default:
        return "invalid";
    }
}
void counts(std::ostream& out, const GASpatialPoseOperationCounts& value)
{
    out << "{\"placements\": " << value.placements << ", \"convex_translations\": " << value.convexTranslations
        << ", \"noncut_placements\": " << value.nonCutPlacements << '}';
}
void number(std::ostream& out, std::optional<double> value)
{
    if (value && std::isfinite(*value))
        out << *value;
    else
        out << "null";
}
struct TimingRow
{
    const char* name;
    GASpatialTimingAggregate GASpatialPoseTimings::* member;
};
constexpr TimingRow TimingRows[] = {{"queue", &GASpatialPoseTimings::queue},
                                    {"owner_preparation", &GASpatialPoseTimings::ownerPreparation},
                                    {"background_preparation", &GASpatialPoseTimings::backgroundPreparation},
                                    {"computation", &GASpatialPoseTimings::computation},
                                    {"publication_wait", &GASpatialPoseTimings::publicationWait},
                                    {"publication", &GASpatialPoseTimings::publication},
                                    {"step_latency", &GASpatialPoseTimings::stepLatency}};
struct CounterRow
{
    const char* name;
    std::size_t GASpatialStepStatistics::* member;
};
constexpr CounterRow CounterRows[] = {{"candidates", &GASpatialStepStatistics::candidates},
                                      {"visited_cells", &GASpatialStepStatistics::visitedCells},
                                      {"tested_objects", &GASpatialStepStatistics::testedObjects},
                                      {"bounds_rejected", &GASpatialStepStatistics::preparedBoundsRejected},
                                      {"halfspace_planes", &GASpatialStepStatistics::halfspacePlanes},
                                      {"halfspace_tested", &GASpatialStepStatistics::halfspaceTested},
                                      {"halfspace_rejected", &GASpatialStepStatistics::halfspaceRejected},
                                      {"filter_failures", &GASpatialStepStatistics::filterFailures},
                                      {"boolean_candidates", &GASpatialStepStatistics::booleanCandidates},
                                      {"booleans", &GASpatialStepStatistics::booleans},
                                      {"prepared_workers_sum", &GASpatialStepStatistics::preparedWorkers},
                                      {"used_workers_sum", &GASpatialStepStatistics::usedWorkers},
                                      {"updated", &GASpatialStepStatistics::updated},
                                      {"erased", &GASpatialStepStatistics::erased}};
const char* stepStatus(GASpatialStepStatus value)
{
    switch (value)
    {
    case GASpatialStepStatus::Published:
        return "published";
    case GASpatialStepStatus::Cancelled:
        return "cancelled";
    case GASpatialStepStatus::Stale:
        return "stale";
    default:
        return "failed";
    }
}
const char* operationName(GASpatialMotionOperation value)
{
    return value == GASpatialMotionOperation::ConvexTranslation ? "convex_translation" : "placement";
}
GASpatialPoseTimings stepTimings(const GASpatialSlowStep& row)
{
    GASpatialStepReport step;
    step.timeline = row.timeline;
    step.completed = row.completed;
    GASpatialPoseTimings result;
    gaAccumulatePoseTimings(result, step);
    return result;
}
void diagnostics(std::ostream& out, const GASpatialPoseDiagnostics& value)
{
    out << "{\"retained_limit\": " << value.limit() << ", \"observed_steps\": " << value.observed()
        << ", \"untimed_steps\": " << value.untimed() << ", \"omitted_timed_steps\": " << value.omitted()
        << ", \"steps\": [";
    bool first = true;
    for (const auto& row : value.slowest())
    {
        if (!first)
            out << ',';
        first = false;
        out << "{\"sequence\": " << row.sequence << ", \"index\": " << row.index
            << ", \"scene_revision\": " << row.sceneRevision << ", \"status\": " << quoted(stepStatus(row.status))
            << ", \"operation\": " << quoted(operationName(row.operation))
            << ", \"cut\": " << (row.cut ? "true" : "false") << ", \"timings_ms\": {";
        const auto timings = stepTimings(row);
        bool firstTiming = true;
        for (auto field : TimingRows)
        {
            if (!firstTiming)
                out << ',';
            firstTiming = false;
            const auto& timing = timings.*(field.member);
            out << quoted(field.name) << ": ";
            number(out, timing.count ? std::optional(timing.totalMs) : std::nullopt);
        }
        out << "}, \"counters\": {";
        bool firstCounter = true;
        for (auto field : CounterRows)
        {
            if (!firstCounter)
                out << ',';
            firstCounter = false;
            out << quoted(field.name) << ": " << row.statistics.*(field.member);
        }
        out << "}}";
    }
    out << "], \"semantics\": \"Slowest completed callbacks by submitted-to-completed wall latency, descending; "
           "ties retain earlier observations. Includes misses and failed/cancelled callbacks. "
           "Not a complete trace or percentile sample; not input-to-photon latency.\"}";
}
} // namespace
bool gaPoseReportTerminal(GASpatialPreviewPoseStatus state) noexcept
{
    return state == GASpatialPreviewPoseStatus::Completed || state == GASpatialPreviewPoseStatus::Failed ||
           state == GASpatialPreviewPoseStatus::Cancelled || state == GASpatialPreviewPoseStatus::Stale;
}
void gaAccumulatePoseTimings(GASpatialPoseTimings& totals, const GASpatialStepReport& step)
{
    const auto& t = step.timeline;
    accumulate(totals.queue, t.submitted, t.prepareStarted);
    accumulate(totals.ownerPreparation, t.prepareStarted, t.prepared);
    accumulate(totals.backgroundPreparation, t.computeStarted, t.backgroundPrepared);
    accumulate(totals.computation, t.backgroundPrepared ? t.backgroundPrepared : t.computeStarted, t.computed);
    accumulate(totals.publicationWait, t.computed, t.publishStarted);
    accumulate(totals.publication, t.publishStarted, step.completed);
    accumulate(totals.stepLatency, t.submitted, step.completed);
}
std::string gaPoseReportJson(const GASpatialPreviewPoseState& s)
{
    auto out = stream();
    out << "{\n  \"schema_version\": " << ReportSchema << ",\n  \"kind\": "
        << quoted(s.sampling && s.sampling->mode == GASpatialPoseSequenceMode::ExplicitOperations
                      ? "explicit_pose_operations"
                      : "sampled_pose_cut")
        << ",\n  \"status\": " << quoted(status(s.status)) << ",\n  \"message\": " << quoted(s.message)
        << ",\n  \"display_error\": " << quoted(s.displayError) << ",\n  \"waypoints\": " << s.waypoints
        << ",\n  \"input_operations\": " << s.inputOperations << ",\n  \"planned\": " << s.planned
        << ",\n  \"published\": " << s.published << ",\n  \"sequence\": ";
    if (s.report)
        out << s.report->sequence;
    else
        out << "null";
    out << ",\n  \"request_to_settled_ms\": ";
    number(out, duration(s.accepted, s.settled));
    out << ",\n  \"domain_sequence_ms\": ";
    number(out, s.report ? duration(s.report->started, s.report->completed) : std::nullopt);
    out << ",\n  \"sampling\": ";
    if (s.sampling)
    {
        const bool independent = s.sampling->mode != GASpatialPoseSequenceMode::SampledMotion;
        out << "{\"mode\": " << quoted(mode(s.sampling->mode)) << ", \"translation_step\": ";
        number(out, independent ? std::nullopt : std::optional(s.sampling->sampling.maximumTranslationStep));
        out << ", \"rotation_step_radians\": ";
        number(out, independent ? std::nullopt : std::optional(s.sampling->sampling.maximumRotationStepRadians));
        out << ", \"maximum_segments\": ";
        if (independent)
            out << "null";
        else
            out << s.sampling->sampling.maximumSegments;
        out << ", \"maximum_samples\": " << s.sampling->maximumSamples << '}';
    }
    else
        out << "null";
    out << ",\n  \"planned_operations\": ";
    if (s.report)
        counts(out, s.report->plannedOperations);
    else
        out << "null";
    out << ",\n  \"published_operations\": ";
    if (s.report)
        counts(out, s.report->publishedOperations);
    else
        out << "null";
    out << ",\n  \"counters\": ";
    if (!s.report)
        out << "null";
    else
    {
        out << '{';
        bool first = true;
        for (auto row : CounterRows)
        {
            if (!first)
                out << ", ";
            first = false;
            out << quoted(row.name) << ": " << s.report->totals.*(row.member);
        }
        out << ", \"filter_preparation_ms\": ";
        number(out, s.report->totals.filterPreparationMs);
        out << ", \"filter_evaluation_ms\": ";
        number(out, s.report->totals.filterEvaluationMs);
        out << '}';
    }
    out << ",\n  \"step_timings\": {";
    bool first = true;
    for (auto row : TimingRows)
    {
        if (!first)
            out << ',';
        first = false;
        const auto& t = s.timings.*(row.member);
        out << "\n    " << quoted(row.name) << ": {\"observed\": " << t.count << ", \"total_ms\": ";
        number(out, t.count ? std::optional(t.totalMs) : std::nullopt);
        out << ", \"maximum_ms\": ";
        number(out, t.count ? std::optional(t.maximumMs) : std::nullopt);
        out << '}';
    }
    out << "\n  },\n  \"slow_steps\": ";
    diagnostics(out, s.diagnostics);
    out << ",\n  \"semantics\": \"Published steps include spatial misses and non-cutting placements. "
           "Worker counts are summed across steps. Stage timings are wall durations. Step latency overlaps the "
           "individual stages. Request-to-settled ends when the final display or cancellation work drains. "
           "GPU presentation time is unmeasured. Missing stages are null.\"\n}\n";
    return out.str();
}
std::string gaPoseReportMarkdown(const GASpatialPreviewPoseState& s)
{
    auto out = stream();
    out << "# Pose cut report\n\n| Run summary | Value |\n|---|---:|\n"
        << "| Status | " << status(s.status) << " |\n| Published / planned | " << s.published << " / " << s.planned
        << " |\n| Request to settled (ms) | ";
    number(out, duration(s.accepted, s.settled));
    out << " |\n| Domain sequence (ms) | ";
    number(out, s.report ? duration(s.report->started, s.report->completed) : std::nullopt);
    out << " |\n\n| Stage | Observed | Total ms | Max ms |\n|---|---:|---:|---:|\n";
    for (auto row : TimingRows)
    {
        const auto& t = s.timings.*(row.member);
        out << "| " << row.name << " | " << t.count << " | ";
        number(out, t.count ? std::optional(t.totalMs) : std::nullopt);
        out << " | ";
        number(out, t.count ? std::optional(t.maximumMs) : std::nullopt);
        out << " |\n";
    }
    out << "\n## Slowest steps\n\nRetained " << s.diagnostics.slowest().size() << " of " << s.diagnostics.observed()
        << " observed steps (" << s.diagnostics.untimed() << " untimed, " << s.diagnostics.omitted() << " timed steps omitted).\n"
           "\n| Step | Status | Latency ms | Candidates | Booleans | Erased |\n|---:|---|---:|---:|---:|---:|\n";
    for (const auto& row : s.diagnostics.slowest())
        out << "| " << row.index << " | " << stepStatus(row.status) << " | " << row.latencyMs << " | "
            << row.statistics.candidates << " | " << row.statistics.booleans << " | " << row.statistics.erased
            << " |\n";
    if (s.report)
    {
        if (s.sampling && s.sampling->mode == GASpatialPoseSequenceMode::ExplicitOperations)
        {
            const auto& planned = s.report->plannedOperations;
            const auto& published = s.report->publishedOperations;
            out << "\n| Operation | Planned | Published |\n|---|---:|---:|\n"
                << "| Placement | " << planned.placements << " | " << published.placements << " |\n"
                << "| Non-cut placement | " << planned.nonCutPlacements << " | " << published.nonCutPlacements << " |\n"
                << "| Convex translation | " << planned.convexTranslations << " | " << published.convexTranslations
                << " |\n";
        }
        out << "\n| Counter | Value |\n|---|---:|\n";
        for (auto row : CounterRows)
            out << "| " << row.name << " | " << s.report->totals.*(row.member) << " |\n";
    }
    out << "\nStep latency overlaps the individual stages. Request-to-settled includes the final display or "
           "cancellation work. GPU presentation time is unmeasured.\n\n## Machine-readable summary\n\n";
    std::istringstream lines(gaPoseReportJson(s));
    std::string line;
    while (std::getline(lines, line))
        out << "    " << line << '\n';
    return out.str();
}

std::string gaPoseReportCsv(const GASpatialPreviewPoseState& s)
{
    const auto runStatus = status(s.status);
    auto out = stream();
    out << "schema_version,run_status,retained_limit,observed_steps,untimed_steps,omitted_timed_steps,sequence,index,"
           "scene_revision,status,operation,cut";
    for (auto field : TimingRows)
        out << ',' << field.name << "_ms";
    for (auto field : CounterRows)
        out << ',' << field.name;
    out << "\r\n";
    for (const auto& row : s.diagnostics.slowest())
    {
        out << CsvSchema << ',' << runStatus << ',' << s.diagnostics.limit() << ',' << s.diagnostics.observed() << ','
            << s.diagnostics.untimed() << ',' << s.diagnostics.omitted() << ',' << row.sequence << ',' << row.index
            << ',' << row.sceneRevision << ',' << stepStatus(row.status) << ',' << operationName(row.operation) << ','
            << (row.cut ? 1 : 0);
        const auto timings = stepTimings(row);
        for (auto field : TimingRows)
        {
            out << ',';
            const auto& timing = timings.*(field.member);
            if (timing.count && std::isfinite(timing.totalMs))
                out << timing.totalMs;
        }
        for (auto field : CounterRows)
            out << ',' << row.statistics.*(field.member);
        out << "\r\n";
    }
    return out.str();
}
