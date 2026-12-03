#include "GACgalGeometryInternal.h"
#include "GACgalSpatialGeometryAdapter.h"
#include "GACgalSpatialGeometryInternal.h"

#include <exception>
#include <vector>

using namespace ga::cgal_spatial;
// A partial union can be non-manifold until another partition fills the gap.
class GACgalSpatialUnionAccess
{
public:
    static GAGeometryResult combine(GACgalGeometryAdapter& resource, std::span<const GAGeometryHandle> inputs)
    {
        using ga::cgal_geometry::Nef;
        std::lock_guard lock(resource.impl_->mutex);
        std::vector<std::unique_ptr<Nef>> level;
        for (auto handle : inputs)
        {
            level.push_back(std::move(resource.impl_->resources.at(handle)));
            resource.impl_->resources.erase(handle);
        }
        constexpr std::size_t PairSize = 2;
        while (level.size() > 1)
        {
            std::vector<std::unique_ptr<Nef>> next;
            for (std::size_t i = 0; i < level.size(); i += PairSize)
            {
                if (i + 1 == level.size())
                    next.push_back(std::move(level[i]));
                else
                    next.push_back(std::make_unique<Nef>((*level[i] + *level[i + 1]).regularization()));
            }
            level = std::move(next);
        }
        auto result = std::move(level.front());
        if (!result->is_simple() || !result->is_valid() || result->volumes_begin()->mark())
            return {GAGeometryStatus::InvalidGeometry, GAInvalidGeometryHandle,
                    "Complete union is not a valid bounded manifold solid"};
        return {GAGeometryStatus::Success, resource.impl_->publish(std::move(result)), nullptr};
    }
};
GASpatialGeometryResult GACgalSpatialGeometryAdapter::unite(std::span<const GASpatialGeometry> inputs) const
{
    if (inputs.empty())
        return {GAGeometryStatus::InvalidArgument, {}, "Native union requires at least one input"};
    try
    {
        auto resource = std::make_shared<GACgalGeometryAdapter>();
        // The private resource owns the detached inputs until combine consumes them.
        std::vector<GAGeometryHandle> handles;
        handles.reserve(inputs.size());
        for (const auto& input : inputs)
        {
            const auto native = std::dynamic_pointer_cast<const Snapshot>(input);
            if (!native)
                return {GAGeometryStatus::InvalidArgument, {}, "Foreign or null union input"};
            const auto copied = resource->copyGeometryFrom(*native->resource, native->handle);
            if (copied.status != GAGeometryStatus::Success)
                return {copied.status, {}, copied.message ? copied.message : "Union input copy failed"};
            handles.push_back(copied.output);
        }
        const auto result = GACgalSpatialUnionAccess::combine(*resource, handles);
        if (result.status != GAGeometryStatus::Success)
            return {result.status, {}, result.message ? result.message : "Native union failed"};
        return {GAGeometryStatus::Success, capture(resource, result.output), {}};
    }
    catch (const std::exception& error)
    {
        return {GAGeometryStatus::Failed, {}, error.what()};
    }
}
