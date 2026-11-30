#include "GACgalGeometryTestMeshes.h"
#include "GACgalSpatialGeometryAdapter.h"
#include "GASpatialBooleanSession.h"
#include "GASpatialDisplayBridge.h"
#include "GASpatialPreviewSession.h"

#include <future>
#include <iostream>
#include <limits>
#include <map>

using namespace ga::cgal_test;
namespace
{
GASpatialGeometry box(const GACgalSpatialGeometryAdapter& backend, double lo, double hi)
{
    auto result = backend.importGeometry(*cube(lo, hi));
    require(result.status == GAGeometryStatus::Success, "Import failed");
    return result.geometry;
}
void drain(GASpatialBooleanSession& scene)
{
    while (scene.pending())
    {
        scene.poll();
        scene.wait();
    }
}
void sync(GASpatialDisplayBridge& bridge)
{
    auto request = bridge.capture();
    auto result = std::async(std::launch::async,
                             [request]
                             {
                                 return GASpatialDisplayBridge::prepare(request);
                             })
                      .get();
    require(bridge.publish(result), "Display publish failed");
}
void preview()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    GASpatialPreviewSession model(backend);
    auto drainPreview = [&]
    {
        while (model.pending())
        {
            model.poll();
            model.wait();
        }
    };
    std::shared_ptr<const GADataObject> source = cube(0, 2);
    require(model.load(source), "Preview load failed");
    drainPreview();
    require(model.error().empty() && model.frame().meshes.size() == 1, "Loaded preview missing");
    require(model.subdivide(1), "Preview partition rejected");
    drainPreview();
    require(model.error().empty() && model.frame().meshes.size() == 8, "Preview partition failed");
    require(model.subtract(cube(-1, 1)), "Preview difference rejected");
    drainPreview();
    require(model.error().empty() && model.frame().meshes.size() == 7, "Preview deletion missing");
    auto previous = model.frame();
    const auto bounds = model.bounds();
    require(bounds && bounds->min[0] == 0 && bounds->max[0] == 2, "Published bounds missing");
    require(model.load(mesh({0, 0, 0, 1, 0, 0, 0, 1, 0}, {0, 1, 2})), "Invalid input not queued");
    drainPreview();
    require(!model.error().empty() && model.frame().meshes[0].geometry == previous.meshes[0].geometry,
            "Invalid load replaced state");
    require(model.subtract(cube(-1, 3)), "Previous solid unavailable after failed load");
    drainPreview();
    require(model.error().empty() && model.frame().meshes.empty() && !model.bounds(),
            "Full subtraction retained a visible solid or bounds");
    require(model.load(cube(3, 4)), "Replacement after full subtraction rejected");
    drainPreview();
    require(model.frame().meshes.size() == 1 && model.bounds() && model.bounds()->min[0] == 3,
            "Replacement bounds or geometry missing");
}
void test()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    GASpatialBooleanSession scene(backend);
    auto stock = box(*backend, 0, 2);
    const auto root = scene.insert(stock);
    GASpatialDisplayBridge bridge(scene);
    sync(bridge);
    const auto first = bridge.frame();
    require(first.meshes.size() == 1 && first.meshes[0].geometry->triangles.size() == 36, "Cube display export failed");
    scene.requestPrepartition(1);
    drain(scene);
    sync(bridge);
    const auto partitioned = bridge.frame();
    require(partitioned.meshes.size() == 8 && bridge.statistics().exported == 8 && bridge.statistics().removed == 1,
            "Partition display replacement failed");
    std::map<std::uint64_t, std::shared_ptr<const ga::render::MeshGeometry>> meshes;
    std::vector<unsigned char> previous;
    for (const auto& draw : partitioned.meshes)
    {
        require(draw.id != root && draw.batchGroup == root, "Child/root identity lost");
        require(scene.cell(draw.id)->path >= previous, "Display lost octree locality order");
        previous = scene.cell(draw.id)->path;
        meshes.emplace(draw.id, draw.geometry);
        for (const auto& vertex : draw.geometry->triangles)
            for (auto v : vertex.normal)
                require(std::isfinite(v), "Invalid display normal");
    }
    GASpatialStepReport report;
    scene.submitDifference(box(*backend, -1, 1),
                           [&](const auto& r)
                           {
                               report = r;
                           });
    drain(scene);
    sync(bridge);
    require(report.status == GASpatialStepStatus::Published && report.statistics.erased == 1, "Expected leaf deletion");
    require(bridge.statistics().removed == 1 && bridge.statistics().reused == 7 && bridge.statistics().exported == 0,
            "Leaf deletion reexported survivors");
    const auto after = bridge.frame();
    for (const auto& draw : after.meshes)
        require(draw.geometry == meshes.at(draw.id), "Survivor display identity changed");
    scene.submitDifference(box(*backend, 0.5, 1.5),
                           [&](const auto& r)
                           {
                               report = r;
                           });
    drain(scene);
    sync(bridge);
    require(report.status == GASpatialStepStatus::Published && bridge.statistics().exported == 7,
            "Partial cuts did not update meshes");
    require(first.meshes[0].geometry->triangles.size() == 36 && partitioned.meshes.size() == 8,
            "Prior display snapshots invalidated");
    require(stock->bounds()->max[0] == 2, "Display mutated original geometry");
    ga::render::validateMeshFrame(bridge.frame());
}
} // namespace
int main()
{
    try
    {
        test();
        preview();
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
