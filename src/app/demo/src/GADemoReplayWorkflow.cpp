#include "GADemoReplayWorkflow.h"
#include "GADemoReplay.h"
#include "GADemoReplayInput.h"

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

bool GADemoReplayWorkflow::startFile(std::filesystem::path path, GACuttingDemoController& execution) const
{
    return execution.startBackground([&codec = codec_, path = std::move(path)](std::stop_token token)
    {
        const auto text = ga::demo::readReplayText(path, GAMaximumDemoReplayBytes, token);
        auto recipe = codec.decode(text, token);
        recipe.metadata.parameters["replayed"] = true;
        return recipe;
    }, {"replay", {{"replayed", true}}});
}
