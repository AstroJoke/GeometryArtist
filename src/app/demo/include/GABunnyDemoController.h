#pragma once
#include "IGADemoRun.h"
#include "GACuttingDemoController.h"

#include "GAMeshCarvingRecipe.h"
#include "GATaskQueue.h"

struct GABunnyDemoSettings
{
    static constexpr unsigned MaximumPartitionDepth = 3;
    unsigned partitionDepth = 3;
    GAMeshCarvingPolicy policy;
};

// The preview owner polls the preview and then advances the controller on each wakeup.
// Keep the preview alive through controller destruction.
class GABunnyDemoController : public IGADemoRun
{
public:
    explicit GABunnyDemoController(GASpatialPreviewSession& preview, ga::session::Wakeup wakeup = {});
    ~GABunnyDemoController();
    GABunnyDemoController(const GABunnyDemoController&) = delete;
    GABunnyDemoController& operator=(const GABunnyDemoController&) = delete;

    bool start(std::filesystem::path target, GABunnyDemoSettings settings = {});
    const GACuttingDemoRecipe* acceptedRecipe() const noexcept override { return accepted_.get(); }
    const GADemoRunReport& report() const noexcept override
    {
        return recorder_.report();
    }
    void advance();
    void cancel();

    bool active() const noexcept { return phase_ != Phase::Idle || planning_.pending(); }
    bool planning() const noexcept { return phase_ == Phase::Planning; }
    bool loading() const noexcept { return phase_ == Phase::Loading; }
    bool cutting() const noexcept { return phase_ == Phase::Cutting; }
    const std::string& error() const noexcept { return error_; }
    const GAMeshCarvingStatistics& statistics() const noexcept { return statistics_; }

private:
    enum class Phase { Idle, Planning, Loading, Partitioning, Cutting, Cancelling };
    GASpatialPreviewSession& preview_;
    Phase phase_ = Phase::Idle;
    unsigned partitionDepth_ = 0;
    GAMeshCarvingRecipe recipe_;
    GAMeshCarvingStatistics statistics_;
    std::string error_;
    GADemoRunRecorder recorder_;
    std::unique_ptr<const GACuttingDemoRecipe> accepted_;
    std::stop_source cancellation_;
    ga::session::TaskQueue planning_;
};
