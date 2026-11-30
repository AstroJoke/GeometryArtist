#include "GACgalGeometryInternal.h"
#include "GACgalSpatialGeometryAdapter.h"
#include "GACgalSpatialGeometryInternal.h"

#include <CGAL/number_utils.h>
#include <algorithm>
#include <cmath>

using namespace ga::cgal_geometry;
using namespace ga::spatial_scene;
class GACgalSpatialCandidateAccess
{
public:
    static std::vector<ConservativeHalfspace> planes(const GACgalGeometryAdapter& resource, GAGeometryHandle handle,
                                                     const GASpatialCandidateFilterPolicy& policy)
    {
        std::lock_guard lock(resource.impl_->mutex);
        const auto& solid = *resource.impl_->resources.at(handle);
        constexpr std::size_t HalfFacetsPerFace = 2;
        if (solid.is_empty() || solid.number_of_vertices() > policy.maximumVertices ||
            solid.number_of_halffacets() / HalfFacetsPerFace > policy.maximumFaces)
            return {};
        std::vector<Kernel::Plane_3> certified;
        for (auto facet = solid.halffacets_begin(); facet != solid.halffacets_end(); ++facet)
        {
            auto plane = facet->plane();
            if (plane.is_degenerate())
                return {};
            bool positive = false, negative = false;
            // A bounded polyhedral solid lies in its vertices' convex hull. Certify every vertex.
            // Orient paired Nef facets by containment; abandon the filter if any plane has vertices on both sides.
            for (auto vertex = solid.vertices_begin(); vertex != solid.vertices_end(); ++vertex)
            {
                const auto side = plane.oriented_side(vertex->point());
                positive = positive || side == CGAL::ON_POSITIVE_SIDE;
                negative = negative || side == CGAL::ON_NEGATIVE_SIDE;
                if (positive && negative)
                    return {};
            }
            if (!positive && !negative)
                return {};
            if (positive)
                plane = plane.opposite();
            if (std::find(certified.begin(), certified.end(), plane) == certified.end())
                certified.push_back(plane);
        }
        auto interval = [](const Kernel::FT& value)
        {
            const auto pair = CGAL::to_interval(CGAL::exact(value));
            return CoefficientInterval{pair.first, pair.second};
        };
        std::vector<ConservativeHalfspace> result;
        result.reserve(certified.size());
        for (const auto& plane : certified)
        {
            ConservativeHalfspace converted{{{interval(plane.a()), interval(plane.b()), interval(plane.c())}},
                                            interval(plane.d())};
            auto valid = [](const CoefficientInterval& v)
            {
                return std::isfinite(v.lower) && std::isfinite(v.upper) && v.lower <= v.upper;
            };
            if (!valid(converted.offset) || !std::all_of(converted.normal.begin(), converted.normal.end(), valid))
                return {};
            result.push_back(converted);
        }
        return result;
    }
};
std::vector<ConservativeHalfspace>
GACgalSpatialGeometryAdapter::candidateHalfspaces(const GASpatialGeometry& operand,
                                                  const GASpatialCandidateFilterPolicy& policy) const
{
    if (!policy.enabled || !policy.maximumFaces || !policy.maximumVertices)
        return {};
    const auto native = std::dynamic_pointer_cast<const ga::cgal_spatial::Snapshot>(operand);
    if (!native)
        return {};
    // Read exact facets/vertices without mesh conversion or another Nef; protect lazy evaluation by the source
    // lock.
    return GACgalSpatialCandidateAccess::planes(*native->resource, native->handle, policy);
}
