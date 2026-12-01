#pragma once
#include <array>
// Absolute UI pose values; no geometry ownership or sampling policy.
struct GASpatialPlacementSettings
{
    std::array<double, 3> translation{};
    std::array<double, 3> axis{0, 0, 1};
    double rotationRadians = 0;
};
