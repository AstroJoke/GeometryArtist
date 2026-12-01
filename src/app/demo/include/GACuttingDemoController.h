#pragma once
#include "IGADemoRun.h"
#include "GADemoRunReport.h"
#include "GASpatialPreviewSession.h"

#include <functional>

struct GACuttingDemoRecipe
{
    std::shared_ptr<const GADataObject> stock, operand;
    GASpatialPreviewMotion motion;
    unsigned partitionDepth = 0;
    GADemoRunMetadata metadata;
};

// The owner polls the preview and then advances the demo after pending work drains.
class GACuttingDemoController : public IGADemoRun
{
public:
    static constexpr unsigned MaximumPartitionDepth = 3;
    explicit GACuttingDemoController(GASpatialPreviewSession& preview)
        : preview_(preview)
    {
    }
    GACuttingDemoController(const GACuttingDemoController&) = delete;
    GACuttingDemoController& operator=(const GACuttingDemoController&) = delete;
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
    enum class Phase { Idle, Loading, Partitioning, Cutting, Cancelling };
    GASpatialPreviewSession& preview_;
    GACuttingDemoRecipe recipe_;
    Phase phase_ = Phase::Idle;
    std::string error_;
    GADemoRunRecorder recorder_;
    std::unique_ptr<const GACuttingDemoRecipe> accepted_;
};
