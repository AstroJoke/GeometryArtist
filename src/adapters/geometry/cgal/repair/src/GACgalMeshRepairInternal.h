#pragma once
#include "IGAMeshInputRepairer.h"

#include <CGAL/Exact_predicates_exact_constructions_kernel.h>
#include <CGAL/Surface_mesh.h>

namespace ga::cgal_repair
{
using Kernel = CGAL::Exact_predicates_exact_constructions_kernel;
using Mesh = CGAL::Surface_mesh<Kernel::Point_3>;
// Private candidate only. Caller must validate budgets, topology and the final double output.
void repairSelfIntersections(Mesh& mesh, const GAMeshInputRepairOptions& options, GAMeshInputRepairReport& report);
} // namespace ga::cgal_repair
