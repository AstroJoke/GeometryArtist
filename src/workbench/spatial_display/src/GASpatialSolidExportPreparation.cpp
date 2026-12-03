#include "GASpatialSolidExportPreparation.h"

#include <stdexcept>

GASpatialSolidExportResult gaPrepareSpatialSolidExport(std::unique_ptr<GAMeshDataObject> mesh,
                                                       const IGASpatialGeometryBackend& validator,
                                                       const IGAMeshInputRepairer* repairer,
                                                       const GAMeshInputRepairOptions& options)
{
    if (!mesh || mesh->empty())
        throw std::invalid_argument("Solid export requires a non-empty mesh");
    GASpatialSolidExportResult result;
    if (repairer)
    {
        auto repaired = repairer->repair(*mesh, options);
        if (repaired.status != GAGeometryStatus::Success || !repaired.mesh)
            throw std::runtime_error("Export repair failed: " + repaired.message);
        result.repair = repaired.report;
        mesh = std::move(repaired.mesh);
    }
    // Validate the actual binary64 coordinates, not just the source exact solid or index topology.
    auto checked = validator.importGeometry(*mesh);
    if (checked.status != GAGeometryStatus::Success || !checked.geometry || !checked.geometry->bounds())
        throw std::runtime_error("Double export is not a valid non-empty solid; native scene is unchanged. " +
                                 checked.message);
    result.mesh = std::move(mesh);
    return result;
}
