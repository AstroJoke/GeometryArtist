#include "GACgalMeshRepairInternal.h"

#include <CGAL/Polygon_mesh_processing/repair_self_intersections.h>

namespace ga::cgal_repair
{
namespace
{
namespace PMP = CGAL::Polygon_mesh_processing;
struct IterationVisitor : PMP::experimental::Remove_self_intersection_default_visitor<Mesh>
{
    GAMeshInputRepairReport* report = nullptr;
    void start_iteration()
    {
        ++report->selfIntersectionIterations;
    }
};
} // namespace
void repairSelfIntersections(Mesh& mesh, const GAMeshInputRepairOptions& options, GAMeshInputRepairReport& report)
{
    report.selfIntersectionRepairAttempted = true;
    report.selfIntersectionInputTriangles = mesh.number_of_faces();
    IterationVisitor visitor;
    visitor.report = &report;
    // Keep the old algorithm's genus-preserving, non-smoothing behavior explicit.
    report.selfIntersectionAlgorithmSucceeded = PMP::experimental::remove_self_intersections(
        mesh, CGAL::parameters::number_of_iterations(static_cast<int>(options.maximumSelfIntersectionIterations))
                  .preserve_genus(true)
                  .use_smoothing(false)
                  .visitor(visitor));
    mesh.collect_garbage();
    report.selfIntersectionOutputTriangles = mesh.number_of_faces();
}
} // namespace ga::cgal_repair
