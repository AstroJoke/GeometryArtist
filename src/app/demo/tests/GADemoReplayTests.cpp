#include "GADemoReplay.h"
#include "GALegacyPoseCsv.h"
#include "GAMeshDataObject.h"
#include "GARandomDemoRecipe.h"
#include "GASphereDemoRecipe.h"
#ifdef GA_TEST_REPLAY_CGAL
#include "GACgalSpatialGeometryAdapter.h"
#include "GACgalSpatialMotionAdapter.h"
#endif

#include <algorithm>
#include <array>
#include <iostream>
#include <limits>
#include <locale>
#include <stdexcept>

namespace
{
void check(bool ok, const char* message)
{
    if (!ok)
        throw std::runtime_error(message);
}

template <class F> void rejected(F action)
{
    try
    {
        action();
    }
    catch (const std::invalid_argument&)
    {
        return;
    }
    throw std::runtime_error("Invalid replay accepted");
}

void checkMesh(const std::shared_ptr<const GADataObject>& original, const std::shared_ptr<const GADataObject>& copy)
{
    const auto a = dynamic_cast<const GAMeshDataObject&>(*original).view();
    const auto b = dynamic_cast<const GAMeshDataObject&>(*copy).view();
    check(a.vertexCount == b.vertexCount && a.indexCount == b.indexCount &&
              std::equal(a.positions, a.positions + 3 * a.vertexCount, b.positions) &&
              std::equal(a.indices, a.indices + a.indexCount, b.indices), "Replay changed mesh geometry");
}

GACuttingDemoRecipe mixedRecipe()
{
    auto recipe = gaSphereDemoRecipe({1, 0});
    recipe.metadata.scenario = "mixed";
    const auto poses = std::move(recipe.motion.waypoints);
    recipe.motion.waypoints.clear();
    recipe.motion.policy.mode = GASpatialPoseSequenceMode::ExplicitOperations;
    recipe.motion.operations = {
        {poses[0], GASpatialMotionOperation::Placement, {}},
        {poses[1], GASpatialMotionOperation::ConvexTranslation, {.12345678901234567, 0, 0}}};
    return recipe;
}

struct Comma : std::numpunct<char>
{
    char do_decimal_point() const override { return ','; }
};

GALegacyPoseCsv adjacentPoses()
{
    return gaReadLegacyPoseCsv("id,tx,ty,tz,qx,qy,qz,qw,cut,sweep\n"
                               "0,-3,7,1,0,0,0,1,0,0\n"
                               "1,18014398509481984,2,3,0,0,0,1,1,0\n"
                               "2,0.25,2,3,0,0,0,-1,1,1\n"
                               "3,10,2,3,0,0,0,1,1,0\n");
}

void adjacentSweeps()
{
    const auto base = gaSphereDemoRecipe({1, 0});
    const auto rows = adjacentPoses();
    const auto recipe = gaApplyLegacyMotionPoses(base, rows);
    const auto& ops = recipe.motion.operations;
    check(ops.size() == rows.rows.size() && !ops.front().cut && !ops[1].translationEndpoints &&
              !ops.back().translationEndpoints && ops.back().operation == GASpatialMotionOperation::Placement,
          "Adjacent placements were joined without a sweep flag");
    const auto& sweep = ops[2];
    check(sweep.cut && sweep.operation == GASpatialMotionOperation::ConvexTranslation && sweep.translationEndpoints &&
              sweep.translationEndpoints->from.x == rows.rows[1].pose.translation.x &&
              sweep.translationEndpoints->to.x == .25 && sweep.pose.translation.x == sweep.translationEndpoints->from.x &&
              sweep.pose.rotation.w == -1 && sweep.translation.x == 0,
          "Sweep lost the preceding position, current orientation or endpoint");
    const auto decoded = gaReadDemoReplay(gaDemoReplay(recipe));
    check(decoded.motion.operations[2].translationEndpoints && !decoded.motion.operations.front().cut &&
              !decoded.motion.operations.back().translationEndpoints, "Mixed sweep flags changed during replay");
    auto bad = rows;
    bad.rows[2].cut = false;
    rejected([&] { (void)gaApplyLegacyMotionPoses(base, bad); });
    bad = rows;
    bad.rows.front().sweep = bad.rows.front().cut = true;
    rejected([&] { (void)gaApplyLegacyMotionPoses(base, bad); });
    bad = rows;
    bad.rows[2].pose.rotation = {1, 0, 0, 0};
    rejected([&] { (void)gaApplyLegacyMotionPoses(base, bad); });
    bad = rows;
    bad.version = 1;
    rejected([&] { (void)gaApplyLegacyMotionPoses(base, bad); });
}

void legacyCsv()
{
    const std::string header = "id,tx,ty,tz,qx,qy,qz,qw,cut";
    const auto text = header + "\n0,0.125,0,0,0,0,0,2,1\n1,1,2,3,0,0,0,1,1\n";
    const auto rows = gaReadLegacyPoseCsv(text);
    check(rows.version == 1 && rows.rows.size() == 2 && rows.rows[0].pose.rotation.w == 2 &&
              rows.rows[0].pose.translation.x == .125,
          "CSV parsing changed stored coefficients");
    auto base = gaSphereDemoRecipe({1, 0});
    base.stockPrecision = GAGeometryInputPrecision{100};
    base.motion.sourcePrecision = GAGeometryInputPrecision{1000};
    base.motion.posePrecision = {1000, 1000000};
    const auto adapted = gaApplyLegacyStaticPoses(base, rows);
    check(adapted.stockPrecision == base.stockPrecision && adapted.motion.sourcePrecision == base.motion.sourcePrecision &&
              adapted.motion.posePrecision == base.motion.posePrecision && adapted.stock == base.stock && adapted.operand == base.operand && adapted.partitionDepth == 0 &&
              adapted.motion.waypoints.size() == 2 && adapted.motion.operations.empty() &&
              adapted.motion.parentToScene.steps.empty() &&
              adapted.motion.policy.mode == GASpatialPoseSequenceMode::IndependentPlacements &&
              adapted.metadata.scenario == "legacy_static_csv" && !adapted.metadata.parameters.contains("level"),
          "Legacy conversion changed sources or retained stale trajectory metadata");
    const auto roundTrip = gaReadDemoReplay(gaDemoReplay(adapted));
    check(roundTrip.motion.waypoints[0].rotation.w == 2 && roundTrip.motion.waypoints.size() == 2,
          "Converted replay lost CSV inputs");
    const auto v2 = gaReadLegacyPoseCsv(header + ",sweep\r\n0,0,0,0,0,0,0,1,0,0\r\n1,1,0,0,0,0,0,1,1,1\r\n");
    check(v2.version == 2 && !v2.rows[0].cut && v2.rows[1].sweep, "Mixed CSV flags not preserved by parser");
    rejected(
        [&]
        {
            (void)gaApplyLegacyStaticPoses(base, v2);
        });
    auto placements = v2;
    placements.rows.back().sweep = false;
    auto mixed = gaApplyLegacyPlacementPoses(base, placements);
    const auto checkFlags = [&](const GACuttingDemoRecipe& recipe)
    {
        check(recipe.motion.operations.size() == 2 && !recipe.motion.operations[0].cut &&
                  recipe.motion.operations[1].cut && recipe.motion.operations[1].pose.translation.x == 1,
              "Mixed placement order or cut flags changed");
    };
    checkFlags(mixed);
    check(mixed.metadata.scenario == "legacy_placement_csv" && mixed.stockPrecision == base.stockPrecision &&
              mixed.motion.sourcePrecision == base.motion.sourcePrecision && mixed.motion.posePrecision == base.motion.posePrecision,
          "Placement conversion lost template precision or provenance");
    checkFlags(gaReadDemoReplay(gaDemoReplay(mixed)));
    mixed.stockPrecision.reset();
    mixed.motion.sourcePrecision.reset();
    mixed.motion.posePrecision = {};
    const auto encoded = gaDemoReplay(mixed);
    check(encoded.starts_with("GA_CUTTING_DEMO 2\n"), "Mixed placement export lost cut flags");
    checkFlags(gaReadDemoReplay(encoded));
    mixed.motion.operations.front().operation = GASpatialMotionOperation::ConvexTranslation;
    rejected([&] { (void)gaDemoReplay(mixed); });
    rejected([&] { (void)gaApplyLegacyPlacementPoses(base, v2); });
    auto cutAndSweep = v2;
    cutAndSweep.rows.front().cut = true;
    rejected([&] { (void)gaApplyLegacyStaticPoses(base, cutAndSweep); });
    check(gaReadLegacyPoseCsv(std::string("\xef\xbb\xbf") + text).rows.size() == 2, "UTF-8 BOM unsupported");
    for (const auto& bad :
         {std::string{}, header, header + "\n\n", header + "\n1,0,0,0,0,0,0,1,1", header + "\n0,nan,0,0,0,0,0,1,1",
          header + "\n0,0,0,0,0,0,0,0,1", header + "\n0,0,0,0,0,0,0,1,2", header + "\n0,0,0,0,0,0,0,1,1,0",
          header + ",sweep\n0,0,0,0,0,0,0,1,1,1", header + ",sweep\n0,0,0,0,0,0,0,1,1,0\n1,1,0,0,1,0,0,0,1,1"})
        rejected(
            [&]
            {
                (void)gaReadLegacyPoseCsv(bad);
            });
    rejected(
        [&]
        {
            (void)gaReadLegacyPoseCsv(std::string(GAMaximumDemoReplayBytes + 1, 'x'));
        });
    std::stop_source stop;
    stop.request_stop();
    bool cancelled = false;
    try
    {
        (void)gaReadLegacyPoseCsv(text, stop.get_token());
    }
    catch (const std::runtime_error&)
    {
        cancelled = true;
    }
    check(cancelled, "Cancelled CSV parse continued");
    const auto old = std::locale();
    std::locale::global(std::locale(old, new Comma));
    const auto localized = gaReadLegacyPoseCsv(text);
    std::locale::global(old);
    check(localized.rows[0].pose.translation.x == .125, "CSV depends on process locale");
}

void format()
{
    const auto sphere = gaSphereDemoRecipe();
    const auto random = gaRandomDemoRecipe({.seed = 123, .poses = 3});
    GACuttingDemoRecipe randomCuts{random.stock, random.operand, random.motion, random.settings.partitionDepth,
                                   {"random", {{"seed", std::uint64_t(random.settings.seed)}}}};
    randomCuts.motion.waypoints[0].rotation = {0, 0, 0, 2};
    randomCuts.metadata.parameters["label"] = std::string("quoted \"mesh\" with \\ and\na newline");
    randomCuts.metadata.parameters["limit"] = std::numeric_limits<std::uint64_t>::max();
    randomCuts.metadata.parameters["flag"] = false;
    for (const auto* recipe : std::array<const GACuttingDemoRecipe*, 2>{&sphere, &randomCuts})
    {
        const auto text = gaDemoReplay(*recipe);
        const auto old = std::locale();
        std::locale::global(std::locale(old, new Comma));
        const auto copy = gaReadDemoReplay(text);
        const auto canonical = gaDemoReplay(copy);
        std::locale::global(old);
        check(text.starts_with("GA_CUTTING_DEMO 1\n") && canonical == text &&
                  recipe->metadata.scenario == copy.metadata.scenario && recipe->metadata.parameters == copy.metadata.parameters &&
                  recipe->partitionDepth == copy.partitionDepth && copy.motion.waypoints.size() == recipe->motion.waypoints.size(),
              "Independent placement replay changed");
        checkMesh(recipe->stock, copy.stock);
        checkMesh(recipe->operand, copy.operand);
    }
    check(gaReadDemoReplay(gaDemoReplay(randomCuts)).motion.waypoints.front().rotation.w == 2,
          "Replay normalized a stored quaternion");
    const auto mixed = mixedRecipe();
    const auto text = gaDemoReplay(mixed);
    const auto restored = gaReadDemoReplay(text);
    check(restored.motion.operations.size() == 2 &&
              restored.motion.operations[1].operation == GASpatialMotionOperation::ConvexTranslation &&
              restored.motion.operations[1].translation.x == .12345678901234567 && gaDemoReplay(restored) == text,
          "Explicit operation order or submitted displacement changed");

    const auto corrupt = [&](std::string_view field, std::string_view replacement)
    {
        auto bad = text;
        bad.replace(bad.find(field), field.size(), replacement);
        rejected([&] { (void)gaReadDemoReplay(bad); });
    };
    corrupt("GA_CUTTING_DEMO 1", "GA_CUTTING_DEMO 99");
    corrupt("STOCK\n8 36", "STOCK\n4097 36");
    corrupt("0 2 1\n", "8 2 1\n");
    corrupt("OPERATIONS 2 32", "OPERATIONS 100001 100001");
    corrupt("OPERATIONS 2 32", "OPERATIONS 2 1");
    corrupt("T ", "X ");
    corrupt("\nP ", "\nP 0 0 0 0 0 0 0 ");
    corrupt("END", "END extra");
    rejected([&] { (void)gaReadDemoReplay(text.substr(0, text.size() / 2)); });
    auto invalid = mixed;
    invalid.motion.operations[0].translation.x = 1;
    rejected([&] { (void)gaDemoReplay(invalid); });
    invalid = sphere;
    invalid.motion.parentToScene.from = {1};
    rejected([&] { (void)gaDemoReplay(invalid); });
    invalid = sphere;
    invalid.motion.policy.sampling.maximumTranslationStep *= 2;
    rejected([&] { (void)gaDemoReplay(invalid); });
}

void endpointFormat()
{
    auto recipe = mixedRecipe();
    auto& sweep = recipe.motion.operations.back();
    sweep.translation = {};
    sweep.translationEndpoints = GASpatialTranslationEndpoints{{0x1p54, -3.5, .125}, {.25, .12345678901234567, -7}};
    for (unsigned version : {3u, 4u, 5u})
    {
        if (version >= 4)
        {
            recipe.stockPrecision = GAGeometryInputPrecision{0};
            recipe.motion.sourcePrecision = GAGeometryInputPrecision{8};
            recipe.motion.posePrecision = {0, 16};
        }
        if (version == 5)
            recipe.stockPrecision.reset();
        const auto text = gaDemoReplay(recipe);
        const auto copy = gaReadDemoReplay(text);
        const auto& endpoints = copy.motion.operations.back().translationEndpoints;
        check(text.starts_with("GA_CUTTING_DEMO " + std::to_string(version) + "\n") &&
                  endpoints && endpoints->from.x == 0x1p54 && endpoints->from.y == -3.5 && endpoints->from.z == .125 &&
                  endpoints->to.x == .25 && endpoints->to.y == .12345678901234567 && endpoints->to.z == -7 &&
                  !copy.motion.operations.front().translationEndpoints && copy.stockPrecision == recipe.stockPrecision &&
                  copy.motion.sourcePrecision == recipe.motion.sourcePrecision && copy.motion.posePrecision == recipe.motion.posePrecision &&
                  gaDemoReplay(copy) == text, "Endpoint replay changed coordinates, precision or schema");
    }
    const auto text = gaDemoReplay(recipe);
    const auto sweepRow = text.rfind("\nT ");
    check(sweepRow != std::string::npos, "Missing encoded sweep");
    const auto beforeSweep = text.substr(0, sweepRow + 1);
    for (const auto* row : {"T 0 0 0 0 0 0 1 0 0 0 1 2",
                            "T 0 0 0 0 0 0 1 0 0 0 1 1 1 2 3 4 5",
                            "T 0 0 0 0 0 0 1 0 0 0 1 1 1 2 3 4 5 nan",
                            "T 0 0 0 0 0 0 1 1 0 0 1 1 0 0 0 1 0 0",
                            "T 0 0 0 0 0 0 1 0 0 0 0 1 0 0 0 1 0 0",
                            "P 0 0 0 0 0 0 1 0 0 0 1 1 0 0 0 1 0 0"})
        rejected([&] { (void)gaReadDemoReplay(beforeSweep + row + "\nEND\n"); });
    sweep.translation.x = 1;
    rejected([&] { (void)gaDemoReplay(recipe); });
    sweep.translation.x = 0;
    sweep.translationEndpoints->from.z = std::numeric_limits<double>::infinity();
    rejected([&] { (void)gaDemoReplay(recipe); });
}

void precisionFormat()
{
    using MeshPrecision = std::optional<GAGeometryInputPrecision>;
    const std::array<MeshPrecision, 3> policies{std::nullopt, GAGeometryInputPrecision{},
                                              GAGeometryInputPrecision{std::numeric_limits<std::uint32_t>::max()}};
    for (auto recipe : {mixedRecipe(), gaSphereDemoRecipe({1, 0})})
        for (auto stock : policies)
            for (auto tool : policies)
                for (ga::coordinates::PoseInputPrecision pose : {ga::coordinates::PoseInputPrecision{}, {17, 31}})
                {
                    recipe.stockPrecision = stock;
                    recipe.motion.sourcePrecision = tool;
                    recipe.motion.posePrecision = pose;
                    const auto text = gaDemoReplay(recipe);
                    const auto copy = gaReadDemoReplay(text);
                    check(copy.stockPrecision == stock && copy.motion.sourcePrecision == tool &&
                              copy.motion.posePrecision == pose && gaDemoReplay(copy) == text,
                          "Replay changed the input precision policy");
                }
    auto recipe = mixedRecipe();
    recipe.stockPrecision = GAGeometryInputPrecision{2};
    recipe.motion.sourcePrecision = GAGeometryInputPrecision{0};
    recipe.motion.posePrecision = {8, 16};
    const auto text = gaDemoReplay(recipe);
    const std::string header = "GA_CUTTING_DEMO 4\n0\nPRECISION 2 0 8 16\n";
    check(text.starts_with(header), "Explicit precision header changed");
    for (const auto* bad : {"2 0 8", "-1 0 8 16", "2 0 8 4294967296", "inherit 0 8 16", "2 0 8 16 1"})
        rejected([&] { (void)gaReadDemoReplay("GA_CUTTING_DEMO 4\n0\nPRECISION " + std::string(bad) +
                                             "\n" + text.substr(header.size())); });
    recipe.stockPrecision.reset();
    const auto partial = gaDemoReplay(recipe);
    check(partial.starts_with("GA_CUTTING_DEMO 5\n0\nPRECISION inherit 0 8 16\n"),
          "Replay did not distinguish inherited and explicit zero precision");
}

#ifdef GA_TEST_REPLAY_CGAL
std::vector<std::array<float, 3>> cut(const GACuttingDemoRecipe& recipe, bool background = false,
                                      GAGeometryInputPrecision backendPrecision = {})
{
    GASpatialPreviewSession preview(std::make_shared<GACgalSpatialGeometryAdapter>(backendPrecision), {}, {},
                                    std::make_shared<GACgalSpatialMotionAdapter>());
    GACuttingDemoController controller(preview);
    const bool started = background ? controller.startBackground([&](std::stop_token) { return recipe; }, recipe.metadata)
                                    : controller.start([&] { return recipe; });
    check(started, "Replay fixture rejected");
    while (controller.active() || preview.pending())
    {
        preview.poll();
        controller.advance();
        preview.wait();
    }
    check(controller.report().status == GADemoRunStatus::Completed &&
              preview.poseState().published == recipe.motion.waypoints.size() + recipe.motion.operations.size(),
          "Replay did not publish all cuts");
    check(preview.poseState().sourcePrecision == recipe.motion.sourcePrecision &&
              preview.poseState().posePrecision == recipe.motion.posePrecision,
          "Replay precision did not reach the cutting session");
    std::vector<std::array<float, 3>> points;
    for (const auto& mesh : preview.frame().meshes)
        for (const auto& vertex : mesh.geometry->triangles)
            points.push_back({vertex.position[0], vertex.position[1], vertex.position[2]});
    std::sort(points.begin(), points.end());
    check(!points.empty(), "Empty cut result");
    return points;
}
void adjacentSweepRequest()
{
    auto base = gaSphereDemoRecipe({1, 0});
    base.motion.posePrecision = {0, 16};
    const auto recipe = gaReadDemoReplay(gaDemoReplay(gaApplyLegacyMotionPoses(base, adjacentPoses())));
    GACgalSpatialGeometryAdapter geometry;
    const auto cube = geometry.importGeometry(*recipe.stock);
    check(cube.geometry && cube.geometry->bounds(), "Adjacent sweep fixture has no bounds");
    const auto& motion = recipe.motion;
    GASpatialPoseSequence sequence(cube.geometry, motion.sourceFrame, motion.parentToScene, motion.operations,
                                   motion.policy.maximumSamples, motion.posePrecision);
    const auto request = sequence.request(2);
    check(request.translationEndpoints && request.translationEndpoints->from.x == 0x1p54 &&
              request.translationEndpoints->to.x == .25 && request.localToScene.steps.front().precision == motion.posePrecision,
          "Sequence lost the input endpoints or placement precision");
    GACgalSpatialMotionAdapter backend;
    const auto swept = backend.prepare(request);
    const double expectedMinX = cube.geometry->bounds()->min[0] + .25;
    check(swept.geometry && swept.geometry->bounds() && swept.geometry->bounds()->min[0] == expectedMinX,
          "Sweep missed the fractional endpoint");
}
void replayEndpointCut()
{
    auto recipe = gaSphereDemoRecipe({1, 0});
    recipe.operand = recipe.stock;
    recipe.motion.policy.mode = GASpatialPoseSequenceMode::ExplicitOperations;
    recipe.motion.waypoints.clear();
    GASpatialPoseOperation sweep{{{0x1p54, 0, 0}, {}}, GASpatialMotionOperation::ConvexTranslation};
    sweep.translationEndpoints = GASpatialTranslationEndpoints{{0x1p54, 0, 0}, {.25, 0, 0}};
    recipe.motion.operations = {sweep};
    const auto points = cut(gaReadDemoReplay(gaDemoReplay(recipe)), true);
    check(points.front()[0] == -1.f && points.back()[0] == -.75f,
          "Replayed sweep failed to leave the quarter-unit stock strip");
}
void precisionCuts()
{
    auto recipe = gaSphereDemoRecipe({1, 0});
    const auto cube = dynamic_cast<const GAMeshDataObject&>(*recipe.stock).view();
    auto box = [&](double halfX, double halfYZ)
    {
        std::vector<double> positions(cube.positions, cube.positions + 3 * cube.vertexCount);
        for (std::size_t i = 0; i < positions.size(); ++i)
            positions[i] *= i % 3 == 0 ? halfX : halfYZ;
        auto mesh = std::make_shared<GAMeshDataObject>("Box");
        check(mesh->setData({positions.data(), cube.vertexCount, cube.indices, cube.indexCount}), "Invalid test box");
        return mesh;
    };
    recipe.operand = box(.61, 2);
    recipe.stock = box(1.26, 1);
    recipe.motion.waypoints = {{{1.13, 0, 0}, {0, 0, 0, 1}}};
    recipe.stockPrecision = GAGeometryInputPrecision{4};
    recipe.motion.sourcePrecision = GAGeometryInputPrecision{4};
    recipe.motion.posePrecision = {4, 16};
    for (bool background : {false, true})
    {
        auto points = cut(gaReadDemoReplay(gaDemoReplay(recipe)), background, {2});
        check(points.front()[0] == -1.25f && points.back()[0] == .75f, "Wrong bounds after precision replay");
    }
    recipe.stockPrecision.reset();
    recipe.motion.sourcePrecision = GAGeometryInputPrecision{};
    auto points = cut(gaReadDemoReplay(gaDemoReplay(recipe)), true, {2});
    check(points.front()[0] == -1.5f && points.back()[0] == .64f, "Mixed inheritance changed the cut bounds");
}
#endif
} // namespace

int main([[maybe_unused]] int argc, [[maybe_unused]] char** argv)
{
    try
    {
#ifdef GA_TEST_REPLAY_CGAL
        if (argc == 2 && std::string_view(argv[1]) == "--cuts")
        {
            for (const auto& recipe : {gaSphereDemoRecipe({1, 0}), mixedRecipe()})
                check(cut(recipe) == cut(gaReadDemoReplay(gaDemoReplay(recipe))), "Replay produced different geometry");
            adjacentSweepRequest();
            replayEndpointCut();
            precisionCuts();
            return 0;
        }
#endif
        legacyCsv();
        adjacentSweeps();
        format();
        precisionFormat();
        endpointFormat();
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
