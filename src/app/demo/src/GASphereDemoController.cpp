#include "GASphereDemoController.h"

#include <exception>
#include <utility>

bool GASphereDemoController::start(GASphereDemoSettings settings)
{
    if (active() || preview_.pending())
        return false;
    try
    {
        auto recipe = gaSphereDemoRecipe(settings);
        if (!preview_.load(recipe.stock))
        {
            error_ = "Sphere stock load rejected";
            return false;
        }
        recipe_ = std::move(recipe);
        phase_ = Phase::Loading;
        error_.clear();
        return true;
    }
    catch (const std::exception& error)
    {
        error_ = error.what();
        return false;
    }
}
void GASphereDemoController::advance()
{
    if (!active() || preview_.pending())
        return;
    error_ = preview_.error();
    if (error_.empty() && phase_ == Phase::Loading && recipe_.partitionDepth)
    {
        if (preview_.subdivide(recipe_.partitionDepth))
        {
            phase_ = Phase::Partitioning;
            return;
        }
        error_ = "Sphere prepartition rejected";
    }
    else if (error_.empty() && (phase_ == Phase::Loading || phase_ == Phase::Partitioning))
    {
        if (preview_.runPoses(recipe_.operand, std::move(recipe_.motion)))
        {
            phase_ = Phase::Cutting;
            return;
        }
        error_ = "Sphere placements rejected";
    }
    phase_ = Phase::Idle;
    recipe_ = {};
}
void GASphereDemoController::cancel()
{
    if (!active())
        return;
    phase_ = Phase::Cancelling;
    preview_.cancel();
}
