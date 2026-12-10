#pragma once
#include "GACgalGeometryAdapter.h"
#include "IGASpatialGeometryBackend.h"

#include <mutex>
#include <optional>
#include <string>
#include <utility>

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
// A successful evaluation can prove either convexity or nonconvexity; errors are retryable.
struct ConvexityProof
{
    GAGeometryStatus status = GAGeometryStatus::Failed;
    bool convex = false;
    std::string message;
};
class ConvexityCertificate
{
public:
    template <class Evaluate> ConvexityProof check(Evaluate&& evaluate) const
    {
        std::lock_guard lock(mutex_);
        if (convex_.has_value())
            return {GAGeometryStatus::Success, *convex_, {}};
        auto result = std::forward<Evaluate>(evaluate)();
        if (result.status == GAGeometryStatus::Success)
            convex_ = result.convex;
        return result;
    }

private:
    mutable std::mutex mutex_;
    mutable std::optional<bool> convex_;
};
class Snapshot : public IGASpatialGeometrySnapshot
{
public:
    Snapshot(std::shared_ptr<GACgalGeometryAdapter> owner, GAGeometryHandle value,
             std::optional<ga::spatial_scene::Bounds> enclosure, std::size_t faces);
    ~Snapshot() override;
    std::optional<ga::spatial_scene::Bounds> bounds() const noexcept override;
    std::optional<std::size_t> boundaryFaceCount() const noexcept override
    {
        return faces_;
    }
    GADataHandle exportGeometry(const char* name, GADataStore& destination) const override;
    const std::shared_ptr<GACgalGeometryAdapter> resource;
    const GAGeometryHandle handle;
    // Owned by this immutable geometry version, never keyed by a recyclable handle or tool ID.
    ConvexityCertificate convexity;

private:
    const std::optional<ga::spatial_scene::Bounds> enclosure_;
    const std::size_t faces_;
};
GASpatialGeometry capture(std::shared_ptr<GACgalGeometryAdapter> resource, GAGeometryHandle handle);
} // namespace ga::cgal_spatial
