#include "GACgalGeometryInternal.h"
#include "GACgalSpatialGeometryAdapter.h"
#include "GACgalSpatialGeometryInternal.h"

#include <CGAL/Polygon_mesh_processing/clip.h>
#include <CGAL/boost/graph/convert_nef_polyhedron_to_polygon_mesh.h>
#include <CGAL/boost/graph/helpers.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

using namespace ga::cgal_geometry;
using namespace ga::cgal_spatial;
using namespace ga::spatial_scene;

class GACgalSpatialSubdivisionAccess
{
public:
    static std::vector<std::pair<unsigned char, GAGeometryHandle>>
    split(GACgalGeometryAdapter& resource, GAGeometryHandle handle, const OctreeCell& cell, double minExtent)
    {
        std::lock_guard lock(resource.impl_->mutex);
        const auto& source = *resource.impl_->resources.at(handle);
        if (source.is_empty())
            throw std::invalid_argument("Cannot partition an empty solid");
        using FT = Kernel::FT;
        std::array<FT, topology::kAxisCount> lo, hi, mid;
        if (!cell.rootBounds.valid() || !std::isfinite(minExtent) || minExtent < 0)
            throw std::invalid_argument("Invalid partition domain");
        for (int axis = 0; axis < topology::kAxisCount; ++axis)
        {
            lo[axis] = FT(cell.rootBounds.min[axis]);
            hi[axis] = FT(cell.rootBounds.max[axis]);
        }
        // Bisect exact binary-rational root endpoints along the path, not outward-rounded bounds.
        for (const auto octant : cell.path)
        {
            if (octant >= topology::kChildCount)
                throw std::invalid_argument("Invalid octant path");
            for (int axis = 0; axis < topology::kAxisCount; ++axis)
            {
                const FT center = (lo[axis] + hi[axis]) / topology::kSidesPerAxis;
                if (octant & topology::highSideMask(axis))
                    lo[axis] = center;
                else
                    hi[axis] = center;
            }
        }
        for (int axis = 0; axis < topology::kAxisCount; ++axis)
        {
            if (hi[axis] - lo[axis] <= FT(minExtent) * topology::kSidesPerAxis)
                throw std::invalid_argument("Partition extent limit reached");
            mid[axis] = (lo[axis] + hi[axis]) / topology::kSidesPerAxis;
        }
        Mesh mesh;
        CGAL::convert_nef_polyhedron_to_polygon_mesh(source, mesh, true);
        for (const auto vertex : mesh.vertices())
            for (int axis = 0; axis < topology::kAxisCount; ++axis)
                if (mesh.point(vertex)[axis] < lo[axis] || mesh.point(vertex)[axis] > hi[axis])
                    throw std::invalid_argument("Geometry outside exact partition cell");
        struct Piece
        {
            Mesh mesh;
            unsigned char octant;
        };
        std::vector<Piece> pieces;
        pieces.push_back({std::move(mesh), 0});
        // Three fixed-axis clipping passes produce octants; rebuild Nef only for final pieces.
        for (int axis = 0; axis < topology::kAxisCount; ++axis)
        {
            std::vector<Piece> next;
            next.reserve(pieces.size() * topology::kSidesPerAxis);
            std::array<FT, topology::kAxisCount> normal;
            normal.fill(FT(0));
            normal[axis] = 1;
            const Kernel::Plane_3 plane(normal[0], normal[1], normal[2], -mid[axis]);
            for (auto& piece : pieces)
            {
                FT min = piece.mesh.point(*piece.mesh.vertices().begin())[axis], max = min;
                for (const auto vertex : piece.mesh.vertices())
                {
                    min = (std::min)(min, piece.mesh.point(vertex)[axis]);
                    max = (std::max)(max, piece.mesh.point(vertex)[axis]);
                }
                if (max <= mid[axis])
                {
                    next.push_back(std::move(piece));
                    continue;
                }
                if (min >= mid[axis])
                {
                    piece.octant |= topology::highSideMask(axis);
                    next.push_back(std::move(piece));
                    continue;
                }
                for (int side = 0; side < topology::kSidesPerAxis; ++side)
                {
                    Piece child{piece.mesh,
                                static_cast<unsigned char>(piece.octant | (side * topology::highSideMask(axis)))};
                    if (!CGAL::Polygon_mesh_processing::clip(child.mesh, side ? plane.opposite() : plane,
                                                             CGAL::parameters::clip_volume(true)))
                        throw std::runtime_error("Closed-volume clipping failed");
                    if (child.mesh.is_empty())
                        continue;
                    if (!CGAL::is_closed(child.mesh))
                        throw std::runtime_error("Open partition boundary");
                    next.push_back(std::move(child));
                }
            }
            pieces = std::move(next);
        }
        Nef united;
        std::vector<std::pair<unsigned char, std::unique_ptr<Nef>>> solids;
        for (auto& piece : pieces)
        {
            auto solid = buildSolid(piece.mesh);
            if (!solid)
                throw std::runtime_error("Invalid partition boundary");
            if (solid->is_empty())
                continue;
            if (!(united * *solid).regularization().is_empty())
                throw std::runtime_error("Partition interiors overlap");
            united = united + *solid;
            solids.emplace_back(piece.octant, std::move(solid));
        }
        // GA owns regularized solids; exact union must equal the source, including cavities.
        if (solids.empty() || united != source)
            throw std::runtime_error("Partition coverage mismatch");
        std::vector<std::pair<unsigned char, GAGeometryHandle>> handles;
        handles.reserve(solids.size());
        for (auto& [octant, solid] : solids)
            handles.emplace_back(octant, resource.impl_->publish(std::move(solid)));
        return handles;
    }
};
GASpatialPartitionResult GACgalSpatialGeometryAdapter::partition(const GASpatialGeometry& input, const OctreeCell& cell,
                                                                 double minChildExtent) const
{
    try
    {
        const auto native = std::dynamic_pointer_cast<const Snapshot>(input);
        if (!native)
            return {GAGeometryStatus::InvalidArgument, {}, "Foreign geometry snapshot"};
        auto resource = std::make_shared<GACgalGeometryAdapter>();
        const auto copied = resource->copyGeometryFrom(*native->resource, native->handle);
        if (copied.status != GAGeometryStatus::Success)
            return {copied.status, {}, copied.message ? copied.message : "Partition copy failed"};
        HandleGuard sourceGuard{*resource, copied.output};
        const auto handles = GACgalSpatialSubdivisionAccess::split(*resource, copied.output, cell, minChildExtent);
        GASpatialPartitionResult result;
        for (const auto& [octant, handle] : handles)
            result.children.push_back({octant, capture(resource, handle)});
        result.status = GAGeometryStatus::Success;
        return result;
    }
    catch (const std::exception& error)
    {
        return {GAGeometryStatus::Failed, {}, error.what()};
    }
    catch (...)
    {
        return {GAGeometryStatus::Failed, {}, "Partition failed"};
    }
}
