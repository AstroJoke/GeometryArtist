#include "GASpatialMeshSnapshot.h"

#include "GADataStore.h"
#include "GASpatialSolidExportPreparation.h"
#include "GASpatialBooleanSession.h"

#include <cmath>
#include <limits>
#include <stdexcept>

namespace
{
constexpr std::size_t Coordinates = 3;
constexpr std::size_t TriangleCorners = 3;
} // namespace
GASpatialMeshSnapshot GASpatialMeshSnapshot::capture(const GASpatialBooleanSession& scene)
{
    GASpatialMeshSnapshot result;
    result.revision_ = scene.revision();
    for (auto id : scene.ids())
    {
        auto body = scene.get(id);
        if (!body || !body->geometry)
            throw std::logic_error("Scene changed while capturing mesh");
        result.bodies_.push_back(std::move(body->geometry));
    }
    return result;
}
GASpatialMeshSnapshot GASpatialMeshSnapshot::fromGeometry(GASpatialGeometry geometry)
{
    if (!geometry)
        throw std::invalid_argument("Mesh snapshot requires native geometry");
    GASpatialMeshSnapshot result;
    result.bodies_.push_back(std::move(geometry));
    return result;
}

std::unique_ptr<GAMeshDataObject> GASpatialMeshSnapshot::build(GASpatialMeshSnapshotPolicy policy) const
{
    std::vector<double> points;
    std::vector<std::uint32_t> indices;
    for (const auto& body : bodies_)
    {
        GADataStore store;
        auto placed = place(body);
        if (placed.status != GAGeometryStatus::Success || !placed.geometry)
            throw std::runtime_error(placed.message.empty() ? "Snapshot placement failed" : placed.message);
        const auto handle = placed.geometry->exportGeometry("Spatial result part", store);
        const auto mesh = std::dynamic_pointer_cast<const GAMeshDataObject>(store.access(handle));
        if (!mesh)
            throw std::runtime_error("Spatial result requires a triangle mesh");
        const auto view = mesh->view();
        const auto offset = points.size() / Coordinates;
        constexpr auto MaximumIndex = (std::numeric_limits<std::uint32_t>::max)();
        if (offset > policy.maximumVertices || view.vertexCount > policy.maximumVertices - offset ||
            indices.size() > policy.maximumIndices || view.indexCount > policy.maximumIndices - indices.size() ||
            offset > MaximumIndex || view.vertexCount > MaximumIndex - offset ||
            view.vertexCount > (points.max_size() - points.size()) / Coordinates ||
            view.indexCount > indices.max_size() - indices.size())
            throw std::length_error("Spatial mesh export exceeds its vertex/index budget");
        if (view.indexCount % TriangleCorners || (view.vertexCount && !view.positions) ||
            (view.indexCount && !view.indices))
            throw std::runtime_error("Invalid spatial mesh topology");
        for (std::size_t i = 0; i < view.vertexCount * Coordinates; ++i)
        {
            const auto point = view.positions[i];
            if (!std::isfinite(point))
                throw std::runtime_error("Non-finite spatial mesh coordinate");
            points.push_back(point);
        }
        for (std::size_t i = 0; i < view.indexCount; ++i)
        {
            if (view.indices[i] >= view.vertexCount)
                throw std::runtime_error("Invalid spatial mesh index");
            indices.push_back(static_cast<std::uint32_t>(offset + view.indices[i]));
        }
    }
    auto result = std::make_unique<GAMeshDataObject>("Spatial result");
    if (!result->setData({points.data(), points.size() / Coordinates, indices.data(), indices.size()}))
        throw std::runtime_error("Cannot construct spatial mesh snapshot");
    return result;
}

GASpatialGeometryResult GASpatialMeshSnapshot::unite(const IGASpatialGeometryBackend& backend) const
{
    auto result = backend.unite(bodies_);
    return result.status == GAGeometryStatus::Success && result.geometry ? place(std::move(result.geometry)) : result;
}

std::unique_ptr<GAMeshDataObject> gaBuildSpatialSolidExport(GASpatialGeometry geometry,
                                                           const IGASpatialGeometryBackend& validator,
                                                           GASpatialMeshSnapshotPolicy policy,
                                                           const IGAMeshInputRepairer* repairer,
                                                           const GAMeshInputRepairOptions& options)
{
    auto mesh = GASpatialMeshSnapshot::fromGeometry(std::move(geometry)).build(policy);
    return gaPrepareSpatialSolidExport(std::move(mesh), validator, repairer, options).mesh;
}

std::unique_ptr<GAMeshDataObject> GASpatialMeshSnapshot::buildUnion(const IGASpatialGeometryBackend& backend,
                                                                   GASpatialMeshSnapshotPolicy policy,
                                                                   const IGAMeshInputRepairer* repairer,
                                                                   const GAMeshInputRepairOptions& options) const
{
    auto result = unite(backend);
    if (result.status != GAGeometryStatus::Success || !result.geometry)
        throw std::runtime_error(result.message.empty() ? "Stock union failed" : result.message);
    return gaBuildSpatialSolidExport(std::move(result.geometry), backend, policy, repairer, options);
}

GASpatialMeshSnapshot GASpatialMeshSnapshot::withPlacement(std::shared_ptr<const IGASpatialMotionBackend> backend,
                                                           ga::coordinates::FrameTransformSnapshot placement) const
{
    if (!placement.steps.empty() && !backend)
        throw std::invalid_argument("Snapshot placement requires a motion backend");
    auto result = *this;
    result.placementBackend_ = std::move(backend);
    result.placement_ = std::move(placement);
    return result;
}
GASpatialGeometryResult GASpatialMeshSnapshot::place(GASpatialGeometry geometry) const
{
    if (placement_.steps.empty())
        return {GAGeometryStatus::Success, std::move(geometry), {}};
    GASpatialMotionRequest request;
    request.source = std::move(geometry);
    request.localToScene = placement_;
    return placementBackend_->prepare(request);
}
