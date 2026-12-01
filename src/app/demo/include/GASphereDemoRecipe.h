#pragma once
#include "GACuttingDemoController.h"

// Application demo recipe; the kernel knows no target sphere, levels or tool semantics.
struct GASphereDemoSettings
{
    static constexpr unsigned LevelCount = 10;
    static constexpr unsigned FirstLevelCuts = 32;
    static constexpr unsigned MaximumPartitionDepth = GACuttingDemoController::MaximumPartitionDepth;
    unsigned level = 1;
    unsigned partitionDepth = 1;
};
using GASphereDemoRecipe = GACuttingDemoRecipe;
std::size_t gaSphereLevelCuts(unsigned level);
GASphereDemoRecipe gaSphereDemoRecipe(GASphereDemoSettings settings = {});
