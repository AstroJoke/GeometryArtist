#include "GADemoReplayAssembly.h"
#include "GADemoReplay.h"

#include <stdexcept>

bool GADemoReplayAssembly::init()
{
    initialized_ = true;
    return true;
}

void GADemoReplayAssembly::shutdown() noexcept
{
    initialized_ = false;
}

bool GADemoReplayAssembly::isInitialized() const noexcept
{
    return initialized_;
}

std::string GADemoReplayAssembly::encode(const GACuttingDemoRecipe& recipe) const
{
    if (!initialized_)
        throw std::logic_error("Replay assembly is not initialized");
    return gaDemoReplay(recipe);
}

GACuttingDemoRecipe GADemoReplayAssembly::decode(std::string_view text, std::stop_token token) const
{
    if (!initialized_)
        throw std::logic_error("Replay assembly is not initialized");
    return gaReadDemoReplay(text, token);
}
