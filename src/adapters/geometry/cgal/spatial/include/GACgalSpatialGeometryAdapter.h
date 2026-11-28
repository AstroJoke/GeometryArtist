#pragma once
#include "GAGeometryInputPrecision.h"
#include "IGASpatialGeometryBackend.h"

// Supplies immutable native snapshots and private workers; the domain owns scheduling and publication.
class GACgalSpatialGeometryAdapter : public IGASpatialGeometryBackend
{
public:
    explicit GACgalSpatialGeometryAdapter(GAGeometryInputPrecision policy = {})
        : policy_(policy)
    {
    }
    GASpatialGeometryResult importGeometry(const GADataObject& source) const override;
    std::unique_ptr<IGASpatialBooleanWorker> createWorker(const GASpatialGeometry& operand) const override;

private:
    GAGeometryInputPrecision policy_;
};
