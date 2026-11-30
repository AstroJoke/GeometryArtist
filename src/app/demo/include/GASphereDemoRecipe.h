#pragma once
#include "GASpatialPreviewSession.h"

// Application demo recipe; the kernel knows no target sphere, levels or tool semantics.
struct GASphereDemoSettings
{
    static constexpr unsigned LevelCount = 10;
    static constexpr unsigned FirstLevelCuts = 32;
    static constexpr unsigned MaximumPartitionDepth = 3;
    unsigned level = 1;
    unsigned partitionDepth = 1;
};
struct GASphereDemoRecipe
{
    std::shared_ptr<const GADataObject> stock, operand;
    GASpatialPreviewMotion motion;
    unsigned partitionDepth = 0;
};
std::size_t gaSphereLevelCuts(unsigned level);
GASphereDemoRecipe gaSphereDemoRecipe(GASphereDemoSettings settings = {});
