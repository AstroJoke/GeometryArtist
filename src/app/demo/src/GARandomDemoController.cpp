#include "GARandomDemoController.h"

#include <stdexcept>
#include <utility>

bool GARandomDemoController::accept(const std::function<GARandomDemoRecipe()>& makeRecipe)
{
    std::optional<GARandomDemoRecipe> candidate;
    const bool accepted = execution_.start(
        [&]
        {
            candidate = makeRecipe();
            return GACuttingDemoRecipe{candidate->stock, candidate->operand, candidate->motion,
                                       candidate->settings.partitionDepth};
        });
    if (accepted)
        lastAccepted_ = std::move(candidate);
    return accepted;
}

bool GARandomDemoController::start(GARandomDemoSettings settings)
{
    return accept([settings] { return gaRandomDemoRecipe(settings); });
}

bool GARandomDemoController::replay(std::string_view text)
{
    return accept([text] { return gaReadRandomDemoReplay(text); });
}

std::string GARandomDemoController::replayText() const
{
    if (!lastAccepted_)
        throw std::logic_error("No accepted random recipe");
    return gaRandomDemoReplay(*lastAccepted_);
}
