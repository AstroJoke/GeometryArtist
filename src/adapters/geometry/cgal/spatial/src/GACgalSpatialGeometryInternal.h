#pragma once
#include "GACgalGeometryAdapter.h"
#include "IGASpatialGeometryBackend.h"

namespace ga::cgal_spatial
{
struct HandleGuard
{
    GACgalGeometryAdapter& resource;
    GAGeometryHandle handle;
    ~HandleGuard()
    {
        resource.releaseGeometry(handle);
    }
    HandleGuard(const HandleGuard&) = delete;
    HandleGuard& operator=(const HandleGuard&) = delete;
    HandleGuard(GACgalGeometryAdapter& owner, GAGeometryHandle value)
        : resource(owner)
        , handle(value)
    {
    }
};
class Snapshot : public IGASpatialGeometrySnapshot
{
public:
    Snapshot(std::shared_ptr<GACgalGeometryAdapter> owner, GAGeometryHandle value,
             std::optional<ga::spatial_scene::Bounds> enclosure);
    ~Snapshot() override;
    std::optional<ga::spatial_scene::Bounds> bounds() const noexcept override;
    GADataHandle exportGeometry(const char* name, GADataStore& destination) const override;
    const std::shared_ptr<GACgalGeometryAdapter> resource;
    const GAGeometryHandle handle;

private:
    const std::optional<ga::spatial_scene::Bounds> enclosure_;
};
GASpatialGeometry capture(std::shared_ptr<GACgalGeometryAdapter> resource, GAGeometryHandle handle);
} // namespace ga::cgal_spatial
