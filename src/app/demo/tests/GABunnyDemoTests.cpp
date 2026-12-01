#include "GAMeshCarvingRecipe.h"
#include "GACgalSpatialGeometryAdapter.h"
#include "GACgalSpatialMotionAdapter.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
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
void verify(const GAMeshCarvingRecipe& recipe)
{
    check(!recipe.cancelled && !recipe.motion.operations.empty(), "No carving plan");
    check(recipe.motion.waypoints.empty() && recipe.motion.policy.mode == GASpatialPoseSequenceMode::ExplicitOperations,
          "Not explicit operations");
    std::size_t sweeps = 0;
    for (const auto& op : recipe.motion.operations)
    {
        const auto a = op.pose.translation;
        const long double begin[] = {a.x, a.y, a.z};
        const long double delta[] = {op.translation.x, op.translation.y, op.translation.z};
        long double distance2 = 0;
        unsigned varying = 0;
        for (unsigned i = 0; i < 3; ++i)
        {
            varying += delta[i] != 0;
            const long double end = begin[i] + delta[i];
            const auto lo = std::min(begin[i], end), hi = std::max(begin[i], end);
            const auto gap = std::max({0.L, -.15L - hi, lo - .15L});
            distance2 += gap * gap;
        }
        // These translations are axis-aligned, allowing an independent analytic segment-to-box check.
        check(varying <= 1, "Unexpected non-axis sweep");
        check(distance2 > recipe.statistics.protectionRadius * recipe.statistics.protectionRadius,
              "Operation cuts protected target");
        if (op.operation == GASpatialMotionOperation::ConvexTranslation)
            ++sweeps;
        else
            check(varying == 0, "Placement has displacement");
    }
    check(sweeps == recipe.statistics.translationSweeps && sweeps > 0, "Sweeps missing or miscounted");
}
void verifyPrefix(GAMeshCarvingRecipe recipe)
{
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
    check(preview.load(recipe.stock), "Cannot load generated stock");
    drain();
    check(recipe.motion.operations.size() >= 3, "Missing carving prefix");
    recipe.motion.operations.resize(3);
    check(preview.runPoses(recipe.operand, std::move(recipe.motion)), "Cannot submit generated operations");
    drain();
    const auto state = preview.poseState();
    check(state.status == GASpatialPreviewPoseStatus::Completed && state.published == 3 &&
              state.report && state.report->publishedOperations.convexTranslations > 0 && state.report->totals.booleans > 0,
          "Generated placements and sweeps did not reach the CGAL worker");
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
        auto recipe = gaMeshCarvingRecipe(fixture.path, policy);
        verify(recipe);
        check(recipe.statistics.rotationCuts > 0 && recipe.statistics.targetFaces == 12, "Rotation planning missing");
        policy.cutDuringReorientation = false;
        auto noRotation = gaMeshCarvingRecipe(fixture.path, policy);
        verify(noRotation);
        check(noRotation.statistics.rotationCuts == 0 && noRotation.statistics.nonCuttingTurns > 0,
              "Non-cutting rotation submitted");
        policy.orientation = GACarvingOrientation::FixedZ;
        auto fixed = gaMeshCarvingRecipe(fixture.path, policy);
        verify(fixed);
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
