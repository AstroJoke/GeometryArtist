#pragma once
#include <cstddef>

namespace ga::spatial_scene::topology
{
// These define 3D octree topology, not tunable performance thresholds.
inline constexpr int kAxisCount = 3;
inline constexpr int kSidesPerAxis = 2;
inline constexpr std::size_t kChildCount = 1u << kAxisCount;

// axis must be in [0, kAxisCount); a set bit selects its high side (x=1, y=2, z=4).
constexpr unsigned char highSideMask(int axis) noexcept
{
    return static_cast<unsigned char>(1u << axis);
}
} // namespace ga::spatial_scene::topology
