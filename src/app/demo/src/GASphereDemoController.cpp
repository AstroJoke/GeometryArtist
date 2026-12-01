#include "GASphereDemoController.h"

bool GASphereDemoController::start(GASphereDemoSettings settings)
{
    return execution_.start(
        [settings]
        {
            return gaSphereDemoRecipe(settings);
        });
}
