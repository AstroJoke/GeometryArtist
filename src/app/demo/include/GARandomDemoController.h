#pragma once
#include "IGADemoRun.h"
#include "GARandomDemoRecipe.h"
#include "GACuttingDemoController.h"

#include <optional>

class GARandomDemoController : public IGADemoRun
{
public:
    explicit GARandomDemoController(GASpatialPreviewSession& preview)
        : execution_(preview)
    {
    }
    bool start(GARandomDemoSettings settings = {});
    bool replay(std::string_view text);
    bool hasAcceptedRecipe() const noexcept
    {
        return lastAccepted_.has_value();
    }
    std::string replayText() const;
    const GACuttingDemoRecipe* acceptedRecipe() const noexcept override { return execution_.acceptedRecipe(); }
    const GADemoRunReport& report() const noexcept override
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
    bool accept(const std::function<GARandomDemoRecipe()>& makeRecipe, bool replayed);
    GACuttingDemoController execution_;
    std::optional<GARandomDemoRecipe> lastAccepted_;
};
