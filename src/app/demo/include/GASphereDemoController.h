#pragma once
#include "GASphereDemoRecipe.h"

class GASphereDemoController
{
public:
    explicit GASphereDemoController(GASpatialPreviewSession& preview)
        : execution_(preview)
    {
    }
    bool start(GASphereDemoSettings settings = {});
    const GADemoRunReport& report() const noexcept
    {
        return execution_.report();
    }
    void advance()
    {
        execution_.advance();
    }
    void cancel()
    {
        execution_.cancel();
    }
    bool active() const noexcept
    {
        return execution_.active();
    }
    bool cutting() const noexcept
    {
        return execution_.cutting();
    }
    const std::string& error() const noexcept
    {
        return execution_.error();
    }

private:
    GACuttingDemoController execution_;
};
