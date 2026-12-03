#include "GADataStore.h"
#include "GAMeshDataObject.h"
#include "GASpatialDisplayScheduler.h"
#include "GASpatialPreviewSession.h"
#include "GASpatialBooleanSession.h"

#include <atomic>
#include <future>
#include <iostream>
#include <thread>

namespace
{
void require(bool ok, const char* message)
{
    if (!ok)
        throw std::runtime_error(message);
}
struct Gate
{
    std::promise<void> entered, release;
    std::shared_future<void> ready = release.get_future().share();
    std::atomic<bool> notified = false;
    void block()
    {
        if (!notified.exchange(true))
            entered.set_value();
        require(ready.wait_for(std::chrono::seconds(5)) == std::future_status::ready, "Gate timeout");
    }
};
class Shape : public IGASpatialGeometrySnapshot
{
public:
    std::shared_ptr<Gate> gate;
    mutable std::atomic<unsigned> exports = 0;
    bool fail = false;
    std::optional<ga::spatial_scene::Bounds> bounds() const noexcept override
    {
        return ga::spatial_scene::Bounds{{0, 0, 0}, {1, 1, 1}};
    }
    GADataHandle exportGeometry(const char*, GADataStore& store) const override
    {
        ++exports;
        if (gate)
            gate->block();
        if (fail)
            throw std::runtime_error("Export failed");
        const double points[] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
        const std::uint32_t indices[] = {0, 1, 2};
        auto data = std::make_unique<GAMeshDataObject>();
        require(data->setData({points, 3, indices, 3}), "Fixture failed");
        return store.registe(std::move(data));
    }
};
class Backend : public IGASpatialGeometryBackend
{
public:
    std::shared_ptr<Gate> gate;
    std::shared_ptr<Shape> shape = std::make_shared<Shape>();
    mutable std::atomic<unsigned> imports = 0, unions = 0;
    bool failUnion = false;
    GASpatialGeometryResult unite(std::span<const GASpatialGeometry>) const override
    {
        require(std::this_thread::get_id() != owner, "Union ran on owner");
        ++unions;
        if (gate)
            gate->block();
        if (failUnion)
            return {GAGeometryStatus::Failed, {}, "Injected union failure"};
        return {GAGeometryStatus::Success, shape, {}};
    }
    const std::thread::id owner = std::this_thread::get_id();
    GASpatialGeometryResult importGeometry(const GADataObject&) const override
    {
        require(std::this_thread::get_id() != owner, "Import ran on owner");
        ++imports;
        if (gate)
            gate->block();
        return {GAGeometryStatus::Success, shape, {}};
    }
    std::unique_ptr<IGASpatialBooleanWorker> createWorker(const GASpatialGeometry&) const override
    {
        return {};
    }
};
template <class T> void drain(T& value)
{
    while (value.pending())
    {
        value.poll();
        value.wait();
    }
}
void scheduler()
{
    auto backend = std::make_shared<Backend>();
    GASpatialBooleanSession scene(backend);
    GASpatialDisplayScheduler display(scene);
    auto first = std::make_shared<Shape>();
    first->gate = std::make_shared<Gate>();
    const auto id = scene.insert(first);
    display.request();
    display.poll();
    display.poll();
    require(first->gate->entered.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready,
            "No background export");
    scene.erase(id);
    auto latest = std::make_shared<Shape>();
    const auto latestId = scene.insert(latest);
    for (int i = 0; i < 100; ++i)
    {
        display.request();
        display.poll();
    }
    require(latest->exports == 0, "More than one display job in flight");
    first->gate->release.set_value();
    display.wait();
    require(!display.poll() && !display.revision(), "Stale frame was published");
    drain(display);
    require(first->exports == 1 && latest->exports == 1 && display.frame().meshes[0].id == latestId,
            "Dirty state did not coalesce to latest scene");
    for (int i = 0; i < 100; ++i)
        display.request();
    drain(display);
    require(latest->exports == 1 && display.revision() == scene.revision(), "Same revision reexported");
    auto previous = display.frame();
    auto bad = std::make_shared<Shape>();
    bad->fail = true;
    const auto badId = scene.insert(bad);
    display.request();
    drain(display);
    require(!display.error().empty() && bad->exports == 1 &&
                display.frame().meshes[0].geometry == previous.meshes[0].geometry,
            "Failure lost last frame");
    for (int i = 0; i < 10; ++i)
        display.poll();
    require(bad->exports == 1, "Failure retried forever");
    display.request();
    drain(display);
    require(bad->exports == 2, "Explicit retry ignored");
    scene.erase(badId);
    auto held = std::make_shared<Shape>();
    held->gate = std::make_shared<Gate>();
    scene.insert(held);
    display.request();
    display.poll();
    display.poll();
    require(held->gate->entered.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready,
            "Missing held export");
    display.clear();
    held->gate->release.set_value();
    drain(display);
    require(display.frame().meshes.empty(), "Cancelled display republished");
    display.request();
    drain(display);
    require(display.frame().meshes.size() == 2, "Scheduler could not resume after clear");
}
void restoreStock()
{
    auto backend = std::make_shared<Backend>();
    GASpatialPreviewSession preview(backend);
    auto data = std::make_shared<GAMeshDataObject>();
    require(!preview.hasInitialStock() && !preview.restoreInitialStock(), "Restore without a successful load");
    require(preview.load(data, {4}), "Submit precision to a backend without quantization");
    drain(preview);
    require(!preview.error().empty() && backend->imports == 0 && !preview.hasInitialStock(),
            "Unsupported grid silently imported stock");
    require(preview.load(data, {}), "Submit binary64 stock to an existing backend");
    drain(preview);
    auto initial = backend->shape;
    const auto imports = backend->imports.load();
    backend->shape = std::make_shared<Shape>();
    backend->shape->fail = true;
    require(preview.load(data), "Rejected-display replacement fixture");
    drain(preview);
    require(preview.hasInitialStock() && preview.restoreInitialStock(), "Failed replacement lost restore point");
    require(!preview.restoreInitialStock() && !preview.load(data), "Busy restore accepted mutation");
    drain(preview);
    require(preview.error().empty() && backend->imports == imports + 1, "Restore reimported neutral data");
    auto displayed = preview.frame().meshes.front().geometry;
    // Fault injection affects export only; no mutable real native geometry is used by this fixture.
    initial->fail = true;
    require(preview.restoreInitialStock(), "Failing restore request");
    drain(preview);
    require(!preview.error().empty() && preview.frame().meshes.front().geometry == displayed &&
                preview.hasInitialStock(),
            "Failed restore replaced scene or discarded restore point");
    initial->fail = false;
    initial->gate = std::make_shared<Gate>();
    require(preview.restoreInitialStock(), "Gated restore");
    preview.poll();
    preview.poll(); // First poll captures; the next starts private export.
    require(initial->gate->entered.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready,
            "Restore export not background");
    preview.cancel();
    initial->gate->release.set_value();
    drain(preview);
    require(preview.frame().meshes.front().geometry == displayed, "Cancelled restore published a frame");
    initial->gate.reset();
    require(preview.restoreInitialStock(), "Restore recovery");
    drain(preview);
    require(preview.error().empty() && backend->imports == imports + 1, "Restore recovery reimported source");
}
void mergeFailure()
{
    auto backend = std::make_shared<Backend>();
    GASpatialPreviewSession preview(backend);
    require(preview.load(std::make_shared<GAMeshDataObject>()), "Merge mock load");
    drain(preview);
    const auto displayed = preview.frame().meshes.front().geometry;
    const auto imports = backend->imports.load();
    backend->failUnion = true;
    require(preview.mergePartitions(), "Failing merge submission");
    drain(preview);
    require(!preview.error().empty() && preview.frame().meshes.front().geometry == displayed, "Failed union published");
    backend->failUnion = false;
    backend->shape = std::make_shared<Shape>();
    backend->shape->fail = true;
    require(preview.mergePartitions(), "Failing union display submission");
    drain(preview);
    require(!preview.error().empty() && preview.frame().meshes.front().geometry == displayed,
            "Failed merge display replaced scene");
    backend->shape->fail = false;
    backend->gate = std::make_shared<Gate>();
    require(preview.mergePartitions(), "Held union submission");
    preview.poll();
    require(backend->gate->entered.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready,
            "Union did not start on worker");
    preview.cancel();
    backend->gate->release.set_value();
    drain(preview);
    require(preview.frame().meshes.front().geometry == displayed, "Cancelled running union published");
    backend->gate.reset();
    require(preview.mergePartitions(), "Union restart");
    drain(preview);
    require(preview.error().empty() && backend->imports == imports && preview.hasInitialStock(),
            "Union reimported double or lost restore baseline");
    require(preview.restoreInitialStock(), "Union restore fixture");
    drain(preview);
    require(preview.error().empty(), "Union changed restoration source");
}
void previewCancellation()
{
    auto backend = std::make_shared<Backend>();
    GASpatialPreviewSession preview(backend);
    auto data = std::make_shared<GAMeshDataObject>();
    require(preview.load(data), "Load rejected");
    require(!preview.load(data), "Busy load accepted");
    preview.cancel();
    drain(preview);
    require(backend->imports == 0 && preview.frame().meshes.empty(), "Cancelled queued import executed");
    backend->gate = std::make_shared<Gate>();
    require(preview.load(data), "Load retry rejected");
    preview.poll();
    require(backend->gate->entered.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready,
            "Import not background");
    preview.cancel();
    backend->gate->release.set_value();
    drain(preview);
    require(preview.frame().meshes.empty(), "Cancelled import published");
    backend->gate.reset();
    require(preview.load(data), "Restart rejected");
    drain(preview);
    require(preview.frame().meshes.size() == 1 && preview.error().empty(), "Restarted preview missing");
    const auto old = preview.frame().meshes[0].geometry;
    backend->shape = std::make_shared<Shape>();
    backend->shape->fail = true;
    require(preview.load(data), "Failing display load rejected");
    drain(preview);
    require(!preview.error().empty() && preview.frame().meshes[0].geometry == old,
            "Failed replacement display lost previous frame");
    bool wrongThreadRejected = std::async(std::launch::async,
                                          [&]
                                          {
                                              try
                                              {
                                                  preview.load(data);
                                              }
                                              catch (const std::logic_error&)
                                              {
                                                  return true;
                                              }
                                              return false;
                                          })
                                   .get();
    require(wrongThreadRejected, "Preview accepted wrong owner");
}
} // namespace
int main()
{
    try
    {
        scheduler();
        mergeFailure();
        restoreStock();
        previewCancellation();
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
