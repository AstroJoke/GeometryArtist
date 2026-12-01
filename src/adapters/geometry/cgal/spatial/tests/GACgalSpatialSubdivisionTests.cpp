#include "GACgalGeometryTestMeshes.h"
#include "GACgalSpatialGeometryAdapter.h"
#include "GADataStore.h"
#include "GASpatialBooleanSession.h"

#include <array>
#include <iostream>
using namespace ga::cgal_test;
using namespace ga::spatial_scene;
namespace
{
GASpatialGeometry shape(const GACgalSpatialGeometryAdapter& b, double lo, double hi)
{
    auto result = b.importGeometry(*cube(lo, hi));
    require(result.status == GAGeometryStatus::Success, "Import failed");
    return result.geometry;
}
double volume(const GASpatialGeometry& s)
{
    GADataStore data;
    auto mesh = std::dynamic_pointer_cast<const GAMeshDataObject>(data.access(s->exportGeometry("child", data)));
    require(mesh != nullptr, "Export failed");
    return signedVolume(*mesh);
}
void drain(GASpatialBooleanSession& s)
{
    while (s.pending())
    {
        s.poll();
        s.wait();
    }
}
void recursiveSessionPartition()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    const auto source = shape(*backend, 0, 4);
    require(source->boundaryFaceCount() == 6, "Expected six native cube faces");
    GASpatialBooleanSession session(backend);
    const auto root = session.insert(source);
    std::size_t failures = 0;
    session.setSubdivisionCompletion(
        [&](const auto& r)
        {
            if (r.status != GASpatialStepStatus::Published)
            {
                ++failures;
                std::cerr << r.message << '\n';
            }
        });
    session.requestPrepartition(2);
    drain(session);
    require(!failures && session.ids().size() == 64, "Real recursive partition failed");
    double total = 0;
    for (const auto id : session.ids())
    {
        total += volume(session.get(id)->geometry);
        require(session.cell(id)->root == root && session.cell(id)->path.size() == 2, "Real topology lost");
    }
    require(std::abs(total - 64) < VolumeTolerance && volume(source) == 64, "Volume/source changed");
    GASpatialStepReport report;
    session.submitDifference(shape(*backend, -1, 1),
                             [&](const auto& r)
                             {
                                 report = r;
                             });
    drain(session);
    require(report.status == GASpatialStepStatus::Published && report.statistics.erased == 1 &&
                session.ids().size() == 63,
            "Cut did not remove partition leaf");
    for (const auto id : session.ids())
        require(session.cell(id)->root == root, "Cut rebuilt roots");
}
void realPartitions()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    const auto source = shape(*backend, 0, 4);
    const ObjectId root = 1;
    const OctreeCell rootCell{root, *source->bounds(), {}};
    const auto result = backend->partition(source, rootCell, 0);
    require(result.status == GAGeometryStatus::Success, result.message.c_str());
    require(result.children.size() == topology::kChildCount, "Missing occupied octants");
    std::array<bool, topology::kChildCount> seen{};
    double total = 0;
    for (const auto& child : result.children)
    {
        require(child.octant < seen.size() && !seen[child.octant], "Unexpected octant");
        seen[child.octant] = true;
        require(rootCell.child(child.octant).bounds().contains(*child.geometry->bounds()), "Child in wrong octant");
        total += volume(child.geometry);
    }
    require(std::abs(total - 64) < VolumeTolerance && volume(source) == 64, "Volume/source changed");
    // The adapter checks exact unions; additionally exercise cavities and empty octants here.
    const auto hollow = backend->createWorker(shape(*backend, 1, 3))->difference(source);
    require(hollow.status == GAGeometryStatus::Success, "Hollow fixture failed");
    const auto split = backend->partition(hollow.geometry, {root, *source->bounds(), {}}, 0);
    require(split.status == GAGeometryStatus::Success && split.children.size() == 8, split.message.c_str());
    total = 0;
    for (const auto& c : split.children)
        total += volume(c.geometry);
    require(std::abs(total - 56) < VolumeTolerance, "Cavity filled by partition");
    const auto sparse = backend->partition(shape(*backend, 0, 1), {root, *source->bounds(), {}}, 0);
    require(sparse.status == GAGeometryStatus::Success && sparse.children.size() == 1 && sparse.children[0].octant == 0,
            "Empty octants retained");
    require(backend->partition(source, {root, {{0, 0, 0}, {1, 1, 1}}, {}}, 0).status != GAGeometryStatus::Success,
            "Out-of-cell geometry accepted");
    require(backend->partition(source, {root, *source->bounds(), {}}, 2).status != GAGeometryStatus::Success,
            "Minimum extent ignored");
    // Midpoints have no representable double; recursive splitting must still use the original exact root/path.
    const auto narrow = shape(*backend, 1, std::nextafter(1.0, 2.0));
    const OctreeCell cell{root, *narrow->bounds(), {}};
    auto first = backend->partition(narrow, cell, 0);
    require(first.status == GAGeometryStatus::Success && first.children.size() == 8, first.message.c_str());
    auto second = backend->partition(first.children[0].geometry, cell.child(first.children[0].octant), 0);
    require(second.status == GAGeometryStatus::Success && second.children.size() == 8, second.message.c_str());
}
} // namespace
int main()
{
    try
    {
        realPartitions();
        recursiveSessionPartition();
        std::cout << "Exact CGAL partition tests passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
