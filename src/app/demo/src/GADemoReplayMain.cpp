#include "GACgalSpatialGeometryAdapter.h"
#include "GACgalSpatialMotionAdapter.h"
#include "GADemoReplayAssembly.h"
#include "GADemoReplayWorkflow.h"
#include "GARandomDemoController.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <filesystem>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _WIN32
// Shell API declarations require Windows types; preserve dependency order.
// clang-format off
#include <windows.h>
#include <shellapi.h>
// clang-format on
#endif

namespace
{
constexpr int Success = 0, UsageError = 2, ExecutionError = 3, Cancelled = 4;
constexpr std::uint64_t MaximumTimeoutMs = 7ULL * 24 * 60 * 60 * 1000;
constexpr auto MaximumIdleWait = std::chrono::milliseconds(100);
struct Options
{
    std::filesystem::path input, legacyPoses;
    GALegacyPoseReplayMode legacyMode = GALegacyPoseReplayMode::StaticCuts;
    bool markdown = false;
    std::optional<std::chrono::milliseconds> timeout;
};
std::string utf8(const std::filesystem::path& value)
{
    const auto bytes = value.u8string();
    return {bytes.begin(), bytes.end()};
}
void help()
{
    std::cout << "GeometryArtist_Replay --input <file.gademo|file.garandom> [--format json|md] [--timeout-ms N]\n"
                 "With a .gademo template, choose one CSV mode: --legacy-static-poses, --legacy-placements, or --legacy-motion.\n"
                 "--legacy-motion <poses.csv> replays placements and fixed-orientation convex sweeps.\n"
                 "Replay writes one terminal summary to stdout; diagnostics go to stderr.\n"
                 "Timeout: 1..604800000 ms, cooperative cancellation followed by drain.\n"
                 "Exit codes: 0 completed, 2 invalid arguments, 3 execution/output failure, 4 cancelled.\n";
}
Options parse(const std::vector<std::filesystem::path>& args)
{
    Options result;
    bool inputSeen = false, formatSeen = false, timeoutSeen = false;
    for (std::size_t i = 0; i < args.size(); ++i)
    {
        const auto option = utf8(args[i]);
        if (++i == args.size())
            throw std::invalid_argument("Missing option value");
        const auto& value = args[i];
        if (option == "--input" && !inputSeen)
        {
            inputSeen = true;
            result.input = value;
        }
        else if ((option == "--legacy-static-poses" || option == "--legacy-placements" || option == "--legacy-motion") &&
                 result.legacyPoses.empty() && !value.empty())
        {
            result.legacyPoses = value;
            if (option == "--legacy-motion")
                result.legacyMode = GALegacyPoseReplayMode::TranslationSweeps;
            else if (option == "--legacy-placements")
                result.legacyMode = GALegacyPoseReplayMode::Placements;
        }
        else if (option == "--format" && !formatSeen)
        {
            formatSeen = true;
            const auto format = utf8(value);
            if (format != "json" && format != "md")
                throw std::invalid_argument("Format must be json or md");
            result.markdown = format == "md";
        }
        else if (option == "--timeout-ms" && !timeoutSeen)
        {
            timeoutSeen = true;
            const auto text = utf8(value);
            std::uint64_t number = 0;
            const auto parsed = std::from_chars(text.data(), text.data() + text.size(), number);
            if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || number == 0 ||
                number > MaximumTimeoutMs)
                throw std::invalid_argument("Timeout must be 1..604800000 ms");
            result.timeout = std::chrono::milliseconds(number);
        }
        else
            throw std::invalid_argument("Unknown or repeated option");
    }
    if (!inputSeen || result.input.empty())
        throw std::invalid_argument("--input is required");
    const auto extension = utf8(result.input.extension());
    if (extension != ".gademo" && extension != ".garandom")
        throw std::invalid_argument("Input extension must be .gademo or .garandom");
    if (!result.legacyPoses.empty() && extension != ".gademo")
        throw std::invalid_argument("Legacy CSV replay requires a .gademo template");
    return result;
}
struct Wakeup
{
    std::mutex mutex;
    std::condition_variable changed;
    std::uint64_t generation = 0;
    void notify()
    {
        {
            std::lock_guard lock(mutex);
            ++generation;
        }
        changed.notify_one();
    }
};
template <class Controller>
GADemoRunReport drive(Controller& controller, GASpatialPreviewSession& preview, Wakeup& wakeup,
                      std::optional<std::chrono::milliseconds> timeout)
{
    const auto begun = std::chrono::steady_clock::now();
    bool cancelled = false;
    while (controller.active() || preview.pending())
    {
        std::unique_lock lock(wakeup.mutex);
        const auto observed = wakeup.generation;
        lock.unlock();
        // Wakeups only notify the owner. Record the generation before polling to avoid lost wakeups.
        preview.poll();
        controller.advance();
        if (!controller.active() && !preview.pending())
            break;
        auto wait = MaximumIdleWait;
        if (timeout && !cancelled)
        {
            const auto elapsed =
                std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begun);
            if (elapsed >= *timeout)
            {
                controller.cancel();
                cancelled = true;
                continue;
            }
            wait = std::min(wait, *timeout - elapsed);
        }
        lock.lock();
        wakeup.changed.wait_for(lock, wait,
                                [&]
                                {
                                    return wakeup.generation != observed;
                                });
    }
    return controller.report();
}
int run(const std::vector<std::filesystem::path>& args)
{
    if (args.size() == 1 && args.front() == "--help")
    {
        help();
        return Success;
    }
    Options options;
    try
    {
        options = parse(args);
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return UsageError;
    }
    try
    {
        // Notification state outlives sessions, whose destructors join workers before it is destroyed.
        Wakeup wakeup;
        auto notify = [&wakeup]
        {
            wakeup.notify();
        };
        GASpatialPreviewSession preview(std::make_shared<GACgalSpatialGeometryAdapter>(), {}, notify,
                                        std::make_shared<GACgalSpatialMotionAdapter>());
        GADemoRunReport report;
        if (options.input.extension() == ".garandom")
        {
            GARandomDemoController controller(preview, notify);
            if (!controller.replayFile(options.input))
                throw std::runtime_error("Random replay request rejected");
            report = drive(controller, preview, wakeup, options.timeout);
        }
        else
        {
            GADemoReplayAssembly assembly;
            if (!assembly.init())
                throw std::runtime_error("Cannot initialize the demo replay codec");
            GADemoReplayWorkflow workflow(assembly.policy<IGADemoReplayCodec>());
            GACuttingDemoController controller(preview, notify);
            if (!workflow.startFile(options.input, controller, options.legacyPoses, options.legacyMode))
                throw std::runtime_error("Demo replay request rejected");
            report = drive(controller, preview, wakeup, options.timeout);
            assembly.shutdown();
        }
        report.metadata.parameters["runner"] = std::string("cli");
        if (options.timeout)
            report.metadata.parameters["timeout_ms"] = std::uint64_t(options.timeout->count());
        std::cout << (options.markdown ? gaDemoReportMarkdown(report) : gaDemoReportJson(report)) << '\n';
        std::cout.flush();
        if (!std::cout)
            throw std::runtime_error("Cannot write replay report");
        if (!report.message.empty())
            std::cerr << report.message << '\n';
        if (report.status == GADemoRunStatus::Cancelled)
            return Cancelled;
        return report.status == GADemoRunStatus::Completed ? Success : ExecutionError;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return ExecutionError;
    }
}
} // namespace
int main(int argc, char** argv)
{
#ifdef SIGPIPE
    // Surface a closed output pipe through the stream's write error.
    std::signal(SIGPIPE, SIG_IGN);
#endif
    try
    {
        std::vector<std::filesystem::path> args;
#ifdef _WIN32
        // Native UTF-16 arguments preserve Windows paths without ANSI argv or global locale conversions.
        (void)argc;
        (void)argv;
        int count = 0;
        struct NativeArgs
        {
            wchar_t** data;
            ~NativeArgs()
            {
                if (data)
                    LocalFree(data);
            }
        };
        NativeArgs native{CommandLineToArgvW(GetCommandLineW(), &count)};
        if (!native.data)
            throw std::runtime_error("Cannot read native command line");
        for (int i = 1; i < count; ++i)
            args.emplace_back(native.data[i]);
#else
        for (int i = 1; i < argc; ++i)
            args.emplace_back(argv[i]);
#endif
        return run(args);
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return ExecutionError;
    }
}
