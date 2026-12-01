#include "GASpatialDisplayBridge.h"

#include "GASpatialBooleanSession.h"
#include "GASpatialMeshProjection.h"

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
            mesh = gaProjectSpatialMesh(captured.body.geometry);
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
