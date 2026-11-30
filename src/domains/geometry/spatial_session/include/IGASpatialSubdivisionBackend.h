#pragma once
#include "GASpatialOctree.h"
#include "IGASpatialGeometryBackend.h"

#include <vector>

struct GASpatialPartitionChild
{
    unsigned char octant = 0;
    GASpatialGeometry geometry;
};
struct GASpatialPartitionResult
{
    GAGeometryStatus status = GAGeometryStatus::Failed;
    std::vector<GASpatialPartitionChild> children;
    std::string message;
};
// Optional geometry capability, without scheduling or spatial IDs. Validate exact coverage
// and disjoint interiors. Derive planes from root endpoints/path, never rounded query bounds.
class IGASpatialSubdivisionBackend
{
public:
    virtual ~IGASpatialSubdivisionBackend() = default;
    virtual GASpatialPartitionResult partition(const GASpatialGeometry& source,
                                               const ga::spatial_scene::OctreeCell& cell,
                                               double minChildExtent) const = 0;
};
