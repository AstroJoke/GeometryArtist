#pragma once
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
class GACuttingDemoController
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
    const GADemoRunReport& report() const noexcept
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
};
