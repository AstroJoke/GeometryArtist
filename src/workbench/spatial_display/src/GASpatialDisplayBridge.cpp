#include "GASpatialDisplayBridge.h"

#include "GASpatialBooleanSession.h"
#include "GADataStore.h"
#include "GAMeshDataObject.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#include <thread>

namespace
{
using Id = ga::spatial_scene::ObjectId;
struct DisplayOwnerTag
{
};
struct DisplayEntry
{
    std::weak_ptr<const IGASpatialGeometrySnapshot> source;
    std::shared_ptr<const ga::render::MeshGeometry> mesh;
};
struct CapturedBody
{
    GASpatialBody body;
    ga::spatial_scene::OctreeCell cell;
};

constexpr std::size_t CoordinateCount = 3;
constexpr std::size_t TriangleCorners = ga::render::kTriangleVertices;

std::shared_ptr<const ga::render::MeshGeometry> projectMesh(const GASpatialGeometry& geometry)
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
} // namespace

struct GASpatialDisplayResult::State
{
    std::shared_ptr<const DisplayOwnerTag> owner;
    std::uint64_t ticket = 0, revision = 0;
    std::map<Id, DisplayEntry> entries;
    ga::render::MeshFrame frame;
    GASpatialDisplayStatistics statistics;
};
struct GASpatialDisplayRequest::State
{
    std::shared_ptr<const DisplayOwnerTag> owner;
    std::uint64_t ticket = 0, revision = 0;
    std::vector<CapturedBody> bodies;
    std::shared_ptr<const GASpatialDisplayResult::State> previous;
};
class GASpatialDisplayBridge::Impl
{
public:
    explicit Impl(const GASpatialBooleanSession& value)
        : scene(value)
    {
    }
    const GASpatialBooleanSession& scene;
    const std::thread::id thread = std::this_thread::get_id();
    const std::shared_ptr<const DisplayOwnerTag> identity = std::make_shared<const DisplayOwnerTag>();
    std::uint64_t ticket = 0;
    std::shared_ptr<const GASpatialDisplayResult::State> current;
    void check() const
    {
        if (thread != std::this_thread::get_id())
            throw std::logic_error("Spatial display bridge belongs to its owner thread");
    }
    std::uint64_t next() const
    {
        if (ticket == (std::numeric_limits<std::uint64_t>::max)())
            throw std::overflow_error("Spatial display request IDs exhausted");
        return ticket + 1;
    }
};
GASpatialDisplayBridge::GASpatialDisplayBridge(const GASpatialBooleanSession& scene)
    : impl_(std::make_unique<Impl>(scene))
{
}
GASpatialDisplayBridge::~GASpatialDisplayBridge() = default;
GASpatialDisplayRequest GASpatialDisplayBridge::capture()
{
    impl_->check();
    auto state = std::make_shared<GASpatialDisplayRequest::State>();
    state->owner = impl_->identity;
    state->ticket = impl_->next();
    state->revision = impl_->scene.revision();
    state->previous = impl_->current;
    for (auto id : impl_->scene.ids())
    {
        auto body = impl_->scene.get(id);
        auto cell = impl_->scene.cell(id);
        if (!body || !cell)
            throw std::logic_error("Spatial scene changed while capturing display");
        state->bodies.push_back({std::move(*body), std::move(*cell)});
    }
    // Root/path order supports bounded locality batches without changing spatial IDs or tree topology.
    std::sort(state->bodies.begin(), state->bodies.end(),
              [](const auto& a, const auto& b)
              {
                  if (a.cell.root != b.cell.root)
                      return a.cell.root < b.cell.root;
                  return a.cell.path < b.cell.path;
              });
    impl_->ticket = state->ticket;
    GASpatialDisplayRequest result;
    result.state_ = std::move(state);
    return result;
}
GASpatialDisplayResult GASpatialDisplayBridge::prepare(const GASpatialDisplayRequest& request)
{
    if (!request.state_)
        throw std::invalid_argument("Missing spatial display request");
    const auto began = std::chrono::steady_clock::now();
    const auto& input = *request.state_;
    auto output = std::make_shared<GASpatialDisplayResult::State>();
    output->owner = input.owner;
    output->ticket = input.ticket;
    output->revision = input.revision;
    for (const auto& captured : input.bodies)
    {
        const auto id = captured.body.object.id;
        std::shared_ptr<const ga::render::MeshGeometry> mesh;
        if (input.previous)
        {
            const auto it = input.previous->entries.find(id);
            if (it != input.previous->entries.end() && it->second.source.lock() == captured.body.geometry)
                mesh = it->second.mesh;
        }
        if (mesh)
            ++output->statistics.reused;
        else
        {
            mesh = projectMesh(captured.body.geometry);
            ++output->statistics.exported;
        }
        output->statistics.vertices += mesh->triangles.size();
        output->entries.emplace(id, DisplayEntry{captured.body.geometry, mesh});
        ga::render::MeshDraw draw;
        draw.id = id;
        draw.geometry = std::move(mesh);
        draw.batchGroup = captured.cell.root;
        output->frame.meshes.push_back(std::move(draw));
    }
    if (input.previous)
        for (const auto& [id, entry] : input.previous->entries)
            if (!output->entries.contains(id))
                ++output->statistics.removed;
    ga::render::validateMeshFrame(output->frame);
    output->statistics.preparationMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    GASpatialDisplayResult result;
    result.state_ = std::move(output);
    return result;
}
bool GASpatialDisplayBridge::publish(const GASpatialDisplayResult& result)
{
    impl_->check();
    const auto& state = result.state_;
    if (!state || state->owner != impl_->identity || state->ticket != impl_->ticket ||
        state->revision != impl_->scene.revision() || (impl_->current && impl_->current->ticket == state->ticket))
        return false;
    impl_->current = state;
    return true;
}
ga::render::MeshFrame GASpatialDisplayBridge::frame() const
{
    impl_->check();
    return impl_->current ? impl_->current->frame : ga::render::MeshFrame{};
}
std::optional<std::uint64_t> GASpatialDisplayBridge::revision() const
{
    impl_->check();
    return impl_->current ? std::optional(impl_->current->revision) : std::nullopt;
}
GASpatialDisplayStatistics GASpatialDisplayBridge::statistics() const
{
    impl_->check();
    return impl_->current ? impl_->current->statistics : GASpatialDisplayStatistics{};
}
void GASpatialDisplayBridge::clear()
{
    impl_->check();
    impl_->ticket = impl_->next();
    impl_->current.reset();
}
