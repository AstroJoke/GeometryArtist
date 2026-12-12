#include "GACgalGeometryTestMeshes.h"
#include "GACgalSpatialGeometryAdapter.h"
#include "GACgalSpatialGeometryInternal.h"
#include "GACgalSpatialMotionAdapter.h"
#include "GADataStore.h"
#include "GASpatialBooleanSession.h"
#include "GASpatialMotionPreparation.h"
#include "GASpatialPoseSession.h"

#include <array>
#include <atomic>
#include <barrier>
#include <iostream>
#include <limits>
#include <thread>
#include <vector>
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
// Independent reference retains endpoint solid reconstruction through the placement API.
GASpatialGeometry referenceEndpointHull(const GASpatialMotionRequest& request)
{
    using namespace ga::cgal_spatial;
    GACgalSpatialMotionAdapter motion;
    auto start = request;
    start.operation = GASpatialMotionOperation::Placement;
    start.translation = {};
    start.translationEndpoints.reset();
    const auto begin = motion.prepare(start);
    require(begin.status == GAGeometryStatus::Success, "Reference start failed");
    if (request.translationEndpoints)
    {
        start.localToScene.steps.push_back(
            {{request.translationEndpoints->from, {}}, true, {request.translationDenominator, 0}});
        start.localToScene.steps.push_back(
            {{request.translationEndpoints->to, {}}, false, {request.translationDenominator, 0}});
    }
    else
        start.localToScene.steps.push_back({{request.translation, {}}, false, {request.translationDenominator, 0}});
    const auto end = motion.prepare(start);
    require(end.status == GAGeometryStatus::Success, "Reference end failed");
    auto resource = std::make_shared<GACgalGeometryAdapter>();
    const auto a = std::dynamic_pointer_cast<const Snapshot>(begin.geometry);
    const auto b = std::dynamic_pointer_cast<const Snapshot>(end.geometry);
    require(a && b, "Expected CGAL endpoint snapshots");
    const auto left = resource->copyGeometryFrom(*a->resource, a->handle);
    require(left.status == GAGeometryStatus::Success, "Reference start copy failed");
    HandleGuard leftGuard(*resource, left.output);
    const auto right = resource->copyGeometryFrom(*b->resource, b->handle);
    require(right.status == GAGeometryStatus::Success, "Reference end copy failed");
    HandleGuard rightGuard(*resource, right.output);
    const std::array endpoints{left.output, right.output};
    const auto result = resource->computeHull(endpoints.data(), endpoints.size());
    require(result.status == GAGeometryStatus::Success, "Reference hull failed");
    return capture(resource, result.output);
}
void directEndpointEquivalence()
{
    GACgalSpatialGeometryAdapter geometry;
    GACgalSpatialMotionAdapter motion;
    const auto tool = geometry.importGeometry(*cylinder(), GAGeometryInputPrecision{1000000});
    require(tool.status == GAGeometryStatus::Success, "Cylinder reference fixture failed");
    GASpatialMotionRequest request;
    request.source = tool.geometry;
    request.operation = GASpatialMotionOperation::ConvexTranslation;
    request.localToScene.steps = {{{{.5, -.25, .125}, {.3, -.2, .7, .9}}, false, {1000000, 1000000000}}};
    request.outputFromScene.steps = {{{{8, 3, -2}, {.2, .5, -.3, .7}}, true, {1000000, 1000000000}}};
    request.translationDenominator = 1000000;
    constexpr std::array<Vector3, 3> Displacements{{{.125, -.5, .75}, {-2, 0, 0}, {0, 0, 1e-6}}};
    for (const auto& delta : Displacements)
    {
        request.translation = delta;
        const auto direct = motion.prepare(request);
        require(direct.status == GAGeometryStatus::Success && direct.geometry, "Direct endpoint sweep failed");
        const auto enclosure = motion.enclose(request);
        const auto bounds = direct.geometry->bounds();
        require(enclosure && bounds && enclosure->contains(*bounds),
                "Direct endpoint sweep failed or escaped enclosure");
        sameSet(geometry, direct.geometry, referenceEndpointHull(request));
    }
    constexpr double Large = 18014398509481984.0;
    request.translation = {};
    request.translationEndpoints = GASpatialTranslationEndpoints{{Large, 3, 2}, {Large + 4, 3.5, 1}};
    require(motion.prepare(request).status == GAGeometryStatus::InvalidArgument,
            "Oversized quantized endpoint accepted");
    request.translationDenominator = 0;
    auto direct = motion.prepare(request);
    require(direct.status == GAGeometryStatus::Success, "Direct absolute endpoints failed");
    sameSet(geometry, direct.geometry, referenceEndpointHull(request));
    // Exact empty geometry must remain a successful empty sweep, not a degenerate point hull error.
    const auto empty = geometry.createWorker(tool.geometry)->difference(tool.geometry);
    require(empty.status == GAGeometryStatus::Success && !empty.geometry->bounds(), "Empty fixture failed");
    request.source = empty.geometry;
    direct = motion.prepare(request);
    require(direct.status == GAGeometryStatus::Success && direct.geometry && !direct.geometry->bounds(),
            "Empty sweep failed");
    sameSet(geometry, direct.geometry, referenceEndpointHull(request));
}
void convexityCertificateLifecycle()
{
    using namespace ga::cgal_spatial;
    ConvexityCertificate certificate;
    int attempts = 0;
    auto failure = certificate.check(
        [&]() -> ConvexityProof
        {
            ++attempts;
            return {GAGeometryStatus::Failed, false, "retry"};
        });
    require(failure.status == GAGeometryStatus::Failed, "Proof error lost");
    try
    {
        certificate.check(
            [&]() -> ConvexityProof
            {
                ++attempts;
                throw std::runtime_error("retry exception");
            });
    }
    catch (const std::runtime_error&)
    {
    }
    require(certificate
                    .check(
                        [&]() -> ConvexityProof
                        {
                            ++attempts;
                            return {GAGeometryStatus::Success, false, {}};
                        })
                    .status == GAGeometryStatus::Success,
            "Proof retry failed");
    require(!certificate
                    .check(
                        [&]() -> ConvexityProof
                        {
                            ++attempts;
                            return {GAGeometryStatus::Success, true, {}};
                        })
                    .convex &&
                attempts == 3,
            "Negative proof not cached or error poisoned cache");

    ConvexityCertificate concurrent;
    constexpr int ThreadCount = 4;
    std::barrier start(ThreadCount);
    std::atomic<int> evaluations = 0, successes = 0;
    std::vector<std::jthread> threads;
    for (int i = 0; i < ThreadCount; ++i)
        threads.emplace_back(
            [&]
            {
                start.arrive_and_wait();
                const auto result = concurrent.check(
                    [&]() -> ConvexityProof
                    {
                        ++evaluations;
                        return {GAGeometryStatus::Success, true, {}};
                    });
                if (result.status == GAGeometryStatus::Success && result.convex)
                    ++successes;
            });
    threads.clear();
    require(evaluations == 1 && successes == ThreadCount, "Concurrent proof was repeated or incompletely published");
}
void requireCachedConvexity(const GASpatialGeometry& geometry, bool expected)
{
    using namespace ga::cgal_spatial;
    const auto snapshot = std::dynamic_pointer_cast<const Snapshot>(geometry);
    require(snapshot != nullptr, "Expected a CGAL snapshot");
    const auto proof = snapshot->convexity.check([]() -> ConvexityProof
    {
        throw std::runtime_error("Sweep did not cache the source convexity");
    });
    require(proof.status == GAGeometryStatus::Success && proof.convex == expected, "Wrong cached convexity");
}
void sharedSnapshotSweeps()
{
    GACgalSpatialGeometryAdapter geometry;
    auto source = shape(geometry, 0, 3);
    constexpr int ThreadCount = 4;
    std::barrier start(ThreadCount);
    std::array<GASpatialGeometryResult, ThreadCount> results;
    std::vector<std::jthread> threads;
    for (int i = 0; i < ThreadCount; ++i)
        threads.emplace_back(
            [&, i]
            {
                GACgalSpatialMotionAdapter motion;
                GASpatialMotionRequest request;
                request.source = source;
                request.operation = GASpatialMotionOperation::ConvexTranslation;
                request.translation = {0.5, 0, 0};
                start.arrive_and_wait();
                results[i] = motion.prepare(request);
            });
    threads.clear();
    for (const auto& result : results)
    {
        require(result.status == GAGeometryStatus::Success && result.geometry, "Concurrent cached sweep failed");
        sameSet(geometry, results.front().geometry, result.geometry);
    }
    requireCachedConvexity(source, true);
    // A Boolean result is a new snapshot and must not inherit its convex parent's certificate.
    const auto hollow = geometry.createWorker(shape(geometry, 1, 2))->difference(source);
    require(hollow.status == GAGeometryStatus::Success, "Hollow cache fixture failed");
    GASpatialMotionRequest request;
    request.source = hollow.geometry;
    request.operation = GASpatialMotionOperation::ConvexTranslation;
    request.translation = {0.5, 0, 0};
    GACgalSpatialMotionAdapter motion;
    for (int i = 0; i < 2; ++i)
        require(motion.prepare(request).status == GAGeometryStatus::Unsupported, "Cached parent proof filled cavity");
    requireCachedConvexity(hollow.geometry, false);
    request.source = source;
    const auto again = motion.prepare(request);
    require(again.status == GAGeometryStatus::Success, "Independent snapshot poisoned certificate");
    sameSet(geometry, results.front().geometry, again.geometry);
    require(volume(source) == 27 && volume(hollow.geometry) == 26, "Proof modified source");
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
    request.localToScene.steps = {{{{0.875, 0, 0}, {0, 0, 0.6, 0.8}}, false, {4, 1}}};
    request.translation = {0.375, 0, 0};
    request.translationDenominator = 4;
    GASpatialMotionPreparation precise(backend, request);
    sweep = precise.prepare();
    require(sweep.status == GAGeometryStatus::Success && precise.bounds()->max[0] == 1.5 &&
                precise.bounds()->contains(*sweep.geometry->bounds()), "Culling used an unrounded displacement");
}
void quantizedEndpoints()
{
    GACgalSpatialGeometryAdapter geometry;
    auto motion = std::make_shared<GACgalSpatialMotionAdapter>();
    GASpatialMotionRequest request;
    request.source = shape(geometry, 0, 1);
    request.localToScene.steps = {{{{0.14, 0, 0}, {}}, false, {10, 0}}};
    request.operation = GASpatialMotionOperation::ConvexTranslation;
    request.translationEndpoints = GASpatialTranslationEndpoints{{0.14, 0, 0}, {0.26, 0, 0}};
    request.translationDenominator = 10;
    GASpatialMotionPreparation prepared(motion, request);
    const auto sweep = prepared.prepare();
    require(sweep.status == GAGeometryStatus::Success && prepared.bounds()->contains(*sweep.geometry->bounds()),
            "Quantized endpoint enclosure/preparation disagree");
    const auto unit = cube(0, 1);
    const auto v = unit->view();
    std::vector<double> points(v.positions, v.positions + v.vertexCount * CoordinateCount);
    const std::vector<std::uint32_t> triangles(v.indices, v.indices + v.indexCount);
    for (std::size_t i = 0; i < v.vertexCount; ++i)
        points[i * CoordinateCount] = points[i * CoordinateCount] == 0 ? 0.1 : 1.3;
    const auto expectedMesh = mesh(points, triangles);
    const auto expected = geometry.importGeometry(*expectedMesh, GAGeometryInputPrecision{10});
    require(expected.status == GAGeometryStatus::Success, "Explicit import policy failed");
    sameSet(geometry, sweep.geometry, expected.geometry);
    // Rounding the displacement would produce 0.1, but independently rounded endpoints differ by 0.2.
    request.translationEndpoints.reset();
    request.translation = {0.12, 0, 0};
    const auto deltaSweep = motion->prepare(request);
    require(deltaSweep.status == GAGeometryStatus::Success &&
                volume(sweep.geometry) > volume(deltaSweep.geometry) + 0.09,
            "Endpoint precision silently became displacement precision");
}

