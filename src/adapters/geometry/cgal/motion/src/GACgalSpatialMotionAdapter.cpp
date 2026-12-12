#include "GACgalSpatialMotionAdapter.h"

#include "GACgalCoordinateAdapter.h"
#include "GACgalCoordinateInternal.h"
#include "GACgalInputPrecision.h"
#include "GACgalSpatialGeometryInternal.h"

#include <CGAL/convex_hull_3.h>
#include <CGAL/number_utils.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

// Private CGAL bridge: the caller has already proved source convexity.
class GACgalSpatialMotionAccess
{
public:
    static GAGeometryResult endpointHull(GACgalGeometryAdapter& resource, GAGeometryHandle source,
                                         const ga::cgal_coordinates::Affine& begin,
                                         const ga::cgal_coordinates::Affine& end)
    {
        using namespace ga::cgal_geometry;
        std::lock_guard lock(resource.impl_->mutex);
        const auto found = resource.impl_->resources.find(source);
        if (found == resource.impl_->resources.end())
            return {GAGeometryStatus::InvalidArgument, GAInvalidGeometryHandle, "Invalid sweep source"};
        std::vector<Kernel::Point_3> points;
        constexpr std::size_t EndpointCount = 2;
        points.reserve(EndpointCount * found->second->number_of_vertices());
        for (auto vertex = found->second->vertices_begin(); vertex != found->second->vertices_end(); ++vertex)
        {
            // Transform exact points, never Nef topology or rounded interchange coordinates.
            points.push_back(begin.transform(vertex->point()));
            points.push_back(end.transform(vertex->point()));
        }
        if (points.empty())
            return {GAGeometryStatus::Success, resource.impl_->publish(std::make_unique<Nef>()), nullptr};

        Mesh hull;
        CGAL::convex_hull_3(points.begin(), points.end(), hull);
        auto result = buildSolid(hull);
        if (!result || result->is_empty())
            return {GAGeometryStatus::InvalidGeometry, GAInvalidGeometryHandle, "Invalid endpoint hull"};
        return {GAGeometryStatus::Success, resource.impl_->publish(std::move(result)), nullptr};
    }
};

