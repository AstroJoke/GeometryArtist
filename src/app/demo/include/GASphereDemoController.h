#pragma once
#include "GASphereDemoRecipe.h"

// The owner polls the preview and then advances the demo after pending work drains.
class GASphereDemoController
{
public:
    explicit GASphereDemoController(GASpatialPreviewSession& preview)
        : preview_(preview)
    {
    }
    GASphereDemoController(const GASphereDemoController&) = delete;
    GASphereDemoController& operator=(const GASphereDemoController&) = delete;
    bool start(GASphereDemoSettings settings = {});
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
    GASphereDemoRecipe recipe_;
    Phase phase_ = Phase::Idle;
    std::string error_;
};
