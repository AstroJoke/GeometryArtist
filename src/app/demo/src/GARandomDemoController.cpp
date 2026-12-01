#include "GARandomDemoController.h"

#include <stdexcept>
#include <utility>

namespace
{
GACuttingDemoRecipe cuttingRecipe(const GARandomDemoRecipe& recipe, bool replayed)
{
    const auto& p = recipe.settings;
    GADemoRunMetadata metadata = {
        "random",
        {{"seed", std::uint64_t(p.seed)},
         {"poses", std::uint64_t(p.poses)},
         {"partition_depth", std::uint64_t(p.partitionDepth)},
         {"translation_step", p.translationStep},
         {"translation_limit", p.translationLimit},
         {"rotation_degrees", p.rotationDegrees},
         {"replayed", replayed}}};
    return GACuttingDemoRecipe{recipe.stock, recipe.operand, recipe.motion, p.partitionDepth,
                               std::move(metadata)};
}
} // namespace

bool GARandomDemoController::accept(const std::function<GARandomDemoRecipe()>& makeRecipe, bool replayed)
{
    std::optional<GARandomDemoRecipe> candidate;
    const bool accepted = execution_.start(
        [&]
        {
            candidate = makeRecipe();
            return cuttingRecipe(*candidate, replayed);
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

bool GARandomDemoController::replayFile(std::filesystem::path path)
{
    auto job = std::make_shared<GARandomDemoRecipe>();
    if (!execution_.startBackground(
            [job, path = std::move(path)](std::stop_token token)
            {
                *job = gaReadRandomDemoReplayFile(path, token);
                return cuttingRecipe(*job, true);
            },
            {"random", {{"replayed", true}}}))
        return false;
    lastAccepted_.reset();
    loading_ = std::move(job);
    return true;
}

void GARandomDemoController::advance()
{
    execution_.advance();
    if (loading_ && execution_.acceptedRecipe())
    {
        lastAccepted_ = std::move(*loading_);
        loading_.reset();
    }
    else if (!execution_.active())
        loading_.reset();
}
