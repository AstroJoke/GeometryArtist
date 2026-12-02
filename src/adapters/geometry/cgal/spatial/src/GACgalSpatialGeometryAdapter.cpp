#include "GACgalSpatialGeometryAdapter.h"

#include "GACgalGeometryInternal.h"
#include "GACgalSpatialGeometryInternal.h"

#include <CGAL/number_utils.h>
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

class GACgalSpatialGeometryAccess
{
public:
    static std::size_t faces(const GACgalGeometryAdapter& resource, GAGeometryHandle handle)
    {
        std::lock_guard lock(resource.impl_->mutex);
        constexpr std::size_t HalfFacetsPerFace = 2;
        return resource.impl_->resources.at(handle)->number_of_halffacets() / HalfFacetsPerFace;
    }
    static std::optional<ga::spatial_scene::Bounds> bounds(const GACgalGeometryAdapter& resource,
                                                           GAGeometryHandle handle)
    {
        std::lock_guard lock(resource.impl_->mutex);
        const auto& solid = *resource.impl_->resources.at(handle);
        if (solid.is_empty())
            return std::nullopt;
        constexpr double Infinity = std::numeric_limits<double>::infinity();
        ga::spatial_scene::Bounds result{{Infinity, Infinity, Infinity}, {-Infinity, -Infinity, -Infinity}};
        for (auto vertex = solid.vertices_begin(); vertex != solid.vertices_end(); ++vertex)
        {
            const auto& point = vertex->point();
            // Enclose exact coordinates by intervals, never nearest-double culling bounds.
            const std::pair<double, double> intervals[] = {CGAL::to_interval(CGAL::exact(point.x())),
                                                           CGAL::to_interval(CGAL::exact(point.y())),
                                                           CGAL::to_interval(CGAL::exact(point.z()))};
            for (int axis = 0; axis < ga::spatial_scene::topology::kAxisCount; ++axis)
            {
                result.min[axis] = std::min(result.min[axis], intervals[axis].first);
                result.max[axis] = std::max(result.max[axis], intervals[axis].second);
            }
        }
        if (!result.valid())
            throw std::runtime_error("Native solid has no finite enclosure");
        return result;
    }
};
namespace ga::cgal_spatial
{
Snapshot::Snapshot(std::shared_ptr<GACgalGeometryAdapter> owner, GAGeometryHandle value,
                   std::optional<ga::spatial_scene::Bounds> enclosure, std::size_t faces)
    : resource(std::move(owner))
    , handle(value)
    , enclosure_(enclosure)
    , faces_(faces)
{
}
Snapshot::~Snapshot()
{
    resource->releaseGeometry(handle);
}
std::optional<ga::spatial_scene::Bounds> Snapshot::bounds() const noexcept
{
    return enclosure_;
}
GADataHandle Snapshot::exportGeometry(const char* name, GADataStore& destination) const
{
    return resource->exportGeometry(handle, name, destination);
}
GASpatialGeometry capture(std::shared_ptr<GACgalGeometryAdapter> resource, GAGeometryHandle handle)
{
    HandleGuard guard{*resource, handle};
    auto bounds = GACgalSpatialGeometryAccess::bounds(*resource, handle);
    auto result =
        std::make_shared<Snapshot>(resource, handle, bounds, GACgalSpatialGeometryAccess::faces(*resource, handle));
    guard.handle = GAInvalidGeometryHandle;
    return result;
}
} // namespace ga::cgal_spatial
using namespace ga::cgal_spatial;
namespace
{
class Worker : public IGASpatialBooleanWorker
{
public:
    explicit Worker(const Snapshot& operand)
        : resource_(std::make_shared<GACgalGeometryAdapter>())
    {
        const auto copied = resource_->copyGeometryFrom(*operand.resource, operand.handle);
        if (copied.status != GAGeometryStatus::Success)
            throw std::runtime_error("Could not prepare private right operand");
        operand_ = copied.output;
    }
    ~Worker() override
    {
        resource_->releaseGeometry(operand_);
    }
    GASpatialGeometryResult difference(const GASpatialGeometry& input) override
    {
        const auto native = std::dynamic_pointer_cast<const Snapshot>(input);
        if (!native)
            return {GAGeometryStatus::InvalidArgument, {}, "Foreign geometry snapshot"};
        // Copy the right operand once per worker; detach each left input into private native topology.
        // Results retain native ownership without double export/reimport on publication.
        const auto copied = resource_->copyGeometryFrom(*native->resource, native->handle);
        if (copied.status != GAGeometryStatus::Success)
            return {copied.status, {}, copied.message ? copied.message : "Input copy failed"};
        HandleGuard inputGuard{*resource_, copied.output};
        const auto result = resource_->apply(GABooleanOperation::Difference, copied.output, operand_);
        if (result.status != GAGeometryStatus::Success)
            return {result.status, {}, result.message ? result.message : "Difference failed"};
        return {GAGeometryStatus::Success, capture(resource_, result.output), {}};
    }

private:
    std::shared_ptr<GACgalGeometryAdapter> resource_;
    GAGeometryHandle operand_ = GAInvalidGeometryHandle;
};
} // namespace
GASpatialGeometryResult GACgalSpatialGeometryAdapter::importGeometry(const GADataObject& source) const
{
    return importGeometry(source, policy_);
}

GASpatialGeometryResult GACgalSpatialGeometryAdapter::importGeometry(const GADataObject& source,
                                                                     GAGeometryInputPrecision precision) const
{
    try
    {
        auto resource = std::make_shared<GACgalGeometryAdapter>(precision);
        const auto handle = resource->importGeometry(source);
        if (handle == GAInvalidGeometryHandle)
            return {GAGeometryStatus::InvalidGeometry, {}, "Import failed"};
        return {GAGeometryStatus::Success, capture(std::move(resource), handle), {}};
    }
    catch (const std::exception& error)
    {
        return {GAGeometryStatus::Failed, {}, error.what()};
    }
}
std::unique_ptr<IGASpatialBooleanWorker>
GACgalSpatialGeometryAdapter::createWorker(const GASpatialGeometry& operand) const
{
    const auto native = std::dynamic_pointer_cast<const Snapshot>(operand);
    if (!native)
        throw std::invalid_argument("Foreign geometry snapshot");
    return std::make_unique<Worker>(*native);
}
