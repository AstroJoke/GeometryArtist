#pragma once
#include "GASpatialGrid.h"

#include <span>

namespace ga::spatial_scene
{
// Closed intervals enclose the true coefficients; inside means n * x+d <= 0.
struct CoefficientInterval
{
    double lower = 0, upper = 0;
};
struct ConservativeHalfspace
{
    std::array<CoefficientInterval, topology::kAxisCount> normal;
    CoefficientInterval offset;
};
// Reject only if the whole box is provably outside a halfspace. Retain
// touching, uncertain or overflowing cases. The caller certifies containment of
// its solid in every halfspace. This is neither full SAT nor an intersection proof.
bool outsideConvexHalfspaces(const Bounds& bounds, std::span<const ConservativeHalfspace> planes) noexcept;
} // namespace ga::spatial_scene
