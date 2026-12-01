#pragma once
#include "IGADemoRun.h"
#include "GARandomDemoRecipe.h"
#include "GACuttingDemoController.h"

#include <optional>

class GARandomDemoController : public IGADemoRun
{
public:
    explicit GARandomDemoController(GASpatialPreviewSession& preview, ga::session::Wakeup wakeup = {})
        : execution_(preview, std::move(wakeup))
    {
    }
    bool start(GARandomDemoSettings settings = {});
    bool replay(std::string_view text);
    bool replayFile(std::filesystem::path path);
    bool loading() const noexcept { return execution_.loading(); }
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
    void advance();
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
    // Only read the worker's recipe after the execution controller publishes it.
    std::shared_ptr<GARandomDemoRecipe> loading_;
};
