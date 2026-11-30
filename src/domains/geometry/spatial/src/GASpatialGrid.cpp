#include "GASpatialGrid.h"

#include <cmath>

namespace ga::spatial_scene
{
bool Bounds::valid() const noexcept
{
    for (int axis = 0; axis < topology::kAxisCount; ++axis)
        if (!std::isfinite(min[axis]) || !std::isfinite(max[axis]) || min[axis] > max[axis])
            return false;
    return true;
}
bool Bounds::overlaps(const Bounds& other) const noexcept
{
    for (int axis = 0; axis < topology::kAxisCount; ++axis)
        if (max[axis] < other.min[axis] || min[axis] > other.max[axis])
            return false;
    return true; // Inclusive broad phase: touching objects must not be missed.
}
bool Bounds::contains(const Bounds& other) const noexcept
{
    for (int axis = 0; axis < topology::kAxisCount; ++axis)
        if (min[axis] > other.min[axis] || max[axis] < other.max[axis])
            return false;
    return true;
}
} // namespace ga::spatial_scene
