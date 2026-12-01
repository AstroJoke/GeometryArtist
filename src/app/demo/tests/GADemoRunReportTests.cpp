#include "GADemoRunReport.h"

#include <chrono>
#include <iostream>
#include <stdexcept>

namespace
{
void check(bool ok, const char* message)
{
    if (!ok)
        throw std::runtime_error(message);
}
} // namespace

int main()
{
    try
    {
        using namespace std::chrono_literals;
        using Stage = GADemoRunStage;
        const GADemoRunRecorder::Clock::time_point begin{};
        GADemoRunRecorder recorder;
        recorder.start({"sphere", {{"level", std::uint64_t(2)}}}, Stage::Recipe, begin);
        recorder.enter(Stage::Loading, begin + 2ms);
        recorder.enter(Stage::Cutting, begin + 5ms);
        recorder.finish(GADemoRunStatus::Cancelled, {}, begin + 11ms);
        const auto& report = recorder.report();
        const auto elapsed = [&](Stage stage) { return report.phaseWallMs.at(static_cast<std::size_t>(stage)); };
        check(report.requestToSettledMs == 11 && elapsed(Stage::Recipe) == 2 && elapsed(Stage::Loading) == 3 &&
                  elapsed(Stage::Cutting) == 6 && !elapsed(Stage::Planning) && !elapsed(Stage::Partitioning),
              "Phases did not partition the total elapsed time");
        recorder.finish(GADemoRunStatus::Completed, {}, begin + 15ms);
        check(report.status == GADemoRunStatus::Cancelled && report.requestToSettledMs == 11,
              "Settled report was overwritten");
        recorder.start({"bunny", {}}, Stage::Planning, begin);
        check(report.status == GADemoRunStatus::Running && !report.requestToSettledMs && !elapsed(Stage::Cutting),
              "A new request inherited old timings");
        recorder.finish(GADemoRunStatus::Failed, "missing target", begin);
        check(report.requestToSettledMs == 0 && elapsed(Stage::Planning) == 0 && !elapsed(Stage::Recipe) &&
                  report.message == "missing target", "Zero-duration planning failure was lost");
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
