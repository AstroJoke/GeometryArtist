#include "GARandomDemoController.h"

#include <utility>

bool GARandomDemoController::start(GARandomDemoSettings settings)
{
    return execution_.start(
        [settings]
        {
            auto recipe = gaRandomDemoRecipe(settings);
            return GACuttingDemoRecipe{std::move(recipe.stock), std::move(recipe.operand), std::move(recipe.motion),
                                       recipe.settings.partitionDepth};
        });
}
