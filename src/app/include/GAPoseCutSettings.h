#pragma once
#include <array>
#include <numbers>

// UI values only; Workbench captures its own immutable motion request.
struct GAPoseCutSettings
{
    std::array<double, 3> translation{1, 0, 0};
    std::array<double, 3> axis{0, 0, 1};
    double rotationRadians = std::numbers::pi / 4;
    double translationStep = 1;
    double rotationStepRadians = std::numbers::pi / 36;
};
