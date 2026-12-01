#pragma once
#include "GARandomDemoRecipe.h"
#include "GACuttingDemoController.h"

class GARandomDemoController
{
public:
    explicit GARandomDemoController(GASpatialPreviewSession& preview)
        : execution_(preview)
    {
    }
    bool start(GARandomDemoSettings settings = {});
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
