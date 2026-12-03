#pragma once
#include "IGAMeshInputRepairer.h"

// Stateless; all CGAL state is private to one call. Exact coordinate equality, no tolerance welding.
class GACgalMeshInputRepairer : public IGAMeshInputRepairer
{
public:
    GAMeshInputRepairResult repair(const GADataObject& input,
                                   const GAMeshInputRepairOptions& options = {}) const override;
};
