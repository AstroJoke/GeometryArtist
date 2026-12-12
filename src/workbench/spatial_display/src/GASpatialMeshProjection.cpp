#include "GASpatialMeshProjection.h"
#include "GASpatialPreviewSession.h"

#include "GADataStore.h"
#include "GAMeshDataObject.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>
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
ga::coordinates::FrameTransformSnapshot gaSpatialOperandEndPlacement(GASpatialMotionRequest request)
{
    auto placement = std::move(request.localToScene);
    if (request.operation == GASpatialMotionOperation::ConvexTranslation)
    {
        const ga::coordinates::PoseInputPrecision grid{request.translationDenominator, 0};
        if (const auto& endpoints = request.translationEndpoints)
        {
            // Convert each scene position on its own precision grid before subtracting.
            placement.steps.push_back({{endpoints->from, {}}, true, grid});
            placement.steps.push_back({{endpoints->to, {}}, false, grid});
        }
        else if (request.translation.x != 0 || request.translation.y != 0 || request.translation.z != 0)
            placement.steps.push_back({{request.translation, {}}, false, grid});
    }
    return placement;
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

GASpatialWorkflowView gaProjectToolpath(const GASpatialPoseSequence& sequence, GASpatialPoseSequenceMode mode)
{
    using namespace ga::coordinates;
    auto lines = std::make_shared<ga::render::MeshGeometry>();
    GASpatialWorkflowView view;
    const auto vertex = [&](Vector3 point)
    {
        const std::array<double, 3> coordinates{point.x, point.y, point.z};
        if (!view.bounds)
            view.bounds = ga::spatial_scene::Bounds{coordinates, coordinates};
        ga::render::MeshVertex result{{}, {0, 0, 1}};
        for (std::size_t i = 0; i < coordinates.size(); ++i)
        {
            const double x = coordinates[i];
            if (!std::isfinite(x) || std::abs(x) > std::numeric_limits<float>::max())
                throw std::invalid_argument("Toolpath exceeds display precision");
            result.position[i] = static_cast<float>(x);
            view.bounds->min[i] = std::min(view.bounds->min[i], x);
            view.bounds->max[i] = std::max(view.bounds->max[i], x);
        }
        return result;
    };
    const auto segment = [&](Vector3 a, Vector3 b)
    {
        lines->lines.push_back(vertex(a));
        lines->lines.push_back(vertex(b));
    };
    const auto sourceBounds = sequence.request(0).source->bounds();
    if (!sourceBounds || !sourceBounds->valid())
        throw std::invalid_argument("Cutter has no finite bounds for toolpath display");
    const auto& bounds = *sourceBounds;
    constexpr double AxisFraction = 0.12;
    const double axisLength = AxisFraction * std::hypot(bounds.max[0] - bounds.min[0], bounds.max[1] - bounds.min[1],
                                                         bounds.max[2] - bounds.min[2]);
    Vector3 previous{};
    for (std::size_t i = 0; i < sequence.size(); ++i)
    {
        auto request = sequence.request(i);
        const auto start = request.localToScene.approximatePose();
        if (mode == GASpatialPoseSequenceMode::SampledMotion && i)
            segment(previous, start.translation);
        if (request.operation == GASpatialMotionOperation::ConvexTranslation)
        {
            const auto end = gaSpatialOperandEndPlacement(std::move(request));
            segment(start.translation, end.approximatePose().translation);
        }
        // Local axes mark placements and turns even when adjacent centers coincide.
        segment(start.translation, transformPoint(start, {axisLength * 0.5, 0, 0}));
        segment(start.translation, transformPoint(start, {0, 0, axisLength}));
        previous = start.translation;
    }
    view.frame.meshes.push_back({1, std::move(lines), {}, GASpatialDefaultOperandColor});
    return view;
}
