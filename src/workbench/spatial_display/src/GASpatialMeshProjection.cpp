#include "GASpatialMeshProjection.h"

#include "GADataStore.h"
#include "GAMeshDataObject.h"

#include <cmath>
#include <limits>
#include <stdexcept>
namespace
{
constexpr std::size_t CoordinateCount = 3;
constexpr std::size_t TriangleCorners = ga::render::kTriangleVertices;
} // namespace
std::shared_ptr<const ga::render::MeshGeometry> gaProjectSpatialMesh(const GASpatialGeometry& geometry)
{
    // A temporary store serves the export contract; frames own float buffers, not data handles.
    GADataStore store;
    const auto handle = geometry->exportGeometry("Spatial display", store);
    const auto mesh = std::dynamic_pointer_cast<const GAMeshDataObject>(store.access(handle));
    if (!mesh)
        throw std::runtime_error("Spatial display requires a triangle-mesh export");
    const auto view = mesh->view();
    constexpr std::size_t MaximumVertexStreams = 5; // triangles, edges and normal lines
    constexpr auto MaximumVertices =
        (std::numeric_limits<int>::max)() / (MaximumVertexStreams * sizeof(ga::render::MeshVertex));
    if (view.indexCount % TriangleCorners || view.indexCount > MaximumVertices ||
        (view.indexCount && (!view.positions || !view.indices)))
        throw std::runtime_error("Unsupported spatial display mesh size or topology");
    auto result = std::make_shared<ga::render::MeshGeometry>();
    result->triangles.reserve(view.indexCount);
    for (std::size_t i = 0; i < view.indexCount; i += TriangleCorners)
    {
        std::array<ga::render::MeshVertex, TriangleCorners> triangle{};
        for (std::size_t corner = 0; corner < TriangleCorners; ++corner)
        {
            const auto index = view.indices[i + corner];
            if (index >= view.vertexCount)
                throw std::runtime_error("Invalid spatial display mesh index");
            for (std::size_t axis = 0; axis < CoordinateCount; ++axis)
            {
                const auto coordinate = view.positions[index * CoordinateCount + axis];
                if (!std::isfinite(coordinate) || std::abs(coordinate) > (std::numeric_limits<float>::max)())
                    throw std::runtime_error("Spatial display coordinate exceeds finite float range");
                triangle[corner].position[axis] = static_cast<float>(coordinate);
            }
        }
        // Flat normals follow displayed positions; float-collapsed triangles use zero normals, not kernel
        // edits.
        std::array<double, CoordinateCount> a{}, b{}, normal{};
        for (std::size_t axis = 0; axis < CoordinateCount; ++axis)
        {
            a[axis] = double(triangle[1].position[axis]) - triangle[0].position[axis];
            b[axis] = double(triangle[2].position[axis]) - triangle[0].position[axis];
        }
        normal = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
        const auto length = std::hypot(normal[0], normal[1], normal[2]);
        for (auto& vertex : triangle)
        {
            for (std::size_t axis = 0; axis < CoordinateCount; ++axis)
                vertex.normal[axis] = length > 0 ? static_cast<float>(normal[axis] / length) : 0;
            result->triangles.push_back(vertex);
        }
    }
    return result;
}
ga::render::Matrix4f gaSpatialOperandModel(const ga::coordinates::FrameTransformSnapshot& placement,
                                           ga::coordinates::Vector3 sceneDisplacement)
{
    // Approximate only for display; exact placement remains in the geometry adapter.
    auto pose = placement.approximatePose();
    pose.translation.x += sceneDisplacement.x;
    pose.translation.y += sceneDisplacement.y;
    pose.translation.z += sceneDisplacement.z;
    const auto q = ga::coordinates::normalized(pose.rotation);
    const std::array<double, 16> values{1 - 2 * (q.y * q.y + q.z * q.z),
                                        2 * (q.x * q.y + q.z * q.w),
                                        2 * (q.x * q.z - q.y * q.w),
                                        0,
                                        2 * (q.x * q.y - q.z * q.w),
                                        1 - 2 * (q.x * q.x + q.z * q.z),
                                        2 * (q.y * q.z + q.x * q.w),
                                        0,
                                        2 * (q.x * q.z + q.y * q.w),
                                        2 * (q.y * q.z - q.x * q.w),
                                        1 - 2 * (q.x * q.x + q.y * q.y),
                                        0,
                                        pose.translation.x,
                                        pose.translation.y,
                                        pose.translation.z,
                                        1};
    ga::render::Matrix4f result;
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        if (!std::isfinite(values[i]) || std::abs(values[i]) > (std::numeric_limits<float>::max)())
            throw std::runtime_error("Operand placement exceeds finite display range");
        result.elements[i] = static_cast<float>(values[i]);
    }
    return result;
}
