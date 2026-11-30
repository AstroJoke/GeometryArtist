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
        run();
        std::cout << "Pose reports passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