void absoluteEndpointPrecision()
{
    GACgalSpatialGeometryAdapter geometry;
    auto motion = std::make_shared<GACgalSpatialMotionAdapter>();
    constexpr double Large = 18014398509481984.0;
    GASpatialMotionRequest request;
    request.source = shape(geometry, 0, 1);
    request.operation = GASpatialMotionOperation::ConvexTranslation;
    request.localToScene.steps = {{{{Large, 0, 0}, {}}, false}};
    request.translationEndpoints = GASpatialTranslationEndpoints{{Large, 0, 0}, {.25, 0, 0}};
    GASpatialMotionPreparation preparation(motion, request);
    auto actual = preparation.prepare();
    require(actual.status == GAGeometryStatus::Success && actual.geometry->bounds()->min[0] == .25 &&
                preparation.bounds()->min[0] == .25 && preparation.bounds()->contains(*actual.geometry->bounds()),
            "Absolute endpoint offset lost before exact conversion");
    auto rounded = request;
    rounded.translationEndpoints.reset();
    rounded.translation = {.25 - Large, 0, 0};
    auto wrong = motion->prepare(rounded);
    require(wrong.status == GAGeometryStatus::Success && wrong.geometry->bounds()->min[0] == 0,
            "Fixture does not expose rounded endpoint subtraction");
    // Modest endpoints also exercise the output-frame path by exact set equality.
    request.localToScene.steps = {{{{.5, -.25, .125}, {.3, -.2, .7, .9}}, false}};
    request.translationEndpoints = GASpatialTranslationEndpoints{{Large, 3, 2}, {Large + 4, 3.5, 1}};
    request.outputFromScene.steps = {{{{8, 3, -2}, {.2, .5, -.3, .7}}, true}};
    auto expectedRequest = request;
    expectedRequest.translationEndpoints.reset();
    expectedRequest.translation = {4, .5, -1};
    auto expected = motion->prepare(expectedRequest);
    actual = motion->prepare(request);
    require(actual.status == GAGeometryStatus::Success && expected.status == GAGeometryStatus::Success &&
                motion->enclose(request)->contains(*actual.geometry->bounds()),
            "Endpoint output frame failed");
    sameSet(geometry, actual.geometry, expected.geometry);
    request.translation = {1, 0, 0};
    require(motion->prepare(request).status == GAGeometryStatus::InvalidArgument, "Ambiguous endpoints accepted");
    request.translation = {};
    request.translationEndpoints->to.x = std::numeric_limits<double>::infinity();
    require(motion->prepare(request).status == GAGeometryStatus::InvalidArgument, "Infinite endpoint accepted");
    request.translationEndpoints = GASpatialTranslationEndpoints{};
    request.operation = GASpatialMotionOperation::Placement;
    require(motion->prepare(request).status == GAGeometryStatus::InvalidArgument, "Placement ignored endpoints");
}
void outputFrame()
{
    GACgalSpatialGeometryAdapter geometry;
    GACgalSpatialMotionAdapter backend;
    GASpatialMotionRequest world;
    world.source = shape(geometry, 0, 1);
    world.localToScene.steps = {{{{.5, -.25, .125}, {.3, -.2, .7, .9}}, false}};
    world.operation = GASpatialMotionOperation::ConvexTranslation;
    world.translation = {.125, -.5, .75};
    auto swept = backend.prepare(world);
    require(swept.status == GAGeometryStatus::Success, "World reference sweep failed");
    world.outputFromScene.steps = {{{{8, 3, -2}, {.2, .5, -.3, .7}}, true},
                                   {{{18014398509481984.0, 0, 0}, {}}, false},
                                   {{{.125, 0, 0}, {}}, false},
                                   {{{-18014398509481984.0, 0, 0}, {}}, false}};
    GASpatialMotionRequest reference;
    reference.source = swept.geometry;
    reference.localToScene = world.outputFromScene;
    auto expected = backend.prepare(reference), actual = backend.prepare(world);
    require(expected.status == GAGeometryStatus::Success && actual.status == GAGeometryStatus::Success &&
                backend.enclose(world)->contains(*actual.geometry->bounds()),
            "Output-frame enclosure failed");
    sameSet(geometry, expected.geometry, actual.geometry);
    world.operation = GASpatialMotionOperation::Placement;
    world.translation = {};
    actual = backend.prepare(world);
    require(actual.status == GAGeometryStatus::Success && backend.enclose(world)->contains(*actual.geometry->bounds()),
            "Placement output frame failed");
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
    GASpatialMotionRequest unsupported;
    unsupported.source = shape(*geometry, 0, 1);
    unsupported.outputFromScene.steps = {{{{8, 3, -2}, {.2, .5, -.3, .7}}, true}};
    bool rejected = false;
    try
    {
        GASpatialMotionPreparation preparation(motion, unsupported);
    }
    catch (const std::invalid_argument&)
    {
        rejected = true;
    }
    require(rejected, "Backend silently ignored an unsupported output frame");
    unsupported.outputFromScene.steps.clear();
    unsupported.localToScene.steps.push_back({{}, false, {0, 4}});
    rejected = false;
    try
    {
        GASpatialMotionPreparation preparation(motion, unsupported);
    }
    catch (const std::invalid_argument&)
    {
        rejected = true;
    }
    require(rejected, "Backend silently ignored quaternion precision");
    unsupported.localToScene.steps.clear();
    unsupported.operation = GASpatialMotionOperation::ConvexTranslation;
    unsupported.translationEndpoints = GASpatialTranslationEndpoints{{}, {1, 0, 0}};
    bool endpointRejected = false;
    try
    {
        GASpatialMotionPreparation invalid(motion, unsupported);
    }
    catch (const std::invalid_argument&)
    {
        endpointRejected = true;
    }
    require(endpointRejected && motion->calls == 0, "Backend silently ignored translation endpoints");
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
void sampledRotationSequence()
{
    auto geometry = std::make_shared<GACgalSpatialGeometryAdapter>();
    auto motion = std::make_shared<GACgalSpatialMotionAdapter>();
    auto tool = shape(*geometry, 0, 1), stock = shape(*geometry, -2, 3);
    const RigidPose waypoints[] = {{{0, 0, 0}, {}}, {{.5, 0, 0}, axisAngle({0, 0, 1}, std::numbers::pi / 2)}};
    GASpatialPoseSequencePolicy policy;
    policy.sampling.maximumTranslationStep = .25;
    policy.sampling.maximumRotationStepRadians = std::numbers::pi / 4;
    FrameTransformSnapshot parent;
    constexpr double Large = 18014398509481984.0;
    parent.steps = {{{{Large, 0, 0}, {}}, false}, {{{1, 0, 0}, {}}, false}, {{{-Large, 0, 0}, {}}, false}};
    auto plan = std::make_shared<const GASpatialPoseSequence>(tool, FrameId{1}, parent, waypoints, policy);
    require(plan->size() == 3, "Unexpected rotation sample count");
    GASpatialPoseSession session(geometry, motion, {{8}, 2});
    const auto root = session.insert(stock);
    session.requestPrepartition();
    while (session.pending())
    {
        session.poll();
        session.wait();
    }
    require(session.scene().ids().size() == 8, "Pose fixture partition failed");
    GASpatialPoseReport report;
    session.start(plan,
                  [&](const auto& r)
                  {
                      report = r;
                  });
    while (session.pending())
    {
        session.poll();
        session.wait();
    }
    require(report.status == GASpatialPoseStatus::Completed && report.published == 3, "Real sampled rotation failed");
    // Compare each surviving leaf with independently replayed exact placements of the original source.
    auto expected = stock;
    for (std::size_t i = 0; i < plan->size(); ++i)
    {
        const auto placed = motion->prepare(plan->request(i));
        require(placed.status == GAGeometryStatus::Success, "Reference placement failed");
        const auto cut = geometry->createWorker(placed.geometry)->difference(expected);
        require(cut.status == GAGeometryStatus::Success, "Reference difference failed");
        expected = cut.geometry;
    }
    auto remainder = expected;
    double actualVolume = 0;
    for (const auto id : session.scene().ids())
    {
        const auto child = session.scene().get(id)->geometry;
        const auto outside = geometry->createWorker(expected)->difference(child);
        require(outside.status == GAGeometryStatus::Success && !outside.geometry->bounds(),
                "Leaf outside reference result");
        auto removed = geometry->createWorker(child)->difference(remainder);
        require(removed.status == GAGeometryStatus::Success, "Reference coverage subtraction failed");
        remainder = removed.geometry;
        actualVolume += volume(child);
        require(session.scene().cell(id)->root == root, "Sample changed fixed root");
    }
    require(!remainder->bounds() && actualVolume < volume(stock) && volume(tool) == 1 && volume(stock) == 125,
            "Sampled cuts differ from exact replay or changed source");
    // Endpoints alone must leave material removed by the intermediate tilted pose.
    auto endpoints = stock;
    for (const auto i : {std::size_t(0), plan->size() - 1})
    {
        auto placed = motion->prepare(plan->request(i));
        endpoints = geometry->createWorker(placed.geometry)->difference(endpoints).geometry;
    }
    auto missed = geometry->createWorker(expected)->difference(endpoints);
    require(missed.status == GAGeometryStatus::Success && missed.geometry->bounds(),
            "Intermediate rotation was not exercised");
}
void explicitMixedSequence()
{
    auto geometry = std::make_shared<GACgalSpatialGeometryAdapter>();
    auto motion = std::make_shared<ObservedMotion>();
    auto source = shape(*geometry, 0, 1), stock = shape(*geometry, 0, 4);
    const GASpatialPoseOperation operations[] = {
        {{}, GASpatialMotionOperation::Placement, {}},
        {{{1, 0, 0}, {}}, GASpatialMotionOperation::ConvexTranslation, {2, 0, 0}},
        {{{0, 3, 3}, {}}, GASpatialMotionOperation::Placement, {}},
        {{{100, 0, 0}, {}}, GASpatialMotionOperation::ConvexTranslation, {}}};
    auto plan =
        std::make_shared<const GASpatialPoseSequence>(source, FrameId{}, FrameTransformSnapshot{}, operations, 4);
    GASpatialPoseSession session(geometry, motion);
    const auto id = session.insert(stock);
    GASpatialPoseReport report;
    session.start(plan,
                  [&](const auto& r)
                  {
                      report = r;
                  });
    while (session.pending())
    {
        session.poll();
        session.wait();
    }
    require(report.status == GASpatialPoseStatus::Completed && report.published == 4 &&
                report.publishedOperations.placements == 2 && report.publishedOperations.convexTranslations == 2 &&
                motion->calls == 3,
            "Mixed sequence or missed-sweep preparation failed");
    require(std::abs(volume(session.scene().get(id)->geometry) - 59) < VolumeTolerance && volume(source) == 1 &&
                volume(stock) == 64,
            "Mixed cuts missed sweep interior, connected a gap, or mutated their source");
    auto expected = stock;
    for (std::size_t i = 0; i < plan->size(); ++i)
    {
        const auto cut = motion->native.prepare(plan->request(i));
        require(cut.status == GAGeometryStatus::Success, "Mixed reference preparation failed");
        const auto difference = geometry->createWorker(cut.geometry)->difference(expected);
        require(difference.status == GAGeometryStatus::Success, "Mixed reference difference failed");
        expected = difference.geometry;
    }
    sameSet(*geometry, session.scene().get(id)->geometry, expected);
    // A valid placement followed by a nonconvex sweep must fail without undoing the first cut.
    const auto hollow = geometry->createWorker(shape(*geometry, 1, 2))->difference(shape(*geometry, 0, 3));
    require(hollow.status == GAGeometryStatus::Success, "Hollow sequence fixture failed");
    const GASpatialPoseOperation invalidSweep[] = {{{}, GASpatialMotionOperation::Placement, {}},
                                                   {{}, GASpatialMotionOperation::ConvexTranslation, {1, 0, 0}},
                                                   {{{0, 3, 3}, {}}, GASpatialMotionOperation::Placement, {}}};
    GASpatialPoseSession failed(geometry, motion);
    const auto failureId = failed.insert(shape(*geometry, -1, 4));
    failed.start(std::make_shared<const GASpatialPoseSequence>(hollow.geometry, FrameId{}, FrameTransformSnapshot{},
                                                               invalidSweep, std::size(invalidSweep)),
                 [&](const auto& r)
                 {
                     report = r;
                 });
    while (failed.pending())
    {
        failed.poll();
        failed.wait();
    }
    require(report.status == GASpatialPoseStatus::Failed && report.published == 1 &&
                report.publishedOperations.convexTranslations == 0 &&
                std::abs(volume(failed.scene().get(failureId)->geometry) - 99) < VolumeTolerance,
            "Failed sweep published an invalid shape or discarded the successful prefix");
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
    request.translationEndpoints = GASpatialTranslationEndpoints{{1, 2, 3}, {1, 2, 3}};
    zero = motion->prepare(request);
    require(zero.status == GAGeometryStatus::Success && volume(zero.geometry) == 26,
            "Equal endpoints unexpectedly convexified hollow source");
    request.translationEndpoints->to.x = 2;
    require(motion->prepare(request).status == GAGeometryStatus::Unsupported, "Nonzero endpoint sweep filled cavity");
    request.translationEndpoints.reset();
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
        directEndpointEquivalence();
        convexityCertificateLifecycle();
        sharedSnapshotSweeps();
        placementAndBounds();
        quantizedEndpoints();
        absoluteEndpointPrecision();
        outputFrame();
        sweepInSession();
        sampledRotationSequence();
        explicitMixedSequence();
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
