#include "GABunnyDemoController.h"
#include "GADemoReplay.h"
#include "GAMeshDataObject.h"
#include "GACgalSpatialGeometryAdapter.h"
#include "GACgalSpatialMotionAdapter.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <numbers>
#include <optional>
#include <future>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>

namespace
{
void check(bool ok, const char* message)
{
    if (!ok)
        throw std::runtime_error(message);
}
struct Fixture
{
    std::filesystem::path path;
    Fixture(double halfExtent = .15, double yOffset = 0)
    {
        path = std::filesystem::temp_directory_path() /
               std::filesystem::path(
                   "ga-bunny-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".off");
        std::ofstream f(path);
        f.precision(17);
        f << "OFF\n8 12 0\n";
        const double coordinates[] = {-1, -1, -1, 1, -1, -1, 1, 1, -1, -1, 1, -1,
                                      -1, -1, 1,  1, -1, 1,  1, 1, 1,  -1, 1, 1};
        for (unsigned i = 0; i < 24; i += 3)
            f << coordinates[i] * halfExtent << ' ' << coordinates[i + 1] * halfExtent + yOffset << ' '
              << coordinates[i + 2] * halfExtent << '\n';
        f << "3 0 2 1\n3 0 3 2\n3 4 5 6\n3 4 6 7\n3 0 1 5\n3 0 5 4\n3 1 2 6\n3 1 6 5\n3 2 3 7\n3 2 7 6\n3 3 0 4\n3 3 4 "
             "7\n";
        check(bool(f), "Fixture write failed");
    }
    ~Fixture()
    {
        std::error_code e;
        std::filesystem::remove(path, e);
    }
};
void checkCylinderRings(const std::filesystem::path& target, GAMeshCarvingPolicy policy)
{
    policy.sourcePrecision = {0};
    policy.orientation = GACarvingOrientation::FixedZ;
    for (const unsigned n : {9u, 10u, 16u})
    {
        policy.toolSegments = n;
        const auto recipe = gaMeshCarvingRecipe(target, policy);
        const auto& mesh = dynamic_cast<const GAMeshDataObject&>(*recipe.operand);
        const auto view = mesh.view();
        check(view.vertexCount == 2 * n + 2, "Unexpected cylinder vertex count");
        for (unsigned ring = 0; ring < 2; ++ring)
            for (unsigned i = 0; i < n; ++i)
            {
                const auto* point = view.positions + 3 * (ring * n + i);
                check(point[2] == (ring == 0 ? -.5 : .5) * policy.toolHeight, "Incorrect cylinder ring height");
                if (i == 0)
                    check(point[0] == policy.toolRadius && point[1] == 0, "Inexact positive X vertex");
                else if (2 * i == n)
                    check(point[0] == -policy.toolRadius && point[1] == 0, "Inexact negative X vertex");
                else if (4 * i == n)
                    check(point[0] == 0 && point[1] == policy.toolRadius, "Inexact positive Y vertex");
                else if (4 * i == 3 * n)
                    check(point[0] == 0 && point[1] == -policy.toolRadius, "Inexact negative Y vertex");
                else
                {
                    const double angle = 2 * std::numbers::pi * i / n;
                    check(std::abs(point[0] - policy.toolRadius * std::cos(angle)) < 1e-14 &&
                              std::abs(point[1] - policy.toolRadius * std::sin(angle)) < 1e-14,
                          "Off-axis cylinder vertex moved");
                }
            }
    }
}
void verify(const GAMeshCarvingRecipe& recipe)
{
    check(!recipe.cancelled && !recipe.motion.operations.empty(), "No carving plan");
    check(recipe.motion.waypoints.empty() && recipe.motion.policy.mode == GASpatialPoseSequenceMode::ExplicitOperations,
          "Not explicit operations");
    const auto quantize = [d = recipe.motion.posePrecision.translationDenominator](double v) -> long double
    {
        return d ? static_cast<long double>(std::round(v * d)) / d : v;
    };
    std::size_t sweeps = 0;
    std::optional<ga::coordinates::Vector3> previous;
    for (const auto& op : recipe.motion.operations)
    {
        const bool sweep = op.operation == GASpatialMotionOperation::ConvexTranslation;
        check(op.translationEndpoints.has_value() == sweep, "Only sweeps should carry endpoint pairs");
        check(op.translation.x == 0 && op.translation.y == 0 && op.translation.z == 0,
              "Planner emitted a displacement alongside its grid positions");
        const auto a = op.pose.translation;
        const auto b = sweep ? op.translationEndpoints->to : a;
        if (sweep)
        {
            const auto from = op.translationEndpoints->from;
            check(previous && previous->x == from.x && previous->y == from.y && previous->z == from.z &&
                      a.x == from.x && a.y == from.y && a.z == from.z,
                  "Sweep does not start at the preceding safe position");
        }
        previous = b;
        const long double begin[] = {quantize(a.x), quantize(a.y), quantize(a.z)};
        const long double end[] = {quantize(b.x), quantize(b.y), quantize(b.z)};
        long double distance2 = 0;
        unsigned varying = 0;
        for (unsigned i = 0; i < 3; ++i)
        {
            varying += begin[i] != end[i];
            const auto lo = std::min(begin[i], end[i]), hi = std::max(begin[i], end[i]);
            const auto gap = std::max({0.L, -.15L - hi, lo - .15L});
            distance2 += gap * gap;
        }
        // These translations are axis-aligned, allowing an independent analytic segment-to-box check.
        check(varying == (sweep ? 1u : 0u), "Invalid axis count after endpoint quantization");
        check(distance2 > recipe.statistics.protectionRadius * recipe.statistics.protectionRadius,
              "Operation cuts protected target");
        if (sweep)
            ++sweeps;
    }
    check(sweeps == recipe.statistics.translationSweeps && sweeps > 0, "Sweeps missing or miscounted");
}
void verifyPrefix(GAMeshCarvingRecipe recipe)
{
    const auto text = gaDemoReplay({recipe.stock, recipe.operand, recipe.motion, 0, {"bunny", {}}, recipe.stockPrecision});
    auto restored = gaReadDemoReplay(text);
    check(restored.motion.operations.size() == recipe.motion.operations.size() && gaDemoReplay(restored) == text,
          "Bunny plan changed during replay round trip");
    GASpatialPreviewSession preview(std::make_shared<GACgalSpatialGeometryAdapter>(), {}, {},
                                    std::make_shared<GACgalSpatialMotionAdapter>());
    const auto drain = [&]
    {
        while (preview.pending())
        {
            preview.poll();
            preview.wait();
        }
        check(preview.error().empty(), "Preview failed to execute the carving recipe");
    };
    check(restored.stockPrecision == recipe.stockPrecision && preview.load(restored.stock, *restored.stockPrecision),
          "Cannot load generated stock");
    drain();
    check(recipe.motion.operations.size() >= 3, "Missing carving prefix");
    restored.motion.operations.resize(3);
    check(preview.runPoses(restored.operand, std::move(restored.motion)), "Cannot submit generated operations");
    drain();
    const auto state = preview.poseState();
    check(state.status == GASpatialPreviewPoseStatus::Completed && state.published == 3 &&
              state.report && state.report->publishedOperations.convexTranslations > 0 && state.report->totals.booleans > 0,
          "Generated placements and sweeps did not reach the CGAL worker");
}
template<class Predicate>
void pumpUntil(GASpatialPreviewSession& preview, GABunnyDemoController& controller, Predicate done)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(90);
    while (!done())
    {
        check(controller.active() || preview.pending(), "Bunny session stopped before the expected phase");
        check(std::chrono::steady_clock::now() < deadline, "Bunny session timeout");
        preview.poll();
        controller.advance();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void checkSession(const std::filesystem::path& target, GABunnyDemoSettings settings)
{
    struct RecordingBackend : GACgalSpatialGeometryAdapter
    {
        mutable std::optional<GAGeometryInputPrecision> stockImport;
        GASpatialGeometryResult importGeometry(const GADataObject& source, GAGeometryInputPrecision precision) const override
        {
            if (source.name() == "Bunny cube")
                stockImport = precision;
            return GACgalSpatialGeometryAdapter::importGeometry(source, precision);
        }
    };
    auto backend = std::make_shared<RecordingBackend>();
    GASpatialPreviewSession preview(backend, {}, {}, std::make_shared<GACgalSpatialMotionAdapter>());
    const auto owner = std::this_thread::get_id();
    GABunnyDemoController controller(preview);
    const auto drain = [&]
    {
        pumpUntil(preview, controller, [&] { return !controller.active() && !preview.pending(); });
    };
    check(!controller.start(target, {4, settings.policy}), "Invalid Bunny partition depth accepted");
    check(controller.start(target, settings) && !controller.start(target, settings), "Concurrent planning accepted");
    controller.cancel();
    drain();
    const auto& run = controller.report();
    const auto elapsed = [&](GADemoRunStage stage) { return run.phaseWallMs.at(static_cast<std::size_t>(stage)); };
    check(run.status == GADemoRunStatus::Cancelled && run.requestToSettledMs && elapsed(GADemoRunStage::Planning) &&
              !elapsed(GADemoRunStage::Loading), "Queued cancellation lost planning time");
    check(preview.frame().meshes.empty(), "Queued cancellation loaded stock");

    check(controller.start(target, settings), "Planning restart failed");
    controller.advance();
    controller.cancel();
    drain();
    check(preview.frame().meshes.empty() && controller.error().empty(), "Cancelled worker replaced stock");

    check(controller.start(target, settings), "Bunny prefix start failed");
    pumpUntil(preview, controller, [&] { return controller.cutting() && preview.poseState().published == 3; });
    check(preview.frame().meshes.size() == 8 && controller.statistics().targetFaces > 0,
          "Planned recipe did not pass through prepartitioning");
    controller.cancel();
    drain();
    check(run.metadata.scenario == "bunny" && run.status == GADemoRunStatus::Cancelled &&
              std::get<double>(run.metadata.parameters.at("tool_radius")) == settings.policy.toolRadius &&
              elapsed(GADemoRunStage::Cutting) && elapsed(GADemoRunStage::Partitioning),
          "Cancelled Bunny cut lost its accepted settings or phase timings");
    const auto stopped = preview.poseState();
    check(stopped.sourcePrecision == settings.policy.sourcePrecision && stopped.posePrecision == settings.policy.posePrecision,
          "Bunny cut used a different input precision than the planner");
    check(backend->stockImport == settings.policy.stockPrecision && controller.acceptedRecipe() &&
              controller.acceptedRecipe()->stockPrecision == backend->stockImport,
          "The recorded Bunny stock precision differs from the requested import");
    check(stopped.status == GASpatialPreviewPoseStatus::Cancelled && stopped.published == 3 && stopped.settled &&
              stopped.report && stopped.report->publishedOperations.convexTranslations > 0,
          "Cancelled Bunny run lost its published prefix");
    const auto frame = preview.frame();
    const auto sameFrame = [&]
    {
        const auto current = preview.frame();
        return current.meshes.size() == frame.meshes.size() &&
               std::equal(frame.meshes.begin(), frame.meshes.end(), current.meshes.begin(),
                          [](const auto& a, const auto& b) { return a.geometry == b.geometry; });
    };
    check(controller.start(target.string() + ".missing", settings), "Missing target did not reach the planner");
    drain();
    check(!controller.error().empty() && controller.statistics().targetFaces == 0 && sameFrame() &&
              preview.poseState().published == 3, "Planning failure disturbed the published preview");

    check(run.status == GADemoRunStatus::Failed && run.message == controller.error() &&
              elapsed(GADemoRunStage::Planning) && !elapsed(GADemoRunStage::Cutting),
          "Failed Bunny plan inherited the previous cutting time");

    Fixture corners(.82);
    // With this stock and tool only the eight corners have clearance.
    GAMeshCarvingPolicy cornerPolicy;
    cornerPolicy.orientation = GACarvingOrientation::FixedZ;
    cornerPolicy.toolRadius = .24;
    cornerPolicy.toolHeight = .32;
    cornerPolicy.lateralPitch = .3;
    cornerPolicy.layerPitch = .3;
    {
        std::promise<void> workerWakeup;
        auto ready = workerWakeup.get_future();
        GABunnyDemoController late(preview, [&]
        {
            if (std::this_thread::get_id() != owner)
                workerWakeup.set_value();
        });
        check(late.start(corners.path, {0, cornerPolicy}), "Cannot queue corner recipe");
        late.advance();
        check(ready.wait_for(std::chrono::seconds(10)) == std::future_status::ready && late.planning(),
              "Private planning completion did not wake the owner");
        late.cancel(); // Completion is ready, but the owner has not polled it yet.
        pumpUntil(preview, late, [&] { return !late.active(); });
    }
    check(sameFrame() && preview.poseState().published == 3, "A late plan overwrote the preview after Stop");

    check(controller.start(corners.path, {0, cornerPolicy}), "Cannot retry cancelled plan");
    pumpUntil(preview, controller, [&] { return controller.loading(); });
    controller.cancel();
    drain();
    check(sameFrame(), "Cancellation published a pending stock replacement");
    check(controller.start(corners.path, {1, cornerPolicy}), "Cannot start partition cancellation");
    pumpUntil(preview, controller, [&]
    {
        return controller.active() && !controller.planning() && !controller.loading() && !controller.cutting();
    });
    controller.cancel();
    drain();
    check(preview.poseState().published == 3 && preview.frame().meshes.size() == 1,
          "Cancelled partition continued into cutting");

    check(controller.start(corners.path, {0, cornerPolicy}), "Cannot restart after partition cancellation");
    drain();
    const auto completed = preview.poseState();
    check(controller.error().empty() && completed.status == GASpatialPreviewPoseStatus::Completed &&
              completed.published == 8 && completed.settled && preview.frame().meshes.size() == 1,
          "Unpartitioned Bunny workflow did not complete");
    check(run.status == GADemoRunStatus::Completed && elapsed(GADemoRunStage::Loading) &&
              elapsed(GADemoRunStage::Cutting) && !elapsed(GADemoRunStage::Recipe) &&
              !elapsed(GADemoRunStage::Partitioning), "Unpartitioned Bunny timings are incorrect");
    const auto carved = preview.frame().meshes.front().geometry;
    auto stock = gaMeshCarvingRecipe(corners.path, cornerPolicy).stock;
    check(preview.load(stock) && !controller.start(corners.path), "Controller replaced busy preview");
    controller.cancel(); // No Bunny run owns this load.
    drain();
    check(preview.poseState().published == 8 && preview.frame().meshes.size() == 1 &&
              preview.frame().meshes.front().geometry != carved,
          "Idle controller cancelled an independent load");
}
} // namespace
int main(int argc, char** argv)
{
    try
    {
        Fixture fixture;
        auto policy = gaBunnyDetailPolicy(0);
        policy.toolRadius = .3;
        policy.toolHeight = .4;
        policy.lateralPitch = .35;
        policy.layerPitch = .35;
        policy.stockPrecision = {23};
        policy.sourcePrecision = {40};
        policy.posePrecision = {7, 32};
        if (argc > 1 && std::string_view(argv[1]) == "--session")
        {
            policy.orientation = GACarvingOrientation::FixedZ;
            checkSession(argc > 2 ? std::filesystem::path(argv[2]) : fixture.path,
                         {1, argc > 2 ? gaBunnyDetailPolicy(0) : policy});
            return 0;
        }
        checkCylinderRings(fixture.path, policy);
        auto recipe = gaMeshCarvingRecipe(fixture.path, policy);
        verify(recipe);
        // The furthest rounded ring vertex has grid coordinates (11, 5, 8).
        check(std::abs(recipe.statistics.protectionRadius - std::sqrt(210.) / 40) < 1e-12,
              "Clearance used the radius of the unquantized tool");
        check(recipe.stockPrecision == policy.stockPrecision && recipe.motion.sourcePrecision == policy.sourcePrecision &&
                  recipe.motion.posePrecision == policy.posePrecision, "Generated recipe lost its precision");
        for (auto denominator : {1u, 6u})
        {
            auto invalid = policy;
            invalid.sourcePrecision = {denominator};
            bool rejected = false;
            try
            {
                (void)gaMeshCarvingRecipe(fixture.path, invalid);
            }
            catch (const std::invalid_argument&)
            {
                rejected = true;
            }
            check(rejected, "A collapsed or nonconvex quantized tool passed planning");
        }
        check(recipe.statistics.rotationCuts > 0 && recipe.statistics.targetFaces == 12, "Rotation planning missing");
        policy.cutDuringReorientation = false;
        auto noRotation = gaMeshCarvingRecipe(fixture.path, policy);
        verify(noRotation);
        check(noRotation.statistics.rotationCuts == 0 && noRotation.statistics.nonCuttingTurns > 0,
              "Non-cutting rotation submitted");
        policy.orientation = GACarvingOrientation::FixedZ;
        auto fixed = gaMeshCarvingRecipe(fixture.path, policy);
        verify(fixed);
        const auto& firstSweep = fixed.motion.operations.at(1);
        const double nextGridX = -1. + 2. / std::ceil(2. / policy.lateralPitch);
        check(firstSweep.translationEndpoints && firstSweep.translationEndpoints->from.x == -1. &&
                  firstSweep.translationEndpoints->to.x == nextGridX,
              "Planner replaced the original grid endpoint with a rounded coordinate");
        check(fixed.statistics.testedPositions * 3 == recipe.statistics.testedPositions, "Axis grid coverage wrong");
        Fixture thin(.005, .052895);
        auto thinPolicy = gaBunnyDetailPolicy(0);
        thinPolicy.orientation = GACarvingOrientation::FixedZ;
        const auto guarded = gaMeshCarvingRecipe(thin.path, thinPolicy);
        check(guarded.statistics.rejectedSweeps > 0, "Unsafe connecting segments not rejected");
        bool foundGuard = false;
        for (const auto& op : guarded.motion.operations)
        {
            const auto p = op.pose.translation;
            if (std::abs(p.y - 3. / 19) < 1e-12 && p.z == 0 && std::abs(std::abs(p.x) - 1. / 19) < 1e-12 &&
                op.operation == GASpatialMotionOperation::Placement)
                foundGuard = true;
        }
        check(foundGuard, "Safe endpoints were joined through the protected target");
        std::stop_source cancellation;
        cancellation.request_stop();
        check(gaMeshCarvingRecipe(fixture.path, policy, cancellation.get_token()).cancelled, "Pre-cancel ignored");
        auto bad = policy;
        bad.maximumGridPoints = 1;
        bool rejected = false;
        try
        {
            (void)gaMeshCarvingRecipe(fixture.path, bad);
        }
        catch (const std::invalid_argument&)
        {
            rejected = true;
        }
        check(rejected, "Grid budget ignored");
        bad = policy;
        bad.maximumOperations = 1;
        rejected = false;
        try
        {
            (void)gaMeshCarvingRecipe(fixture.path, bad);
        }
        catch (const std::invalid_argument&)
        {
            rejected = true;
        }
        check(rejected, "Operation budget ignored");
        Fixture emptyTarget;
        {
            std::ofstream verticesOnly(emptyTarget.path);
            verticesOnly << "OFF\n1 0 0\n0 0 0\n";
        }
        rejected = false;
        try
        {
            (void)gaMeshCarvingRecipe(emptyTarget.path, policy);
        }
        catch (const std::invalid_argument&)
        {
            rejected = true;
        }
        check(rejected, "Target without triangles accepted");
        verifyPrefix(std::move(fixed));
        if (argc > 1)
        {
            for (unsigned detail : {0u, 1u})
            {
                auto bunny = gaMeshCarvingRecipe(argv[1], gaBunnyDetailPolicy(detail));
                check(bunny.statistics.targetFaces == 69664 && bunny.statistics.rotationCuts > 0 &&
                          bunny.statistics.translationSweeps > 0, "Real Bunny planning failed");
                std::cout << (detail ? "Fine" : "Coarse") << ": " << bunny.motion.operations.size()
                          << " operations, " << bunny.statistics.translationSweeps << " sweeps, "
                          << bunny.statistics.rotationCuts << " turn samples" << std::endl;
                verifyPrefix(std::move(bunny));
            }
        }
        std::cout << "Clearance, budgets, cancellation and real CGAL prefix passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
