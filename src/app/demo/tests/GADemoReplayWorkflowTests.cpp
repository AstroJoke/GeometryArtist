#include "GADemoReplay.h"
#include "GADemoReplayAssembly.h"
#include "GADemoReplayWorkflow.h"
#include "GASphereDemoRecipe.h"
#ifdef GA_TEST_REPLAY_CGAL
#include "GACgalSpatialGeometryAdapter.h"
#include "GACgalSpatialMotionAdapter.h"
#endif
#include <iostream>
#include <stdexcept>

namespace
{
void check(bool ok, const char* message)
{
    if (!ok)
        throw std::runtime_error(message);
}

// A recognizable wire format detects any direct call to the built-in functions in the workflow.
class AlternateReplayAssembly : public IGAAssembly<IGADemoReplayCodec>
{
public:
    bool init() override { return ready_ = true; }
    void shutdown() noexcept override { ready_ = false; }
    bool isInitialized() const noexcept override { return ready_; }
    std::string encode(const GACuttingDemoRecipe& recipe) const override
    {
        check(ready_, "Uninitialized replacement codec");
        return "alternate:" + gaDemoReplay(recipe);
    }
    GACuttingDemoRecipe decode(std::string_view text, std::stop_token token) const override
    {
        check(ready_ && text.starts_with("alternate:"), "Wrong codec selected");
        return gaReadDemoReplay(text.substr(std::string_view("alternate:").size()), token);
    }
private:
    bool ready_ = false;
};
}

int main()
{
    try
    {
        GADemoReplayAssembly builtin;
        const auto recipe = gaSphereDemoRecipe({1, 0});
        check(builtin.init(), "Replay assembly initialization failed");
        const auto& codec = builtin.policy<IGADemoReplayCodec>();
        check(codec.encode(recipe) == gaDemoReplay(recipe), "Assembly changed the built-in format");
        check(codec.encode(codec.decode(codec.encode(recipe))) == codec.encode(recipe), "Built-in round trip failed");
        builtin.shutdown();
        builtin.shutdown();
        try
        {
            (void)codec.encode(recipe);
            throw std::runtime_error("Shutdown codec accepted a call");
        }
        catch (const std::logic_error&) {}
#ifdef GA_TEST_REPLAY_CGAL
        AlternateReplayAssembly alternate;
        check(alternate.init(), "Replacement initialization failed");
        GADemoReplayWorkflow workflow(alternate.policy<IGADemoReplayCodec>());
        GASpatialPreviewSession preview(std::make_shared<GACgalSpatialGeometryAdapter>(), {}, {},
                                        std::make_shared<GACgalSpatialMotionAdapter>());
        GACuttingDemoController execution(preview);
        check(execution.start([&] { return recipe; }), "Sphere request rejected");
        execution.cancel();
        auto drain = [&]
        {
            while (execution.active() || preview.pending())
            {
                preview.poll();
                execution.advance();
                preview.wait();
            }
        };
        drain();
        const auto text = workflow.save(execution);
        check(text == "alternate:" + gaDemoReplay(recipe), "Workflow bypassed injected encoder or lost accepted poses");
        check(!workflow.start("broken", execution) && workflow.save(execution) == text,
              "Rejected replay replaced the accepted input");
        check(workflow.start(text, execution), "Workflow bypassed injected decoder");
        drain();
        check(execution.report().status == GADemoRunStatus::Completed && preview.poseState().published == 32 &&
                  std::get<bool>(execution.report().metadata.parameters.at("replayed")), "Decoded input was not executed");
#endif
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
