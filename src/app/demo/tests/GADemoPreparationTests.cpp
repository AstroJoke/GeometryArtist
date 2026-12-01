#include "GACgalSpatialGeometryAdapter.h"
#include "GACgalSpatialMotionAdapter.h"
#include "GADemoReplay.h"
#include "GADemoReplayInput.h"
#include "GADemoReplayAssembly.h"
#include "GADemoReplayWorkflow.h"
#include "GASphereDemoRecipe.h"

#include <atomic>
#include <chrono>
#include <fstream>
#include <future>
#include <iostream>
#include <stdexcept>
#include <thread>
namespace
{
void check(bool ok, const char* message)
{
    if (!ok)
        throw std::runtime_error(message);
}
template <class F> void rejected(F f)
{
    bool caught = false;
    try
    {
        f();
    }
    catch (const std::exception&)
    {
        caught = true;
    }
    check(caught, "Invalid file accepted");
}
void drain(GASpatialPreviewSession& preview, GACuttingDemoController& controller)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (preview.pending() || controller.active())
    {
        check(std::chrono::steady_clock::now() < deadline, "Preparation timeout");
        preview.poll();
        controller.advance();
        preview.wait();
        std::this_thread::yield();
    }
}
struct File
{
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        (std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-ga-replay.gademo");
    ~File()
    {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
    void write(std::string_view text)
    {
        std::ofstream out(path, std::ios::binary);
        out << text;
        check(bool(out), "Fixture write failed");
    }
};
} // namespace
int main()
{
    try
    {
        auto recipe = gaSphereDemoRecipe({1, 0});
        recipe.motion.waypoints.resize(1);
        File file;
        const auto text = gaDemoReplay(recipe);
        file.write(text);
        auto read = [&](const std::filesystem::path& path, std::stop_token token = {})
        {
            return gaReadDemoReplay(ga::demo::readReplayText(path, GAMaximumDemoReplayBytes, token), token);
        };
        check(gaDemoReplay(read(file.path)) == text, "File read changed inputs");
        std::stop_source stopped;
        stopped.request_stop();
        rejected(
            [&]
            {
                (void)gaReadDemoReplay(text, stopped.get_token());
            });
        rejected(
            [&]
            {
                (void)read(file.path, stopped.get_token());
            });
        rejected(
            [&]
            {
                (void)read(file.path.parent_path());
            });
        std::filesystem::resize_file(file.path, GAMaximumDemoReplayBytes + 1);
        rejected(
            [&]
            {
                (void)read(file.path);
            });
        file.write(text);
        GASpatialPreviewSession preview(std::make_shared<GACgalSpatialGeometryAdapter>(), {}, {},
                                        std::make_shared<GACgalSpatialMotionAdapter>());
        std::atomic<unsigned> wakeups = 0;
        GACuttingDemoController controller(preview,
                                           [&]
                                           {
                                               ++wakeups;
                                           });
        const auto owner = std::this_thread::get_id();
        std::thread::id worker;
        check(controller.startBackground(
                  [&](std::stop_token token)
                  {
                      worker = std::this_thread::get_id();
                      return read(file.path, token);
                  },
                  {"replay", {}}),
              "Background start failed");
        check(!controller.start(
                  [&]
                  {
                      return recipe;
                  }),
              "Concurrent sync request accepted");
        drain(preview, controller);
        check(worker != owner && wakeups > 0 && controller.error().empty(),
              "Preparation not on private notified worker");
        check(controller.report().status == GADemoRunStatus::Completed &&
                  controller.report().metadata.scenario == "sphere" && controller.report().pose &&
                  controller.report().pose->published == 1,
              "Background success not executed/reported");
        check(controller.report().phaseWallMs[static_cast<std::size_t>(GADemoRunStage::Recipe)] &&
                  controller.report().requestToSettledMs,
              "Preparation timing missing");
        const auto oldFrame = preview.frame();
        const auto oldGeometry = oldFrame.meshes.front().geometry;
        check(controller.startBackground(
                  [&](std::stop_token token)
                  {
                      return gaReadDemoReplay("broken", token);
                  },
                  {"replay", {}}),
              "Async malformed request rejected synchronously");
        drain(preview, controller);
        check(controller.report().status == GADemoRunStatus::Failed && !controller.report().pose &&
                  !controller.acceptedRecipe() &&
                  !controller.report().phaseWallMs[static_cast<std::size_t>(GADemoRunStage::Loading)] &&
                  preview.frame().meshes.front().geometry == oldGeometry,
              "Failed parse changed scene or retained stale input");
        bool called = false;
        check(controller.startBackground(
                  [&](std::stop_token)
                  {
                      called = true;
                      return recipe;
                  },
                  {"queued", {}}),
              "Queued fixture rejected");
        controller.cancel();
        drain(preview, controller);
        check(!called && controller.report().status == GADemoRunStatus::Cancelled,
              "Queued cancellation executed factory");
        std::promise<void> entered;
        auto enteredFuture = entered.get_future();
        check(controller.startBackground(
                  [&](std::stop_token token)
                  {
                      entered.set_value();
                      while (!token.stop_requested())
                          std::this_thread::yield();
                      return recipe;
                  },
                  {"active", {}}),
              "Active fixture rejected");
        controller.advance();
        check(enteredFuture.wait_for(std::chrono::seconds(5)) == std::future_status::ready, "Worker did not start");
        controller.cancel();
        check(controller.active(), "Cancelled before draining worker");
        drain(preview, controller);
        check(controller.report().status == GADemoRunStatus::Cancelled && !controller.acceptedRecipe() &&
                  preview.frame().meshes.front().geometry == oldGeometry,
              "Cancelled completion published input");
        GADemoReplayAssembly assembly;
        check(assembly.init(), "Replay codec initialization failed");
        GADemoReplayWorkflow workflow(assembly.policy<IGADemoReplayCodec>());
        check(workflow.startFile(file.path, controller), "File replay restart rejected");
        drain(preview, controller);
        check(controller.error().empty() && controller.report().status == GADemoRunStatus::Completed,
              "Restart inherited cancellation/error");
        std::atomic<bool> exited = false;
        std::promise<void> destructorEntered;
        auto destructorFuture = destructorEntered.get_future();
        {
            GACuttingDemoController dying(preview);
            check(dying.startBackground(
                      [&](std::stop_token token)
                      {
                          destructorEntered.set_value();
                          while (!token.stop_requested())
                              std::this_thread::yield();
                          exited = true;
                          return recipe;
                      },
                      {"shutdown", {}}),
                  "Shutdown fixture rejected");
            dying.advance();
            check(destructorFuture.wait_for(std::chrono::seconds(5)) == std::future_status::ready,
                  "Shutdown worker did not start");
        }
        check(exited, "Destructor failed to cancel/join worker");
        std::cout << "Background replay loading, failure isolation, cancellation, restart and join passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
