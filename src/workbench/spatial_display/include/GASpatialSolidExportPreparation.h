#pragma once
#include "IGAMeshInputRepairer.h"
#include "IGASpatialGeometryBackend.h"

#include <optional>

struct GASpatialSolidExportResult
{
    std::unique_ptr<GAMeshDataObject> mesh;
    std::optional<GAMeshInputRepairReport> repair;
};
// Worker-only exchange preparation; owns a private double snapshot, never native scene state.
// A repairer explicitly selects repair; null selects strict validation only. Failure throws before file IO.
GASpatialSolidExportResult gaPrepareSpatialSolidExport(std::unique_ptr<GAMeshDataObject> mesh,
                                                       const IGASpatialGeometryBackend& validator,
                                                       const IGAMeshInputRepairer* repairer = nullptr,
                                                       const GAMeshInputRepairOptions& options = {});
