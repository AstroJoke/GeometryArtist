#include "GADemoReplayWorkflow.h"

#include <stdexcept>

std::string GADemoReplayWorkflow::save(const IGADemoRun& run) const
{
    const auto* accepted = run.acceptedRecipe();
    if (!accepted)
        throw std::logic_error("No accepted demo input to save");
    return codec_.encode(*accepted);
}

bool GADemoReplayWorkflow::start(std::string_view text, GACuttingDemoController& execution) const
{
    return execution.start([this, text]
    {
        auto recipe = codec_.decode(text);
        recipe.metadata.parameters["replayed"] = true;
        return recipe;
    });
}
