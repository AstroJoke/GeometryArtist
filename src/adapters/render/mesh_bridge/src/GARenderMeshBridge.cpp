#include "GARenderMeshBridge.h"

#include "GARenderBatchCache.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <new>
#include <utility>

namespace
{
constexpr std::size_t PositionComponents = 3;
constexpr std::size_t TriangleEdges = 3;
constexpr std::size_t EdgeEndpoints = 2;
constexpr std::size_t ResourcesPerDraw = 2;
struct Position
{
    float components[PositionComponents];
    float normal[PositionComponents];
};
bool finite(const ga::render::Color4f& c)
{
    return std::isfinite(c.r) && std::isfinite(c.g) && std::isfinite(c.b) && std::isfinite(c.a);
}
} // namespace
class GARenderMeshBridge::Impl
{
public:
    explicit Impl(GARenderResourcePolicy& value)
        : resources(value)
    {
    }
    struct Entry
    {
        std::shared_ptr<const ga::render::MeshGeometry> geometry;
        bool wireframe = false;
        bool hasNormals = false;
        GARenderHandle handle = GAInvalidRenderHandle;
        GARenderHandle normals = GAInvalidRenderHandle;
    };
    GARenderResourcePolicy& resources;
    std::map<std::uint64_t, Entry> entries;
    std::vector<GARenderItem> draws;
    ga::render::detail::RenderBatchCache batches;
    std::map<std::uint64_t, std::vector<std::uint64_t>> members;
    GARenderBatchStatistics statistics;
};
GARenderMeshBridge::GARenderMeshBridge(GARenderResourcePolicy& resources)
    : impl_(std::make_unique<Impl>(resources))
{
}
GARenderMeshBridge::~GARenderMeshBridge()
{
    clear();
}
void GARenderMeshBridge::clear() noexcept
{
    for (const auto& [id, entry] : impl_->entries)
    {
        impl_->resources.destroyMesh(entry.handle);
        if (entry.normals != GAInvalidRenderHandle)
            impl_->resources.destroyMesh(entry.normals);
    }
    impl_->entries.clear();
    impl_->draws.clear();
    impl_->batches.clear();
    impl_->members.clear();
    impl_->statistics = {};
}
std::span<const GARenderItem> GARenderMeshBridge::items() const noexcept
{
    return impl_->draws;
}
GARenderBatchStatistics GARenderMeshBridge::batchStatistics() const noexcept
{
    return impl_->statistics;
}
std::span<const std::uint64_t> GARenderMeshBridge::batchMembers(GARenderHandle mesh) const noexcept
{
    for (const auto& [id, members] : impl_->members)
    {
        const auto entry = impl_->entries.find(id);
        if (entry != impl_->entries.end() && entry->second.handle == mesh)
            return members;
    }
    return {};
}
GARenderResult GARenderMeshBridge::synchronize(const ga::render::MeshFrame& frame, GARenderShading defaultShading,
                                               const ga::render::MeshBatchPolicy& batching)
{
    // Stage new resources rather than updating live handles, so later upload failure cannot corrupt the old
    // frame.
    struct Pending
    {
        GARenderResourcePolicy& resources;
        std::vector<GARenderHandle> handles;
        ~Pending()
        {
            for (auto handle : handles)
                resources.destroyMesh(handle);
        }
    } pending{impl_->resources, {}};
    try
    {
        if (defaultShading != GARenderShading::Unlit && defaultShading != GARenderShading::WorldNormalColor &&
            defaultShading != GARenderShading::DirectionalLambert)
            return GARenderResult::InvalidArgument;
        ga::render::validateMeshFrame(frame);
        for (const auto& draw : frame.meshes)
        {
            if (!finite(draw.color) || !std::all_of(draw.model.elements.begin(), draw.model.elements.end(),
                                                    [](float x)
                                                    {
                                                        return std::isfinite(x);
                                                    }))
                return GARenderResult::InvalidArgument;
            const auto& vertices = draw.geometry->lines.empty() ? draw.geometry->triangles : draw.geometry->lines;
            for (const auto& vertex : vertices)
            {
                for (float x : vertex.position)
                    if (!std::isfinite(x))
                        return GARenderResult::InvalidArgument;
                if (draw.showNormals || draw.normalColors || defaultShading != GARenderShading::Unlit)
                    for (float x : vertex.normal)
                        if (!std::isfinite(x))
                            return GARenderResult::InvalidArgument;
            }
        }
        auto batchPlan = impl_->batches.prepare(frame, batching);
        ga::render::validateMeshFrame(batchPlan.frame);
        std::map<std::uint64_t, Impl::Entry> next;
        std::vector<GARenderItem> items;
        if (frame.meshes.size() > items.max_size() / ResourcesPerDraw ||
            frame.meshes.size() > pending.handles.max_size() / ResourcesPerDraw)
            return GARenderResult::OutOfMemory;
        items.reserve(frame.meshes.size() * ResourcesPerDraw);
        pending.handles.reserve(frame.meshes.size() * ResourcesPerDraw);
        for (const auto& draw : batchPlan.frame.meshes)
        {
            const bool lineList = !draw.geometry->lines.empty();
            if (!lineList && draw.geometry->triangles.empty())
                continue;
            const auto shading = lineList ? GARenderShading::Unlit
                                          : (draw.normalColors ? GARenderShading::WorldNormalColor : defaultShading);
            const bool hasNormals = shading != GARenderShading::Unlit;
            GARenderHandle handle = GAInvalidRenderHandle;
            const auto old = impl_->entries.find(draw.id);
            if (old != impl_->entries.end() && old->second.geometry == draw.geometry &&
                old->second.wireframe == draw.wireframe && old->second.hasNormals == hasNormals &&
                impl_->resources.isMeshValid(old->second.handle))
                handle = old->second.handle;
            else
            {
                GAMeshBufferView view;
                std::vector<Position> lines;
                const auto& triangles = draw.geometry->triangles;
                if (lineList)
                {
                    view.vertices = draw.geometry->lines.data();
                    view.vertexCount = draw.geometry->lines.size();
                    view.vertexStride = sizeof(ga::render::MeshVertex);
                    view.primitiveType = GAPrimitiveType::Lines;
                }
                else if (draw.wireframe)
                {
                    if (triangles.size() > lines.max_size() / EdgeEndpoints)
                        return GARenderResult::OutOfMemory;
                    lines.reserve(triangles.size() * EdgeEndpoints);
                    for (std::size_t i = 0; i < triangles.size(); i += ga::render::kTriangleVertices)
                        for (std::size_t edge = 0; edge < TriangleEdges; ++edge)
                            for (std::size_t endpoint = 0; endpoint < EdgeEndpoints; ++endpoint)
                            {
                                Position p{};
                                const auto& v = triangles[i + (edge + endpoint) % TriangleEdges];
                                std::copy_n(v.position, PositionComponents, p.components);
                                std::copy_n(v.normal, PositionComponents, p.normal);
                                lines.push_back(p);
                            }
                    view.vertices = lines.data();
                    view.vertexCount = lines.size();
                    view.vertexStride = sizeof(Position);
                    view.primitiveType = GAPrimitiveType::Lines;
                    view.normalOffset = offsetof(Position, normal);
                }
                else
                {
                    view.vertices = triangles.data();
                    view.vertexCount = triangles.size();
                    view.vertexStride = sizeof(ga::render::MeshVertex);
                    view.normalOffset = offsetof(ga::render::MeshVertex, normal);
                }
                view.hasNormals = hasNormals;
                // Contract consumption completes before return; never lend backend pointers beyond this call.
                handle = impl_->resources.createMesh(view);
                if (handle == GAInvalidRenderHandle)
                    return GARenderResult::BackendError;
                pending.handles.push_back(handle);
            }
            GARenderHandle normals = GAInvalidRenderHandle;
            if (draw.showNormals && !lineList)
            {
                if (old != impl_->entries.end() && old->second.geometry == draw.geometry &&
                    old->second.hasNormals == hasNormals && impl_->resources.isMeshValid(old->second.normals))
                    normals = old->second.normals;
                else
                {
                    // Visualize local-space directions, then apply the same model as the mesh.
                    std::vector<Position> lines;
                    const auto& triangles = draw.geometry->triangles;
                    if (triangles.size() > lines.max_size() / EdgeEndpoints)
                        return GARenderResult::OutOfMemory;
                    lines.reserve(triangles.size() * EdgeEndpoints);
                    for (const auto& vertex : triangles)
                    {
                        Position start{}, end{};
                        std::copy_n(vertex.position, PositionComponents, start.components);
                        const double length =
                            std::hypot(static_cast<double>(vertex.normal[0]), static_cast<double>(vertex.normal[1]),
                                       static_cast<double>(vertex.normal[2]));
                        for (std::size_t axis = 0; axis < PositionComponents; ++axis)
                            end.components[axis] = static_cast<float>(
                                vertex.position[axis] +
                                (length > 0 ? vertex.normal[axis] / length * ga::render::kNormalLength : 0));
                        std::copy_n(vertex.normal, PositionComponents, start.normal);
                        std::copy_n(vertex.normal, PositionComponents, end.normal);
                        lines.push_back(start);
                        lines.push_back(end);
                    }
                    GAMeshBufferView view;
                    view.vertices = lines.data();
                    view.vertexCount = lines.size();
                    view.vertexStride = sizeof(Position);
                    view.primitiveType = GAPrimitiveType::Lines;
                    view.hasNormals = hasNormals;
                    view.normalOffset = offsetof(Position, normal);
                    normals = impl_->resources.createMesh(view);
                    if (normals == GAInvalidRenderHandle)
                        return GARenderResult::BackendError;
                    pending.handles.push_back(normals);
                }
            }
            next.emplace(draw.id, Impl::Entry{draw.geometry, draw.wireframe, hasNormals, handle, normals});
            GARenderItem item;
            item.mesh = handle;
            item.objectId = batchPlan.members.contains(draw.id) ? 0 : draw.id;
            item.shading = shading;
            std::copy(draw.model.elements.begin(), draw.model.elements.end(), item.model.values);
            const auto& c = draw.color;
            item.color[0] = c.r;
            item.color[1] = c.g;
            item.color[2] = c.b;
            item.color[3] = c.a;
            items.push_back(item);
            if (normals != GAInvalidRenderHandle)
            {
                item.mesh = normals;
                items.push_back(item);
            }
        }
        impl_->statistics = {frame.meshes.size(), items.size(), batchPlan.pages.size(), batchPlan.rebuiltPages, pending.handles.size()};
        impl_->batches.commit(batchPlan);
        impl_->members.swap(batchPlan.members);
        impl_->entries.swap(next);
        impl_->draws.swap(items);
        pending.handles.clear();
        for (const auto& [id, entry] : next)
        {
            const auto kept = impl_->entries.find(id);
            if (kept == impl_->entries.end() || kept->second.handle != entry.handle)
                impl_->resources.destroyMesh(entry.handle);
            if (entry.normals != GAInvalidRenderHandle &&
                (kept == impl_->entries.end() || kept->second.normals != entry.normals))
                impl_->resources.destroyMesh(entry.normals);
        }
        return GARenderResult::Success;
    }
    catch (const std::invalid_argument&)
    {
        return GARenderResult::InvalidArgument;
    }
    catch (const std::bad_alloc&)
    {
        return GARenderResult::OutOfMemory;
    }
    catch (...)
    {
        return GARenderResult::BackendError;
    }
}
