#include "GADemoReplayWorkflow.h"
#include "GADemoReplay.h"
#include "GADemoReplayInput.h"
#include "GALegacyPoseCsv.h"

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

bool GADemoReplayWorkflow::startFile(std::filesystem::path path, GACuttingDemoController& execution,
                                     std::filesystem::path legacyPoses, GALegacyPoseReplayMode mode) const
{
    if ((mode != GALegacyPoseReplayMode::StaticCuts && mode != GALegacyPoseReplayMode::Placements) ||
        (mode == GALegacyPoseReplayMode::Placements && legacyPoses.empty()))
        return false;
    const auto scenario = legacyPoses.empty() ? "replay" :
                          mode == GALegacyPoseReplayMode::Placements ? "legacy_placement_csv" : "legacy_static_csv";
    return execution.startBackground([&codec = codec_, path = std::move(path), csv = std::move(legacyPoses), mode]
                                     (std::stop_token token)
    {
        auto recipe = codec.decode(ga::demo::readReplayText(path, GAMaximumDemoReplayBytes, token), token);
        if (!csv.empty())
        {
            const auto poses = gaReadLegacyPoseCsv(ga::demo::readReplayText(csv, GAMaximumDemoReplayBytes, token), token);
            if (mode == GALegacyPoseReplayMode::Placements)
                return gaApplyLegacyPlacementPoses(std::move(recipe), poses, token);
            return gaApplyLegacyStaticPoses(std::move(recipe), poses, token);
        }
        recipe.metadata.parameters["replayed"] = true;
        return recipe;
    }, {scenario, {{"replayed", true}}});
}
