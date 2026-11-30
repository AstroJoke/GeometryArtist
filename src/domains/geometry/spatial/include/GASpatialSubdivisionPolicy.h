#pragma once
#include "GASpatialGrid.h"

namespace ga::spatial_scene
{
struct SubdivisionPolicy
{
    static constexpr unsigned kDefaultMaxDepth = 4;
    static constexpr std::size_t kDefaultMaxObjects = 4'096;
    static constexpr std::size_t kDefaultMaxSnapshotFaces = 200'000;

    unsigned maxDepth = kDefaultMaxDepth;
    std::size_t maxObjects = kDefaultMaxObjects;
    std::size_t maxSnapshotFaces = kDefaultMaxSnapshotFaces;
    double minChildExtent = 0.0;
};
struct SubdivisionTicket
{
    ObjectId id = 0;
    std::uint64_t revision = 0;
    unsigned depth = 0;
    unsigned targetDepth = 1;
};
} // namespace ga::spatial_scene