namespace
{
using namespace ga::cgal_spatial;
using namespace ga::cgal_geometry;
void validate(const GASpatialMotionRequest& request)
{
    const auto& t = request.translation;
    if (!request.source || !std::isfinite(t.x) || !std::isfinite(t.y) || !std::isfinite(t.z))
        throw std::invalid_argument("Invalid motion input");
    if (request.operation != GASpatialMotionOperation::Placement &&
        request.operation != GASpatialMotionOperation::ConvexTranslation)
        throw std::invalid_argument("Unknown motion operation");
    if (request.operation == GASpatialMotionOperation::Placement && (t.x != 0 || t.y != 0 || t.z != 0))
        throw std::invalid_argument("Placement cannot ignore displacement");
    if (request.translationEndpoints)
    {
        if (request.operation != GASpatialMotionOperation::ConvexTranslation || t.x != 0 || t.y != 0 || t.z != 0)
            throw std::invalid_argument("Endpoint sweep requires ConvexTranslation and zero displacement");
        for (const auto& endpoint : {request.translationEndpoints->from, request.translationEndpoints->to})
            if (!std::isfinite(endpoint.x) || !std::isfinite(endpoint.y) || !std::isfinite(endpoint.z))
                throw std::invalid_argument("Non-finite translation endpoint");
    }
}
Kernel::Vector_3 exactDisplacement(const GASpatialMotionRequest& request)
{
    const auto vector = [&](const ga::coordinates::Vector3& p)
    {
        using ga::cgal_precision::inputNumber;
        return Kernel::Vector_3(inputNumber<Kernel::FT>(p.x, request.translationDenominator),
                                inputNumber<Kernel::FT>(p.y, request.translationDenominator),
                                inputNumber<Kernel::FT>(p.z, request.translationDenominator));
    };
    if (request.translationEndpoints)
    {
        const auto& a = request.translationEndpoints->from;
        const auto& b = request.translationEndpoints->to;
        // Convert first, subtract second: double subtraction would lose small endpoint offsets.
        return vector(b) - vector(a);
    }
    return vector(request.translation);
}
GASpatialGeometryResult failure(const GAGeometryResult& result)
{
    return {result.status, {}, result.message ? result.message : "Motion geometry construction failed"};
}
void include(ga::spatial_scene::Bounds& bounds, const Kernel::Point_3& point)
{
    const std::pair<double, double> intervals[] = {CGAL::to_interval(CGAL::exact(point.x())),
                                                   CGAL::to_interval(CGAL::exact(point.y())),
                                                   CGAL::to_interval(CGAL::exact(point.z()))};
    for (int axis = 0; axis < ga::spatial_scene::topology::kAxisCount; ++axis)
    {
        bounds.min[axis] = std::min(bounds.min[axis], intervals[axis].first);
        bounds.max[axis] = std::max(bounds.max[axis], intervals[axis].second);
    }
}
} // namespace
std::optional<ga::spatial_scene::Bounds>
GACgalSpatialMotionAdapter::enclose(const GASpatialMotionRequest& request) const
{
    validate(request);
    if (!std::dynamic_pointer_cast<const Snapshot>(request.source))
        throw std::invalid_argument("Foreign motion snapshot");
    const auto transform = ga::cgal_coordinates::exactSnapshot(request.localToScene);
    const auto output = ga::cgal_coordinates::exactSnapshot(request.outputFromScene);
    const auto local = request.source->bounds();
    if (!local)
        return std::nullopt;
    constexpr double Infinity = std::numeric_limits<double>::infinity();
    ga::spatial_scene::Bounds result{{Infinity, Infinity, Infinity}, {-Infinity, -Infinity, -Infinity}};
    const auto translation = exactDisplacement(request);
    // Eight corners enclose an affine box; both endpoint enclosures cover a translation sweep.
    for (unsigned char corner = 0; corner < ga::spatial_scene::topology::kChildCount; ++corner)
    {
        std::array<double, ga::spatial_scene::topology::kAxisCount> xyz;
        for (int axis = 0; axis < ga::spatial_scene::topology::kAxisCount; ++axis)
            xyz[axis] = corner & ga::spatial_scene::topology::highSideMask(axis) ? local->max[axis] : local->min[axis];
        const auto point = transform.transform(Kernel::Point_3(xyz[0], xyz[1], xyz[2]));
        include(result, output.transform(point));
        include(result, output.transform(point + translation));
    }
    if (!result.valid())
        throw std::invalid_argument("Motion has no finite enclosure");
    return result;
}
GASpatialGeometryResult GACgalSpatialMotionAdapter::prepare(const GASpatialMotionRequest& request) const
{
    try
    {
        validate(request);
        const auto source = std::dynamic_pointer_cast<const Snapshot>(request.source);
        if (!source)
            return {GAGeometryStatus::InvalidArgument, {}, "Foreign motion snapshot"};
        auto resource = std::make_shared<GACgalGeometryAdapter>();
        const auto copy = resource->copyGeometryFrom(*source->resource, source->handle);
        if (copy.status != GAGeometryStatus::Success)
            return failure(copy);
        HandleGuard input(*resource, copy.output);
        auto beginPath = request.localToScene;
        beginPath.steps.insert(beginPath.steps.end(), request.outputFromScene.steps.begin(),
                               request.outputFromScene.steps.end());
        if (request.operation == GASpatialMotionOperation::Placement || exactDisplacement(request) == CGAL::NULL_VECTOR)
        {
            GACgalCoordinateAdapter placement(*resource);
            const auto begin = placement.createPlaced(copy.output, beginPath);
            if (begin.status != GAGeometryStatus::Success)
                return failure(begin);
            return {GAGeometryStatus::Success, capture(resource, begin.output), {}};
        }
        // Validate/compose the same captured path before the convexity proof, without a placed Nef.
        const auto beginTransform = ga::cgal_coordinates::exactSnapshot(beginPath);
        // Cache only the source-local proof; coordinate paths and sweep outputs remain request-specific.
        const auto proof = source->convexity.check(
            [&]() -> ConvexityProof
            {
                const auto hull = resource->computeHull(&copy.output, 1);
                if (hull.status != GAGeometryStatus::Success)
                    return {hull.status, false, hull.message ? hull.message : "Convexity hull failed"};
                HandleGuard hullGuard(*resource, hull.output);
                const auto gap = resource->apply(GABooleanOperation::Difference, hull.output, copy.output);
                if (gap.status != GAGeometryStatus::Success)
                    return {gap.status, false, gap.message ? gap.message : "Convexity difference failed"};
                const auto gapSnapshot = capture(resource, gap.output);
                return {GAGeometryStatus::Success, !gapSnapshot->bounds(), {}};
            });
        if (proof.status != GAGeometryStatus::Success)
            return {proof.status, {}, proof.message};
        if (!proof.convex)
            return {GAGeometryStatus::Unsupported, {}, "Translation hull requires convex geometry"};

        auto endPath = request.localToScene;
        if (request.translationEndpoints)
        {
            // Keep subtraction as two exact coordinate edges, never a rounded double vector.
            endPath.steps.push_back(
                {{request.translationEndpoints->from, {}}, true, {request.translationDenominator, 0}});
            endPath.steps.push_back(
                {{request.translationEndpoints->to, {}}, false, {request.translationDenominator, 0}});
        }
        else
            endPath.steps.push_back({{request.translation, {}}, false, {request.translationDenominator, 0}});
        endPath.steps.insert(endPath.steps.end(), request.outputFromScene.steps.begin(),
                             request.outputFromScene.steps.end());
        const auto endTransform = ga::cgal_coordinates::exactSnapshot(endPath);
        const auto swept =
            GACgalSpatialMotionAccess::endpointHull(*resource, copy.output, beginTransform, endTransform);
        if (swept.status != GAGeometryStatus::Success)
            return failure(swept);
        return {GAGeometryStatus::Success, capture(resource, swept.output), {}};
    }
    catch (const std::invalid_argument& error)
    {
        return {GAGeometryStatus::InvalidArgument, {}, error.what()};
    }
    catch (const std::exception& error)
    {
        return {GAGeometryStatus::Failed, {}, error.what()};
    }
}
