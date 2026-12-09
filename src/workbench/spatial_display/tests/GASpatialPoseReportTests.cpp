#include "GASpatialPoseReportWriter.h"

#include <algorithm>
#include <iostream>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace
{
void check(bool ok, const char* message)
{
    if (!ok)
        throw std::runtime_error(message);
}
struct Comma : std::numpunct<char>
{
    char do_decimal_point() const override
    {
        return ',';
    }
};
void slowSteps()
{
    using namespace std::chrono;
    GASpatialPoseDiagnostics diagnostics({2});
    const auto sample = [](std::size_t index, int ms, GASpatialStepStatus status = GASpatialStepStatus::Published)
    {
        GASpatialPoseProgress result;
        result.sequence = 9;
        result.index = index;
        result.step.status = status;
        result.step.completed = ga::session::StepClock::time_point{} + milliseconds(ms);
        result.step.statistics.candidates = index + 1;
        result.step.statistics.erased = 1;
        return result;
    };
    diagnostics.record(sample(0, 5));
    diagnostics.record(sample(1, 20, GASpatialStepStatus::Failed));
    diagnostics.record(sample(2, 10, GASpatialStepStatus::Cancelled));
    diagnostics.record(sample(3, 20));
    diagnostics.record(sample(4, 20));
    diagnostics.record(sample(5, -1));
    check(diagnostics.observed() == 6 && diagnostics.untimed() == 1 && diagnostics.omitted() == 3 &&
              diagnostics.slowest().size() == 2 && diagnostics.slowest()[0].index == 1 &&
              diagnostics.slowest()[1].index == 3 && diagnostics.slowest()[0].status == GASpatialStepStatus::Failed,
          "Slow-step bound/order/tie/failure counts wrong");
    auto copy = diagnostics;
    diagnostics.clear();
    check(diagnostics.limit() == 2 && diagnostics.observed() == 0 && diagnostics.slowest().empty() &&
              copy.observed() == 6,
          "Reset/copy did not isolate diagnostics");
    GASpatialPoseDiagnostics disabled({0});
    disabled.record(sample(0, 3));
    check(disabled.observed() == 1 && disabled.omitted() == 1 && disabled.slowest().empty(), "Disabled retained rows");
    bool rejected = false;
    try
    {
        GASpatialPoseDiagnostics invalid({GASpatialPoseDiagnosticPolicy::MaximumSlowSteps + 1});
    }
    catch (const std::invalid_argument&)
    {
        rejected = true;
    }
    check(rejected, "Unbounded diagnostic policy accepted");
    GASpatialPreviewPoseState state;
    state.status = GASpatialPreviewPoseStatus::Failed;
    state.message = "=formula,\"quoted\"\nmessage";
    state.diagnostics = copy;
    const auto json = gaPoseReportJson(state);
    check(json.find("\"slow_steps\": {\"retained_limit\": 2") != std::string::npos &&
              json.find("\"untimed_steps\": 1") != std::string::npos &&
              json.find("\"queue\": null") != std::string::npos,
          "Bounded JSON/missing stages absent");
    const auto csv = gaPoseReportCsv(state);
    check(csv.find("schema_version,run_status,") == 0 && csv.find("=formula") == std::string::npos &&
              std::count(csv.begin(), csv.end(), '\n') == 3,
          "CSV header/rows or diagnostic isolation wrong");
    std::istringstream lines(csv);
    std::string header, row;
    std::getline(lines, header);
    while (std::getline(lines, row))
        check(std::count(row.begin(), row.end(), ',') == std::count(header.begin(), header.end(), ','),
              "CSV column count changed for missing times");
    const auto old = std::locale();
    std::locale::global(std::locale(old, new Comma));
    const bool same = gaPoseReportCsv(state) == csv;
    std::locale::global(old);
    check(same, "Locale changed CSV delimiter/decimal");
    state.diagnostics.clear();
    const auto empty = gaPoseReportCsv(state);
    check(std::count(empty.begin(), empty.end(), '\n') == 1, "Empty trace fabricated a step");
}
void run()
{
    using namespace std::chrono;
    const auto at = [](int ms)
    {
        return ga::session::StepClock::time_point{} + milliseconds(ms);
    };
    GASpatialStepReport step;
    step.timeline.submitted = at(1);
    step.timeline.prepareStarted = at(3);
    step.timeline.prepared = at(4);
    step.timeline.computeStarted = at(5);
    step.timeline.backgroundPrepared = at(7);
    step.timeline.computed = at(12);
    step.timeline.publishStarted = at(14);
    step.completed = at(15);
    GASpatialPreviewPoseState state;
    state.status = GASpatialPreviewPoseStatus::Completed;
    state.planned = state.published = 2;
    state.accepted = at(0);
    state.settled = at(30);
    state.report.emplace();
    state.report->started = at(1);
    state.report->completed = at(29);
    state.report->totals.candidates = 8;
    state.report->totals.booleans = 5;
    state.sampling.emplace();
    state.sampling->sampling.maximumTranslationStep = .125;
    state.message = "中文 \"quoted\"\\path\n```<script>\t" + std::string(1, '\x01');
    gaAccumulatePoseTimings(state.timings, step);
    gaAccumulatePoseTimings(state.timings, step);
    check(state.timings.queue.totalMs == 4 && state.timings.computation.totalMs == 10 &&
              state.timings.publicationWait.totalMs == 4 && state.timings.computation.maximumMs == 5 &&
              state.timings.stepLatency.totalMs == 28,
          "Stage timing aggregation is wrong");
    const auto previous = std::locale();
    std::locale::global(std::locale(previous, new Comma));
    const auto json = gaPoseReportJson(state);
    std::locale::global(previous);
    check(json.find("0.125") != std::string::npos && json.find("\\u0001") != std::string::npos &&
              json.find("\\\"quoted\\\"") != std::string::npos && json.find("中文") != std::string::npos,
          "JSON locale or escaping broken");
    check(json.find("\"request_to_settled_ms\": 30") != std::string::npos, "End-to-display timing missing");
    check(gaPoseReportMarkdown(state).find("\n    {\n") != std::string::npos, "Markdown diagnostic protection missing");
    GASpatialPreviewPoseState cancelled;
    cancelled.status = GASpatialPreviewPoseStatus::Cancelled;
    cancelled.accepted = at(0);
    cancelled.settled = at(2);
    const auto empty = gaPoseReportJson(cancelled);
    check(empty.find("\"counters\": null") != std::string::npos &&
              empty.find("\"total_ms\": null") != std::string::npos,
          "Unstarted stages reported as measured zeros");
    GASpatialStepReport skipped;
    skipped.timeline.submitted = at(3);
    skipped.completed = at(4);
    gaAccumulatePoseTimings(cancelled.timings, skipped);
    check(cancelled.timings.computation.count == 0 && cancelled.timings.stepLatency.count == 1,
          "Missing stages fabricated");
    state.sampling->sampling.maximumTranslationStep = std::numeric_limits<double>::quiet_NaN();
    check(gaPoseReportJson(state).find("\"translation_step\": null") != std::string::npos, "NaN leaked into JSON");
    state.status = GASpatialPreviewPoseStatus::Cancelled;
    state.sampling->mode = GASpatialPoseSequenceMode::ExplicitOperations;
    state.planned = state.inputOperations = 3;
    state.report->plannedOperations = {1, 2};
    state.report->publishedOperations = {1, 1};
    const auto mixed = gaPoseReportJson(state);
    check(mixed.find("\"kind\": \"explicit_pose_operations\"") != std::string::npos &&
              mixed.find("\"input_operations\": 3") != std::string::npos &&
              mixed.find("\"planned_operations\": {\"placements\": 1, \"convex_translations\": 2, \"noncut_placements\": 0}") != std::string::npos &&
              mixed.find("\"published_operations\": {\"placements\": 1, \"convex_translations\": 1, \"noncut_placements\": 0}") != std::string::npos &&
              mixed.find("\"rotation_step_radians\": null") != std::string::npos &&
              mixed.find("\"maximum_segments\": null") != std::string::npos,
          "Mixed report lost requested or published operation counts");
    check(gaPoseReportMarkdown(state).find("| Convex translation | 2 | 1 |") != std::string::npos,
          "Markdown omitted partial sweep counts");
    check(empty.find("\"planned_operations\": null") != std::string::npos &&
              empty.find("\"published_operations\": null") != std::string::npos,
          "Reported measured counts for a sequence that never started");
    bool rejected = false;
    try
    {
        gaPoseReportJson({});
    }
    catch (const std::invalid_argument&)
    {
        rejected = true;
    }
    check(rejected, "Nonterminal state exported");
}
} // namespace
int main()
{
    try
    {
        slowSteps();
        run();
        std::cout << "Pose reports passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
