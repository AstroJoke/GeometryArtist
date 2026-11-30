#include "GACgalGeometryTestMeshes.h"
#include "GACgalSpatialGeometryAdapter.h"
#include "GACgalSpatialMotionAdapter.h"
#include "GADataStore.h"
#include "GASpatialBooleanSession.h"
#include "GASpatialMotionPreparation.h"

#include <atomic>
#include <iostream>
#include <thread>
using namespace ga::cgal_test;
using namespace ga::coordinates;
namespace
{
GASpatialGeometry shape(const GACgalSpatialGeometryAdapter& backend, double low, double high)
{
    auto result = backend.importGeometry(*cube(low, high));
    require(result.status == GAGeometryStatus::Success && result.geometry, "Import failed");
    return result.geometry;
}
double volume(const GASpatialGeometry& geometry)
{
    GADataStore data;
    auto handle = geometry->exportGeometry("motion", data);
    auto mesh = std::dynamic_pointer_cast<const GAMeshDataObject>(data.access(handle));
    require(mesh != nullptr, "Export failed");
    return signedVolume(*mesh);
}
void sameSet(const GACgalSpatialGeometryAdapter& backend, const GASpatialGeometry& a, const GASpatialGeometry& b)
{
    auto left = backend.createWorker(a)->difference(b), right = backend.createWorker(b)->difference(a);
    require(left.status == GAGeometryStatus::Success && right.status == GAGeometryStatus::Success &&
                !left.geometry->bounds() && !right.geometry->bounds(),
            "Exact sets differ");
}
void placementAndBounds()
{
    GACgalSpatialGeometryAdapter geometry;
    auto backend = std::make_shared<GACgalSpatialMotionAdapter>();
    GASpatialMotionRequest request;
    request.source = shape(geometry, 0, 1);
    constexpr double Large = 18014398509481984.0;
    request.localToScene.steps = {
        {{{Large, 0, 0}, {}}, false}, {{{1, 0, 0}, {}}, false}, {{{-Large, 0, 0}, {}}, false}};
    GASpatialMotionPreparation preparation(backend, request);
    auto moved = preparation.prepare();
    require(moved.status == GAGeometryStatus::Success && preparation.bounds()->contains(*moved.geometry->bounds()),
            "Exact placement exceeded enclosure");
    request.localToScene.steps = {{{{1, 0, 0}, {}}, false}};
    auto expected = backend->prepare(request);
    require(expected.status == GAGeometryStatus::Success, "Reference translation failed");
    sameSet(geometry, moved.geometry, expected.geometry);
    FrameGraph graph;
    auto frame = graph.addFrame(kWorldFrame, {{4, 0, 0}, {0, 0, 1, 1}});
    request.localToScene = graph.snapshot(frame, kWorldFrame);
    GASpatialMotionPreparation frozen(backend, request);
    graph.setLocalPose(frame, {{100, 0, 0}, {}});
    auto rotated = frozen.prepare();
    require(rotated.status == GAGeometryStatus::Success && frozen.bounds()->contains(*rotated.geometry->bounds()) &&
                std::abs(volume(rotated.geometry) - 1) < VolumeTolerance,
            "Frozen rotation failed");
    auto bounds = *rotated.geometry->bounds();
    require(bounds.min[0] == 3 && bounds.max[0] == 4 && bounds.min[1] == 0 && bounds.max[1] == 1,
            "Rotation origin or snapshot changed");
    request.source = rotated.geometry;
    request.localToScene.steps.front().inverted = true;
    auto restored = backend->prepare(request);
    require(restored.status == GAGeometryStatus::Success, "Inverse placement failed");
    sameSet(geometry, restored.geometry, shape(geometry, 0, 1));
    request.source = shape(geometry, 0, 1);
    request.localToScene.steps = {{{{.5, -.25, .125}, {.3, -.2, .7, .9}}, false}};
    request.operation = GASpatialMotionOperation::ConvexTranslation;
    request.translation = {.125, -.5, .75};
    GASpatialMotionPreparation arbitrary(backend, request);
    auto sweep = arbitrary.prepare();
    require(sweep.status == GAGeometryStatus::Success && arbitrary.bounds()->contains(*sweep.geometry->bounds()),
            "Rotated translation escaped enclosure");
}
class ObservedMotion : public IGASpatialMotionBackend
{
public:
    mutable std::atomic<int> calls = 0;
    std::thread::id owner = std::this_thread::get_id();
    GACgalSpatialMotionAdapter native;
    std::optional<ga::spatial_scene::Bounds> enclose(const GASpatialMotionRequest& request) const override
    {
        return native.enclose(request);
    }
    GASpatialGeometryResult prepare(const GASpatialMotionRequest& request) const override
    {
        ++calls;
        require(std::this_thread::get_id() != owner, "Nef sweep prepared on owner thread");
        return native.prepare(request);
    }
};
void sweepInSession()
{
    auto geometry = std::make_shared<GACgalSpatialGeometryAdapter>();
    auto motion = std::make_shared<ObservedMotion>();
    GASpatialBooleanSession session(geometry, {{8}, 2});
    const auto id = session.insert(shape(*geometry, 0, 3));
    GASpatialMotionRequest request;
    request.source = shape(*geometry, 0, 1);
    request.localToScene.steps = {{{{100, 0, 0}, {}}, false}};
    GASpatialStepReport report;
    session.submitPreparedDifference(std::make_shared<GASpatialMotionPreparation>(motion, request),
                                     [&](const auto& r)
                                     {
                                         report = r;
                                     });
    while (session.pending())
    {
        session.poll();
        session.wait();
    }
    require(report.status == GASpatialStepStatus::Published && motion->calls == 0, "Empty move built sweep");
    request.localToScene.steps.clear();
    session.submitPreparedDifference(std::make_shared<GASpatialMotionPreparation>(motion, request),
                                     [&](const auto& r) { report = r; });
    while (session.pending())
    {
        session.poll();
        session.wait();
    }
    require(report.status == GASpatialStepStatus::Published && motion->calls == 1 &&
                std::abs(volume(session.get(id)->geometry) - 26) < VolumeTolerance,
            "Deferred placement did not remove the unit cube");
    request.operation = GASpatialMotionOperation::ConvexTranslation;
    request.translation = {2, 0, 0};
    session.submitPreparedDifference(std::make_shared<GASpatialMotionPreparation>(motion, request),
                                     [&](const auto& r)
                                     {
                                         report = r;
                                     });
    while (session.pending())
    {
        session.poll();
        session.wait();
    }
    require(report.status == GASpatialStepStatus::Published && motion->calls == 2 &&
                std::abs(volume(session.get(id)->geometry) - 24) < VolumeTolerance && volume(request.source) == 1,
            "Translation sweep did not remove intervening volume");
}
void rejectNonconvexAndInvalid()
{
    GACgalSpatialGeometryAdapter geometry;
    auto motion = std::make_shared<GACgalSpatialMotionAdapter>();
    auto hollow = geometry.createWorker(shape(geometry, 1, 2))->difference(shape(geometry, 0, 3));
    require(hollow.status == GAGeometryStatus::Success, "Hollow fixture failed");
    GASpatialMotionRequest request;
    request.source = hollow.geometry;
    request.operation = GASpatialMotionOperation::ConvexTranslation;
    request.translation = {1, 0, 0};
    auto rejected = motion->prepare(request);
    require(rejected.status == GAGeometryStatus::Unsupported && !rejected.geometry && volume(hollow.geometry) == 26,
            "Translation hull filled cavity");
    request.translation = {};
    auto zero = motion->prepare(request);
    require(zero.status == GAGeometryStatus::Success && volume(zero.geometry) == 26,
            "Zero translation unexpectedly convexified hollow source");
    request.operation = GASpatialMotionOperation::Placement;
    auto placed = motion->prepare(request);
    require(placed.status == GAGeometryStatus::Success && volume(placed.geometry) == 26,
            "Static placement lost cavity");
    request.localToScene.steps = {{{{}, {0, 0, 0, 0}}, false}};
    bool failed = false;
    try
    {
        GASpatialMotionPreparation invalid(motion, request);
    }
    catch (const std::invalid_argument&)
    {
        failed = true;
    }
    require(failed, "Invalid pose accepted");
    request.localToScene.steps.clear();
    request.translation = {1, 0, 0};
    require(motion->prepare(request).status == GAGeometryStatus::InvalidArgument, "Placement ignored displacement");
}
} // namespace
int main()
{
    try
    {
        placementAndBounds();
        sweepInSession();
        rejectNonconvexAndInvalid();
        std::cout << "Exact placement, deferred convex translation and empty-motion filtering passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
