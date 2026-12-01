#include "GARandomDemoController.h"

#include <stdexcept>
#include <utility>

bool GARandomDemoController::accept(const std::function<GARandomDemoRecipe()>& makeRecipe, bool replayed)
{
    std::optional<GARandomDemoRecipe> candidate;
    const bool accepted = execution_.start(
        [&]
        {
            candidate = makeRecipe();
            const auto& p = candidate->settings;
            GADemoRunMetadata metadata = {
                "random",
                {{"seed", std::uint64_t(p.seed)},
                 {"poses", std::uint64_t(p.poses)},
                 {"partition_depth", std::uint64_t(p.partitionDepth)},
                 {"translation_step", p.translationStep},
                 {"translation_limit", p.translationLimit},
                 {"rotation_degrees", p.rotationDegrees},
                 {"replayed", replayed}}};
            return GACuttingDemoRecipe{candidate->stock, candidate->operand, candidate->motion, p.partitionDepth,
                                       std::move(metadata)};
        });
    if (accepted)
        lastAccepted_ = std::move(candidate);
    return accepted;
}

bool GARandomDemoController::start(GARandomDemoSettings settings)
{
    return accept([settings] { return gaRandomDemoRecipe(settings); }, false);
}

bool GARandomDemoController::replay(std::string_view text)
{
    return accept([text] { return gaReadRandomDemoReplay(text); }, true);
}

std::string GARandomDemoController::replayText() const
{
    if (!lastAccepted_)
        throw std::logic_error("No accepted random recipe");
    return gaRandomDemoReplay(*lastAccepted_);
}
