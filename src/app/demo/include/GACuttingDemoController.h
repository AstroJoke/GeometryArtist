#pragma once
#include "IGADemoRun.h"
#include "GADemoRunReport.h"
#include "GASpatialPreviewSession.h"
#include "GATaskQueue.h"

#include <functional>
#include <optional>
#include <stop_token>
#include <utility>

struct GACuttingDemoRecipe
{
    std::shared_ptr<const GADataObject> stock, operand;
    GASpatialPreviewMotion motion;
    unsigned partitionDepth = 0;
    GADemoRunMetadata metadata;
    std::optional<GAGeometryInputPrecision> stockPrecision{};
};

// The owner polls the preview and then advances the demo after pending work drains.
class GACuttingDemoController : public IGADemoRun
{
public:
    static constexpr unsigned MaximumPartitionDepth = 3;
    explicit GACuttingDemoController(GASpatialPreviewSession& preview, ga::session::Wakeup wakeup = {})
        : preview_(preview)
        , preparation_({1}, std::move(wakeup))
    {
    }
    GACuttingDemoController(const GACuttingDemoController&) = delete;
    GACuttingDemoController& operator=(const GACuttingDemoController&) = delete;
    ~GACuttingDemoController();
    // The worker owns its inputs. Only the owner thread can publish the prepared recipe.
    bool startBackground(std::function<GACuttingDemoRecipe(std::stop_token)> factory, GADemoRunMetadata metadata);
    bool loading() const noexcept { return phase_ == Phase::Loading; }
    bool start(const std::function<GACuttingDemoRecipe()>& makeRecipe);
    const GACuttingDemoRecipe* acceptedRecipe() const noexcept override { return accepted_.get(); }
    const GADemoRunReport& report() const noexcept override
    {
        return recorder_.report();
    }
    void advance();
    void cancel();
    bool active() const noexcept
    {
        return phase_ != Phase::Idle;
    }
    bool cutting() const noexcept
    {
        return phase_ == Phase::Cutting;
    }
    const std::string& error() const noexcept
    {
        return error_;
    }

private:
    enum class Phase { Idle, Preparing, Loading, Partitioning, Cutting, Cancelling };
    GASpatialPreviewSession& preview_;
    GACuttingDemoRecipe recipe_;
    Phase phase_ = Phase::Idle;
    std::string error_;
    GADemoRunRecorder recorder_;
    std::unique_ptr<const GACuttingDemoRecipe> accepted_;
    std::stop_source cancellation_;
    ga::session::TaskQueue preparation_; // Joined before the state used by completion callbacks is destroyed.
};
