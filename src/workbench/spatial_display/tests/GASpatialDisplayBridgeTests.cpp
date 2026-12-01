#include "GADataStore.h"
#include "GAMeshDataObject.h"
#include "GASpatialBooleanSession.h"
#include "GASpatialDisplayBridge.h"
#include "GASpatialMeshSnapshot.h"

#include <atomic>
#include <future>
#include <iostream>
#include <limits>
#include <thread>

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}
template <class F> void throws(F action)
{
    bool failed = false;
    try
    {
        action();
    }
    catch (const std::exception&)
    {
        failed = true;
    }
    require(failed, "Expected exception");
}
class Shape : public IGASpatialGeometrySnapshot
{
public:
    explicit Shape(double low = 0, int mode = 0)
        : low(low)
        , mode(mode)
    {
    }
    double low;
    int mode;
    mutable std::atomic<unsigned> exports = 0;
    std::thread::id owner = std::this_thread::get_id();
    std::optional<ga::spatial_scene::Bounds> bounds() const noexcept override
    {
        return ga::spatial_scene::Bounds{{low, low, low}, {low + 1, low + 1, low + 1}};
    }
    GADataHandle exportGeometry(const char*, GADataStore& store) const override
    {
        require(std::this_thread::get_id() != owner, "Export ran on scene owner");
        ++exports;
        if (mode == 1)
            throw std::runtime_error("Injected export failure");
        if (mode == 2)
            return GAInvalidDataHandle;
        double points[] = {low, low, low, low + 1, low, low, low, low + 1, low};
        if (mode == 3)
            points[0] = std::numeric_limits<double>::infinity();
        if (mode == 4)
            points[0] = std::numeric_limits<double>::max();
        std::uint32_t indices[] = {0, 1, 2};
        auto mesh = std::make_unique<GAMeshDataObject>();
        require(mesh->setData({points, 3, indices, mode == 5 ? 2u : 3u}), "Test mesh invalid");
        return store.registe(std::move(mesh));
    }
};
class Worker : public IGASpatialBooleanWorker
{
public:
    GASpatialGeometryResult difference(const GASpatialGeometry& input) override
    {
        auto output = std::make_shared<Shape>(input->bounds()->min[0]);
        output->owner = std::dynamic_pointer_cast<const Shape>(input)->owner;
        return {GAGeometryStatus::Success, output, {}};
    }
};
class Backend : public IGASpatialGeometryBackend
{
public:
    GASpatialGeometryResult importGeometry(const GADataObject&) const override
    {
        return {};
    }
    std::unique_ptr<IGASpatialBooleanWorker> createWorker(const GASpatialGeometry&) const override
    {
        return std::make_unique<Worker>();
    }
};
GASpatialDisplayResult prepare(const GASpatialDisplayRequest& request)
{
    return std::async(std::launch::async,
                      [request]
                      {
                          return GASpatialDisplayBridge::prepare(request);
                      })
        .get();
}
void drain(GASpatialBooleanSession& scene)
{
    while (scene.pending())
    {
        scene.poll();
        scene.wait();
    }
}
void incremental()
{
    GASpatialBooleanSession scene(std::make_shared<Backend>());
    GASpatialDisplayBridge bridge(scene);
    auto a = std::make_shared<Shape>(), b = std::make_shared<Shape>(3);
    const auto aId = scene.insert(a), bId = scene.insert(b);
    auto request = bridge.capture();
    require(!a->exports && !b->exports, "Capture exported geometry");
    require(bridge.publish(prepare(request)), "Initial publish failed");
    const auto first = bridge.frame();
    require(first.meshes.size() == 2 && bridge.statistics().exported == 2, "Initial frame missing");
    require(first.meshes[0].id == aId && first.meshes[1].id == bId, "Spatial IDs changed");
    require(first.meshes[0].geometry->triangles[0].normal[2] == 1, "Flat normal wrong");
    require(first.meshes[0].batchGroup == aId, "Root locality group missing");
    require(bridge.publish(prepare(bridge.capture())), "Repeat capture failed");
    require(a->exports == 1 && b->exports == 1 && bridge.statistics().reused == 2, "Unchanged geometry reexported");
    auto cameraFrame = bridge.frame();
    cameraFrame.viewProjection.elements[0] = 2;
    cameraFrame.meshes[0].color.r = 0;
    require(cameraFrame.meshes[0].geometry == first.meshes[0].geometry, "Camera copied geometry");
    require(bridge.frame().meshes[0].color.r == 1, "Presentation values alias published frame");
    auto captured = bridge.capture();
    require(scene.submitDifference(std::make_shared<Shape>(), [](const auto&) {}).has_value(), "Submit failed");
    drain(scene);
    require(!bridge.publish(prepare(captured)), "Stale revision accepted");
    require(bridge.frame().meshes[0].geometry == first.meshes[0].geometry, "Stale publish replaced frame");
    require(bridge.publish(prepare(bridge.capture())), "Changed geometry failed");
    auto changed = bridge.frame();
    require(changed.meshes[0].id == aId && changed.meshes[0].geometry != first.meshes[0].geometry,
            "Changed resource not replaced");
    require(changed.meshes[1].geometry == first.meshes[1].geometry && bridge.statistics().exported == 1 &&
                bridge.statistics().reused == 1,
            "Unrelated mesh invalidated");
    require(scene.erase(aId), "Erase failed");
    require(bridge.publish(prepare(bridge.capture())), "Removal publish failed");
    require(bridge.statistics().removed == 1 && bridge.frame().meshes.size() == 1 && b->exports == 1,
            "Deletion rebuilt survivor");
    require(first.meshes[0].geometry->triangles.size() == 3, "Old frame lost lifetime");
    scene.clear();
    require(bridge.publish(prepare(bridge.capture())), "Clear publish failed");
    require(bridge.frame().meshes.empty() && bridge.statistics().removed == 1, "Cleared scene retained meshes");
}
void rejectionAndFailures()
{
    GASpatialBooleanSession scene(std::make_shared<Backend>());
    GASpatialDisplayBridge bridge(scene), other(scene);
    scene.insert(std::make_shared<Shape>());
    auto old = bridge.capture(), latest = bridge.capture();
    require(!bridge.publish(prepare(old)), "Superseded request accepted");
    const auto ready = prepare(latest);
    require(!other.publish(ready), "Foreign result accepted");
    require(bridge.publish(ready) && !bridge.publish(ready), "Repeat result accepted");
    auto before = bridge.frame();
    for (int mode = 1; mode <= 5; ++mode)
    {
        const auto id = scene.insert(std::make_shared<Shape>(3, mode));
        throws(
            [&]
            {
                prepare(bridge.capture());
            });
        require(bridge.frame().meshes[0].geometry == before.meshes[0].geometry && bridge.frame().meshes.size() == 1,
                "Failed export partially published");
        scene.erase(id);
    }
    auto pending = bridge.capture();
    bridge.clear();
    require(!bridge.publish(prepare(pending)) && bridge.frame().meshes.empty() && !bridge.revision(),
            "Clear retained pending work");
    throws(
        []
        {
            GASpatialDisplayBridge::prepare({});
        });
    require(!bridge.publish({}), "Empty result accepted");
    std::async(std::launch::async,
               [&]
               {
                   throws(
                       [&]
                       {
                           bridge.capture();
                       });
                   throws(
                       [&]
                       {
                           bridge.frame();
                       });
                   throws(
                       [&]
                       {
                           bridge.publish(ready);
                       });
               })
        .get();
}
void meshSnapshots()
{
    GASpatialMeshSnapshot captured;
    std::weak_ptr<const IGASpatialGeometrySnapshot> weak;
    constexpr double Precise = 1.0 + 0x1p-40;
    {
        GASpatialBooleanSession scene(std::make_shared<Backend>());
        auto shape = std::make_shared<Shape>(Precise);
        weak = shape;
        scene.insert(shape);
        scene.insert(std::make_shared<Shape>(3));
        captured = GASpatialMeshSnapshot::capture(scene);
        require(captured.bodyCount() == 2 && captured.revision() == scene.revision(), "Capture metadata");
        require(!shape->exports, "Capture eagerly exported");
        scene.clear();
    }
    require(!weak.expired(), "Snapshot lost native lifetime");
    auto mesh = std::async(std::launch::async,
                           [captured]
                           {
                               return captured.build();
                           })
                    .get();
    const auto view = mesh->view();
    require(view.vertexCount == 6 && view.indexCount == 6, "Partition concatenation changed topology");
    require(view.positions[0] == Precise && view.indices[3] == 3 && view.indices[5] == 5,
            "Export rounded to float or failed to offset indices");
    std::async(std::launch::async,
               [captured]
               {
                   throws(
                       [&]
                       {
                           (void)captured.build({5, 6});
                       });
                   throws(
                       [&]
                       {
                           (void)captured.build({6, 5});
                       });
               })
        .get();
    captured = {};
    require(weak.expired() && mesh->view().positions[0] == Precise, "Neutral output retained native geometry");
    require(GASpatialMeshSnapshot{}.build()->empty(), "Empty result cannot be represented");
    for (int mode : {1, 2, 3, 5})
    {
        GASpatialBooleanSession scene(std::make_shared<Backend>());
        scene.insert(std::make_shared<Shape>(0, mode));
        auto invalid = GASpatialMeshSnapshot::capture(scene);
        std::async(std::launch::async,
                   [invalid]
                   {
                       throws(
                           [&]
                           {
                               (void)invalid.build();
                           });
                   })
            .get();
    }
}
void detachedLifetime()
{
    GASpatialDisplayRequest request;
    std::weak_ptr<const IGASpatialGeometrySnapshot> weak;
    {
        GASpatialBooleanSession scene(std::make_shared<Backend>());
        GASpatialDisplayBridge bridge(scene);
        auto shape = std::make_shared<Shape>();
        weak = shape;
        scene.insert(shape);
        request = bridge.capture();
    }
    require(!weak.expired(), "Request failed to retain native snapshot");
    auto result = prepare(request);
    request = {};
    require(weak.expired(), "Display result retained exact geometry");
}
} // namespace
int main()
{
    try
    {
        incremental();
        rejectionAndFailures();
        detachedLifetime();
        meshSnapshots();
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
