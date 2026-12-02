#include "GACgalMeshInputRepairer.h"

#include "GACgalGeometryAdapter.h"
#include "GACgalMeshRepairInternal.h"

#include <CGAL/Exact_predicates_exact_constructions_kernel.h>
#include <CGAL/Nef_polyhedron_3.h>
#if __has_include(<CGAL/boost/graph/border.h>)
#include <CGAL/boost/graph/border.h>
#else
#include <CGAL/Polygon_mesh_processing/border.h>
#endif
#include <CGAL/Polygon_mesh_processing/orient_polygon_soup.h>
#include <CGAL/Polygon_mesh_processing/orientation.h>
#include <CGAL/Polygon_mesh_processing/polygon_soup_to_polygon_mesh.h>
#include <CGAL/Polygon_mesh_processing/remesh_planar_patches.h>
#include <CGAL/Polygon_mesh_processing/repair.h>
#include <CGAL/Polygon_mesh_processing/self_intersections.h>
#include <CGAL/Polygon_mesh_processing/stitch_borders.h>
#include <CGAL/Polygon_mesh_processing/triangulate_hole.h>
#include <CGAL/Surface_mesh.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

namespace
{
using ga::cgal_repair::Kernel;
using ga::cgal_repair::Mesh;
namespace PMP = CGAL::Polygon_mesh_processing;
// Avoid importing deprecated wrappers alongside the newer remeshing header.
#if __has_include(<CGAL/boost/graph/border.h>)
namespace Border = CGAL;
#else
namespace Border = CGAL::Polygon_mesh_processing;
#endif
constexpr std::size_t Corners = 3;
void require(bool value, const char* message)
{
    if (!value)
        throw std::invalid_argument(message);
}
} // namespace
GAMeshInputRepairResult GACgalMeshInputRepairer::repair(const GADataObject& input,
                                                        const GAMeshInputRepairOptions& options) const
{
    GAMeshInputRepairResult result;
    try
    {
        const auto* source = dynamic_cast<const GAMeshDataObject*>(&input);
        require(source && !source->empty(), "Repair requires a non-empty indexed triangle mesh");
        const auto view = source->view();
        auto& report = result.report;
        report.inputVertices = view.vertexCount;
        report.inputTriangles = view.indexCount / Corners;
        require(view.vertexCount <= (std::numeric_limits<std::uint32_t>::max)(), "Vertex count exceeds index range");
        require(view.vertexCount <= options.maximumVertices && report.inputTriangles <= options.maximumTriangles,
                "Input exceeds repair budget");
        require(!options.fillHoles || (options.maximumHoleEdges >= Corners && options.maximumHoles > 0),
                "Invalid hole-filling budget");
        require(!options.repairSelfIntersections || (options.maximumSelfIntersectionIterations > 0 &&
                                                     options.maximumSelfIntersectionIterations <=
                                                         GAMeshInputRepairOptions::MaximumSelfIntersectionIterations),
                "Invalid self-intersection iteration budget");
        std::vector<Kernel::Point_3> points;
        std::vector<std::size_t> remap(view.vertexCount);
        std::map<std::array<double, Corners>, std::size_t> unique;
        for (std::size_t i = 0; i < view.vertexCount; ++i)
        {
            const std::array<double, Corners> p{view.positions[Corners * i], view.positions[Corners * i + 1],
                                                view.positions[Corners * i + 2]};
            require(std::all_of(p.begin(), p.end(),
                                [](double v)
                                {
                                    return std::isfinite(v);
                                }),
                    "Non-finite coordinate");
            auto existing = unique.end();
            if (options.mergeCoincidentVertices)
                existing = unique.find(p);
            if (existing != unique.end())
            {
                remap[i] = existing->second;
                ++report.mergedVertices;
            }
            else
            {
                remap[i] = points.size();
                unique.emplace(p, points.size());
                points.emplace_back(p[0], p[1], p[2]);
            }
        }
        std::vector<std::vector<std::size_t>> triangles;
        std::set<std::array<std::size_t, Corners>> seen;
        for (std::size_t i = 0; i < view.indexCount; i += Corners)
        {
            std::array<std::size_t, Corners> t;
            for (std::size_t j = 0; j < Corners; ++j)
            {
                require(view.indices[i + j] < remap.size(), "Index outside input");
                t[j] = remap[view.indices[i + j]];
            }
            if (CGAL::collinear(points[t[0]], points[t[1]], points[t[2]]))
            {
                require(options.removeDegenerateTriangles, "Degenerate triangle cleanup is disabled");
                ++report.removedDegenerateTriangles;
                continue;
            }
            auto key = t;
            std::sort(key.begin(), key.end());
            if (!seen.insert(key).second)
            {
                require(options.removeDuplicateTriangles, "Duplicate triangle cleanup is disabled");
                ++report.removedDuplicateTriangles;
                continue;
            }
            triangles.emplace_back(t.begin(), t.end());
        }
        require(!triangles.empty(), "Cleanup left no triangles");
        require(!options.splitNonManifoldVertices || options.orientSolid,
                "Non-manifold splitting requires soup orientation");
        if (options.orientSolid)
        {
            const auto before = points.size();
            const bool manifold = PMP::orient_polygon_soup(points, triangles);
            report.splitVertices = points.size() - before;
            // Unlike the legacy unchecked call, a split requires explicit policy and a new solid validation.
            require(manifold || options.splitNonManifoldVertices, "Soup requires ambiguous non-manifold splitting");
            require(points.size() <= options.maximumVertices &&
                        points.size() <= (std::numeric_limits<std::uint32_t>::max)(),
                    "Split mesh exceeds vertex budget");
        }
        require(PMP::is_polygon_soup_a_polygon_mesh(triangles),
                "Triangles do not form a consistently oriented manifold mesh");
        Mesh mesh;
        PMP::polygon_soup_to_polygon_mesh(points, triangles, mesh);
        if (options.stitchBorders)
            report.stitchedBorderPairs = PMP::stitch_borders(mesh);
        report.removedIsolatedVertices = PMP::remove_isolated_vertices(mesh);
        mesh.collect_garbage();
        if (PMP::does_self_intersect(mesh))
        {
            require(options.repairSelfIntersections, "Mesh has self-intersections");
            ga::cgal_repair::repairSelfIntersections(mesh, options, report);
            require(report.selfIntersectionAlgorithmSucceeded,
                    "Self-intersection repair could not resolve the surface");
            require(!mesh.is_empty() && CGAL::is_valid_polygon_mesh(mesh) && CGAL::is_triangle_mesh(mesh),
                    "Self-intersection repair left an invalid triangle surface");
            require(mesh.number_of_vertices() <= options.maximumVertices &&
                        mesh.number_of_vertices() <= (std::numeric_limits<std::uint32_t>::max)() &&
                        mesh.number_of_faces() <= options.maximumTriangles,
                    "Self-intersection output exceeds repair budget");
            report.removedIsolatedVertices += PMP::remove_isolated_vertices(mesh);
            mesh.collect_garbage();
            require(!PMP::does_self_intersect(mesh), "Self-intersections remain after repair");
        }
        std::vector<Mesh::Halfedge_index> boundaries;
        Border::extract_boundary_cycles(mesh, std::back_inserter(boundaries));
        require(boundaries.empty() || options.fillHoles, "Open boundaries remain; hole filling is disabled");
        require(boundaries.size() <= options.maximumHoles, "Hole count exceeds repair budget");
        // Validate every boundary before any patch is generated.
        for (auto h : boundaries)
        {
            std::size_t count = 0;
            auto cursor = h;
            do
            {
                ++count;
                cursor = mesh.next(cursor);
            } while (cursor != h);
            require(count <= options.maximumHoleEdges, "Boundary exceeds edge budget");
        }
        for (auto h : boundaries)
        {
            std::vector<Mesh::Face_index> patch;
            PMP::triangulate_hole(mesh, h, CGAL::parameters::face_output_iterator(std::back_inserter(patch)));
            require(!patch.empty(), "Hole triangulation failed");
            ++report.filledHoles;
            report.addedTriangles += patch.size();
            require(mesh.number_of_faces() <= options.maximumTriangles, "Patched mesh exceeds triangle budget");
        }
        require(CGAL::is_closed(mesh) && !PMP::does_self_intersect(mesh),
                "Repaired boundary is not a simple closed surface");
        // Includes nesting parity, preserving cavity orientation.
        if (options.orientSolid)
            PMP::orient_to_bound_a_volume(mesh);
        if (options.remeshPlanarPatches)
        {
            // Exact coplanarity only; never use a device-dependent angle or distance threshold.
            constexpr double ExactCoplanarCosine = 1.0;
            report.planarInputTriangles = mesh.number_of_faces();
            Mesh candidate;
            PMP::remesh_planar_patches(mesh, candidate, CGAL::parameters::cosine_of_maximum_angle(ExactCoplanarCosine));
            require(!candidate.is_empty() && CGAL::is_triangle_mesh(candidate) && CGAL::is_closed(candidate) &&
                        !PMP::does_self_intersect(candidate),
                    "Planar remesh is not a closed triangle surface");
            require(candidate.number_of_vertices() <= options.maximumVertices &&
                        candidate.number_of_faces() <= options.maximumTriangles,
                    "Planar output exceeds repair budget");
            // Compare with the repaired candidate, including any explicitly requested hole patches.
            using Solid = CGAL::Nef_polyhedron_3<Kernel>;
            const Solid before(mesh);
            // Include the neutral double output round-trip in the exact equivalence check.
            for (auto vertex : candidate.vertices())
            {
                const auto& point = candidate.point(vertex);
                const std::array<double, Corners> output{CGAL::to_double(point.x()), CGAL::to_double(point.y()),
                                                         CGAL::to_double(point.z())};
                require(std::all_of(output.begin(), output.end(),
                                    [](double value)
                                    {
                                        return std::isfinite(value);
                                    }),
                        "Planar output has non-finite coordinates");
                candidate.point(vertex) = Kernel::Point_3(output[0], output[1], output[2]);
            }
            require(CGAL::is_closed(candidate) && !PMP::does_self_intersect(candidate),
                    "Planar double output is not a simple closed surface");
            const Solid after(candidate);
            require(before.symmetric_difference(after).is_empty(), "Planar remesh changed the exact solid");
            report.planarOutputTriangles = candidate.number_of_faces();
            report.planarRemeshed = true;
            mesh = std::move(candidate);
        }
        std::vector<double> positions;
        std::vector<std::uint32_t> indices;
        std::map<Mesh::Vertex_index, std::uint32_t> outputIds;
        for (auto v : mesh.vertices())
        {
            outputIds.emplace(v, static_cast<std::uint32_t>(outputIds.size()));
            const auto& p = mesh.point(v);
            positions.insert(positions.end(), {CGAL::to_double(p.x()), CGAL::to_double(p.y()), CGAL::to_double(p.z())});
        }
        for (auto f : mesh.faces())
            for (auto v : CGAL::vertices_around_face(mesh.halfedge(f), mesh))
                indices.push_back(outputIds.at(v));
        auto output = std::make_unique<GAMeshDataObject>("Repaired mesh");
        require(output->setData({positions.data(), outputIds.size(), indices.data(), indices.size()}),
                "Cannot create repaired data");
        // Keep the normal import gate unchanged; output must pass the same strict solid validation.
        GACgalGeometryAdapter validator;
        const auto handle = validator.importGeometry(*output);
        require(handle != GAInvalidGeometryHandle, "Candidate failed strict solid validation");
        validator.releaseGeometry(handle);
        report.outputVertices = output->vertexCount();
        report.outputTriangles = output->indexCount() / Corners;
        result.status = GAGeometryStatus::Success;
        result.mesh = std::move(output);
    }
    catch (const std::invalid_argument& e)
    {
        result.status = GAGeometryStatus::InvalidGeometry;
        result.message = e.what();
    }
    catch (const std::exception& e)
    {
        result.status = GAGeometryStatus::Failed;
        result.message = e.what();
    }
    return result;
}
