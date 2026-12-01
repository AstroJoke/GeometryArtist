#include "GADemoRunReport.h"

#include <chrono>
#include <iostream>
#include <limits>
#include <locale>
#include <stdexcept>

namespace
{
void check(bool ok, const char* message)
{
    if (!ok)
        throw std::runtime_error(message);
}
struct DecimalComma : std::numpunct<char>
{
    char do_decimal_point() const override { return ','; }
};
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
        auto details = report;
        details.message = "invalid \"input\"\n\\path";
        details.metadata.parameters = {{"radius", 1.25}, {"missing", std::numeric_limits<double>::infinity()},
                                       {"flag", true}, {"budget", std::numeric_limits<std::uint64_t>::max()}};
        const auto json = gaDemoReportJson(details);
        const auto locale = std::locale();
        std::locale::global(std::locale(locale, new DecimalComma));
        const auto localized = gaDemoReportJson(details);
        std::locale::global(locale);
        check(json == localized && json.find(R"("radius": 1.25)") != std::string::npos &&
                  json.find(R"("missing": null)") != std::string::npos &&
                  json.find(R"("flag": true)") != std::string::npos &&
                  json.find("18446744073709551615") != std::string::npos &&
                  json.find(R"(invalid \"input\"\u000a\\path)") != std::string::npos,
              "JSON changed number types, locale or diagnostic escaping");
        const auto markdown = gaDemoReportMarkdown(details);
        check(markdown.find("| planning | 0 |") != std::string::npos &&
                  markdown.find("| loading | null |") != std::string::npos &&
                  markdown.find("    {\n") != std::string::npos, "Markdown lost timing or structured details");
        for (auto status : {GADemoRunStatus::Idle, GADemoRunStatus::Running})
        {
            details.status = status;
            for (auto writer : {gaDemoReportJson, gaDemoReportMarkdown})
            {
                try
                {
                    (void)writer(details);
                    throw std::runtime_error("Exported an unsettled report");
                }
                catch (const std::invalid_argument&) {}
            }
        }
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
