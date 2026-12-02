#pragma once
#include "GAGeometryInputPrecision.h"
#include "IGASpatialGeometryBackend.h"
#include "IGASpatialSubdivisionBackend.h"

// Supplies immutable native snapshots and private workers; the domain owns scheduling and publication.
class GACgalSpatialGeometryAdapter : public IGASpatialGeometryBackend, public IGASpatialSubdivisionBackend
{
public:
    explicit GACgalSpatialGeometryAdapter(GAGeometryInputPrecision policy = {})
        : policy_(policy)
    {
    }
    GASpatialGeometryResult importGeometry(const GADataObject& source) const override;
    GASpatialGeometryResult importGeometry(const GADataObject& source, GAGeometryInputPrecision precision) const override;
    std::unique_ptr<IGASpatialBooleanWorker> createWorker(const GASpatialGeometry& operand) const override;

    GASpatialGeometryResult unite(std::span<const GASpatialGeometry> inputs) const override;

    GASpatialPartitionResult partition(const GASpatialGeometry& source, const ga::spatial_scene::OctreeCell& cell,
                                       double minChildExtent) const override;

    std::vector<ga::spatial_scene::ConservativeHalfspace>
    candidateHalfspaces(const GASpatialGeometry& operand, const GASpatialCandidateFilterPolicy& policy) const override;

private:
    GAGeometryInputPrecision policy_;
};
