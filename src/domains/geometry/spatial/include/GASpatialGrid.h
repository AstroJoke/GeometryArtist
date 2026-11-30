#pragma once
#include "GASpatialConstants.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ga::spatial_scene
{
using ObjectId = std::uint64_t;
struct Bounds
{
    std::array<double, topology::kAxisCount> min{};
    std::array<double, topology::kAxisCount> max{};
    bool valid() const noexcept;
    bool overlaps(const Bounds& other) const noexcept;
    bool contains(const Bounds& other) const noexcept;
};

struct Object
{
    ObjectId id = 0;
    std::uint64_t revision = 0;
    Bounds bounds;
};

struct QueryResult
{
    std::vector<ObjectId> ids;
    std::size_t visitedCells = 0;
    std::size_t testedObjects = 0;
    bool usedLinearFallback = false;
};

} // namespace ga::spatial_scene
