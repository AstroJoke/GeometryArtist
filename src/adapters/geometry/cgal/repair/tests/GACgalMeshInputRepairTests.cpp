#include "GACgalGeometryTestMeshes.h"
#include "GACgalMeshInputRepairer.h"

#include <algorithm>
#include <array>
#include <future>
#include <iostream>
#include <map>
using namespace ga::cgal_test;
void planarRemeshing()
{
    GACgalMeshInputRepairer repairer;
    auto source = cube(0, 2);
    const auto view = source->view();
    std::vector<double> points(view.positions, view.positions + view.vertexCount * CoordinateCount);
    std::vector<std::uint32_t> triangles;
    for (std::size_t f = 0; f < view.indexCount; f += TriangleCornerCount)
    {
        const auto center = static_cast<std::uint32_t>(points.size() / CoordinateCount);
        for (std::size_t axis = 0; axis < CoordinateCount; ++axis)
            points.push_back((view.positions[CoordinateCount * view.indices[f] + axis] +
                              view.positions[CoordinateCount * view.indices[f + 1] + axis] +
                              view.positions[CoordinateCount * view.indices[f + 2] + axis]) /
                             TriangleCornerCount);
        for (std::size_t corner = 0; corner < TriangleCornerCount; ++corner)
            triangles.insert(triangles.end(),
                             {view.indices[f + corner], view.indices[f + (corner + 1) % TriangleCornerCount], center});
    }
    auto split = mesh(points, triangles);
    auto ordinary = repairer.repair(*split);
    require(ordinary.mesh && ordinary.mesh->indexCount() == 108 && !ordinary.report.planarRemeshed,
            "Ordinary repair silently remeshed coplanar triangles");
    GAMeshInputRepairOptions options;
    options.remeshPlanarPatches = true;
    auto remeshed = repairer.repair(*split, options);
    require(remeshed.mesh && remeshed.report.planarRemeshed && remeshed.report.planarInputTriangles == 36 &&
                remeshed.report.planarOutputTriangles == 12 && remeshed.mesh->vertexCount() == 8 &&
                std::abs(signedVolume(*remeshed.mesh) - 8) < VolumeTolerance,
            "Explicit planar remeshing did not remove interior triangulation");
    require(split->indexCount() == 108 && std::equal(points.begin(), points.end(), split->view().positions),
            "Planar repair mutated source");
    // Tiny noncoplanar feature must survive; equality is also checked inside the adapter.
    points[view.vertexCount * CoordinateCount + 2] -= 1e-12;
    auto bump = mesh(points, triangles);
    auto kept = repairer.repair(*bump, options);
    require(kept.mesh && kept.mesh->indexCount() > remeshed.mesh->indexCount(), "Tiny noncoplanar feature removed");
    options.maximumTriangles = 35;
    require(!repairer.repair(*split, options).mesh, "Planar option bypassed input budget");
}
void explicitTopologyRepair()
{
    GACgalMeshInputRepairer repairer;
    const auto source = cube();
    const auto view = source->view();
    std::vector<double> points;
    std::vector<std::uint32_t> triangles;
    for (std::size_t i = 0; i < view.indexCount; ++i)
    {
        const auto* p = view.positions + CoordinateCount * view.indices[i];
        triangles.push_back(static_cast<std::uint32_t>(triangles.size()));
        points.insert(points.end(), p, p + CoordinateCount);
    }
    auto disconnected = mesh(points, triangles);
    GAMeshInputRepairOptions options;
    options.mergeCoincidentVertices = false;
    require(!repairer.repair(*disconnected, options).mesh, "Unrequested stitching changed topology");
    options.stitchBorders = true;
    const auto stitched = repairer.repair(*disconnected, options);
    require(stitched.mesh && stitched.report.stitchedBorderPairs > 0 &&
                std::abs(signedVolume(*stitched.mesh) - 8) < VolumeTolerance,
            "Explicit border stitching did not restore a closed cube");
    require(disconnected->vertexCount() == view.indexCount, "Stitch mutated input");
    auto fan = mesh({0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, -1, 0}, {0, 1, 2, 1, 0, 3, 0, 1, 4});
    const auto strict = repairer.repair(*fan);
    require(!strict.mesh && strict.report.splitVertices > 0, "Default implicitly accepted a soup split");
    options = {};
    options.splitNonManifoldVertices = true;
    options.maximumVertices = fan->vertexCount();
    const auto bounded = repairer.repair(*fan, options);
    require(!bounded.mesh && bounded.message == "Split mesh exceeds vertex budget", "Split bypassed vertex budget");
    options.maximumVertices = 100;
    const auto open = repairer.repair(*fan, options);
    require(!open.mesh && open.report.splitVertices > 0 &&
                open.message != "Soup requires ambiguous non-manifold splitting",
            "Explicit split bypassed final surface checks");
    options.orientSolid = false;
    require(!repairer.repair(*fan, options).mesh, "Split accepted without orientation");
}
int main()
{
    try
    {
        planarRemeshing();
        explicitTopologyRepair();
        GACgalMeshInputRepairer repairer;
        auto source = cube(0, 2);
        const auto v = source->view();
        std::vector<double> points(v.positions, v.positions + v.vertexCount * CoordinateCount);
        std::vector<std::uint32_t> triangles(v.indices, v.indices + v.indexCount);
        // Duplicate vertex, duplicate face, isolated vertex and zero-area triangle.
        points.insert(points.end(), {0, 0, 0, 9, 9, 9});
        triangles[0] = 8;
        triangles.insert(triangles.end(), {0, 2, 1, 0, 0, 1});
        auto dirty = mesh(points, triangles);
        auto result = repairer.repair(*dirty);
        require(result.status == GAGeometryStatus::Success && result.mesh, "Cleanup failed");
        require(result.report.mergedVertices == 1 && result.report.removedDuplicateTriangles == 1 &&
                    result.report.removedDegenerateTriangles == 1 && result.report.removedIsolatedVertices == 1,
                "Cleanup diagnostics wrong");
        require(result.mesh->vertexCount() == 8 && result.mesh->indexCount() == 36 &&
                    std::abs(signedVolume(*result.mesh) - 8) < VolumeTolerance,
                "Cleanup changed cube volume");
        require(dirty->vertexCount() == 10 && dirty->indexCount() == 42 && dirty->view().indices[0] == 8,
                "Source changed");
        GAMeshInputRepairOptions options;
        options.removeDuplicateTriangles = false;
        require(!repairer.repair(*dirty, options).mesh, "Disabled cleanup ignored");
        options = {};
        options.maximumVertices = 4;
        require(!repairer.repair(*source, options).mesh, "Input budget ignored");
        points.assign(v.positions, v.positions + v.vertexCount * CoordinateCount);
        triangles.assign(v.indices, v.indices + v.indexCount);
        for (std::size_t i = 0; i < triangles.size(); i += TriangleCornerCount)
            std::swap(triangles[i + 1], triangles[i + 2]);
        auto inward = mesh(points, triangles);
        options = {};
        options.orientSolid = false;
        require(!repairer.repair(*inward, options).mesh, "Inward shell accepted without orientation");
        auto outward = repairer.repair(*inward);
        require(outward.mesh && std::abs(signedVolume(*outward.mesh) - 8) < VolumeTolerance, "Orientation failed");
        triangles.assign(v.indices + 6, v.indices + v.indexCount);
        auto hole = mesh(points, triangles);
        require(!repairer.repair(*hole).mesh, "Implicit hole filling");
        options = {};
        options.fillHoles = true;
        options.maximumHoleEdges = 3;
        require(!repairer.repair(*hole, options).mesh, "Hole edge budget ignored");
        options.maximumHoleEdges = 4;
        auto filled = repairer.repair(*hole, options);
        require(filled.mesh && filled.report.filledHoles == 1 && filled.report.addedTriangles == 2 &&
                    std::abs(signedVolume(*filled.mesh) - 8) < VolumeTolerance,
                "Hole patch incorrect");
        // Nested shells must keep the cavity rather than independently pointing every shell outward.
        auto inner = cube(.5, 1.5);
        const auto iv = inner->view();
        points.assign(v.positions, v.positions + v.vertexCount * CoordinateCount);
        points.insert(points.end(), iv.positions, iv.positions + iv.vertexCount * CoordinateCount);
        triangles.assign(v.indices, v.indices + v.indexCount);
        for (std::size_t i = 0; i < iv.indexCount; ++i)
            triangles.push_back(iv.indices[i] + 8);
        auto cavity = mesh(points, triangles);
        auto repairedCavity = repairer.repair(*cavity);
        require(repairedCavity.mesh && std::abs(signedVolume(*repairedCavity.mesh) - 7) < VolumeTolerance,
                "Cavity filled by orientation");
        options = {};
        options.remeshPlanarPatches = true;
        auto planarCavity = repairer.repair(*cavity, options);
        require(planarCavity.mesh && planarCavity.report.planarRemeshed &&
                    std::abs(signedVolume(*planarCavity.mesh) - 7) < VolumeTolerance,
                "Planar remeshing filled cavity");
        points.assign(v.positions, v.positions + v.vertexCount * CoordinateCount);
        triangles.assign(v.indices, v.indices + v.indexCount);
        points.insert(points.end(), {1e-12, 0, 0});
        triangles[0] = 8;
        auto nearSeam = mesh(points, triangles);
        const auto nearResult = repairer.repair(*nearSeam);
        require(!nearResult.mesh && nearResult.report.mergedVertices == 0, "Repair silently welded near coordinates");
        auto overlapping = cube(1, 3);
        const auto ov = overlapping->view();
        points.assign(v.positions, v.positions + v.vertexCount * CoordinateCount);
        points.insert(points.end(), ov.positions, ov.positions + ov.vertexCount * CoordinateCount);
        triangles.assign(v.indices, v.indices + v.indexCount);
        for (std::size_t i = 0; i < ov.indexCount; ++i)
            triangles.push_back(ov.indices[i] + 8);
        auto intersections = mesh(points, triangles);
        require(!repairer.repair(*intersections).mesh, "Self-intersecting shells were silently repaired");
        auto parallel = std::async(std::launch::async,
                                   [&]
                                   {
                                       return repairer.repair(*dirty);
                                   });
        require(repairer.repair(*source).mesh && parallel.get().mesh, "Independent repairs failed");
        std::cout << "Mesh input repair tests passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
