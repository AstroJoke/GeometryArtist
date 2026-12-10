#include "GACgalGeometryInternal.h"

#include <CGAL/Modifier_base.h>
#include <CGAL/boost/graph/convert_nef_polyhedron_to_polygon_mesh.h>
#include <CGAL/number_utils.h>

namespace
{
#if defined(CGAL_HAS_THREADS) && !defined(CGAL_NO_ATOMIC)
// delegate() clones a shared SNC and point locator before calling this no-op modifier.
struct DetachNativeTopology : CGAL::Modifier_base<ga::cgal_geometry::Nef::SNC_structure>
{
    void operator()(ga::cgal_geometry::Nef::SNC_structure&) override {}
};
#endif
} // namespace

GAGeometryResult GACgalGeometryAdapter::copyGeometryFrom(const GACgalGeometryAdapter& source, GAGeometryHandle geometry)
{
    return copyGeometryFrom(source, geometry, GACgalCopyPolicy::TrustedNative);
}

GAGeometryResult GACgalGeometryAdapter::copyGeometryFrom(const GACgalGeometryAdapter& source, GAGeometryHandle geometry,
                                                         GACgalCopyPolicy policy)
{
    using namespace ga::cgal_geometry;
    if (policy != GACgalCopyPolicy::TrustedNative && policy != GACgalCopyPolicy::RebuildExactBoundary)
        return {GAGeometryStatus::InvalidArgument, GAInvalidGeometryHandle, "Invalid native copy policy"};
    try
    {
        Mesh detached;
        std::unique_ptr<Nef> output;
        {
            std::lock_guard sourceLock(source.impl_->mutex);
            const auto found = source.impl_->resources.find(geometry);
            if (found == source.impl_->resources.end())
            {
                return {GAGeometryStatus::InvalidArgument, GAInvalidGeometryHandle, "Invalid copy source"};
            }
#if defined(CGAL_HAS_THREADS) && !defined(CGAL_NO_ATOMIC)
            if (policy == GACgalCopyPolicy::TrustedNative)
            {
                // The resource table owns published solids; clone under the source lock, never expose its handle.
                output = std::make_unique<Nef>(*found->second);
                DetachNativeTopology detach;
                output->delegate(detach, /*compute_external=*/false, /*do_simplify=*/false);
            }
#endif
            if (!output && !found->second->is_empty())
            {
                CGAL::convert_nef_polyhedron_to_polygon_mesh(*found->second, detached, true);
                for (const auto vertex : detached.vertices())
                {
                    const auto point = detached.point(vertex);
                    // Materialize exact values under the source lock into fresh lazy leaves.
                    // No shared Nef/DAG, quantization or reduction of rational bit lengths.
                    detached.point(vertex) = {Kernel::FT(CGAL::exact(point.x())), Kernel::FT(CGAL::exact(point.y())),
                                              Kernel::FT(CGAL::exact(point.z()))};
                }
            }
        }
        // Never hold both resource locks; self-copy and opposite-direction copies cannot form a lock cycle.
        std::lock_guard destinationLock(impl_->mutex);
        if (!output)
            output = buildSolid(detached);
        if (!output)
        {
            return {GAGeometryStatus::InvalidGeometry, GAInvalidGeometryHandle, "Invalid detached solid"};
        }
        return {GAGeometryStatus::Success, impl_->publish(std::move(output)), nullptr};
    }
    catch (const std::exception&)
    {
        return {GAGeometryStatus::Failed, GAInvalidGeometryHandle, "Exact resource copy failed"};
    }
}
