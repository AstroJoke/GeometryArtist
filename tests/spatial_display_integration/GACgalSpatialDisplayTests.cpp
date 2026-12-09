#include "GACgalGeometryTestMeshes.h"
#include "GACgalMeshInputRepairer.h"
#include "GASpatialSolidExportPreparation.h"
#include "GACgalSpatialGeometryAdapter.h"
#include "GACgalSpatialMotionAdapter.h"
#include "GASpatialBooleanSession.h"
#include "GASpatialDisplayBridge.h"
#include "GASpatialPreviewSession.h"
#include "GASpatialJogSession.h"
#include "GASpatialPoseReportWriter.h"

#include <algorithm>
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
void solidExportPreparation()
{
    GACgalSpatialGeometryAdapter backend;
    GACgalMeshInputRepairer repairer;
    GAMeshInputRepairOptions options;
    options.repairSelfIntersections = true;
    const auto rebuilt = gaPrepareSpatialSolidExport(penetratedCube(), backend, &repairer, options);
    require(rebuilt.mesh && rebuilt.repair && rebuilt.repair->selfIntersectionIterations > 0,
            "Repaired export did not reconstruct the intersecting surface");
    const auto plain = gaPrepareSpatialSolidExport(cube(), backend);
    require(plain.mesh && !plain.repair, "Strict export silently repaired input");
    auto source = cube();
    const auto view = source->view();
    std::vector<double> points(view.positions, view.positions + view.vertexCount * CoordinateCount);
    std::vector<std::uint32_t> triangles(view.indices, view.indices + view.indexCount);
    triangles.insert(triangles.end(), {0, 0, 1});
    bool rejected = false;
    try
    {
        (void)gaPrepareSpatialSolidExport(mesh(points, triangles), backend);
    }
    catch (const std::runtime_error&)
    {
        rejected = true;
    }
    require(rejected, "Strict export accepted a degenerate triangle");
    auto cleaned = gaPrepareSpatialSolidExport(mesh(points, triangles), backend, &repairer);
    require(cleaned.mesh && cleaned.repair && cleaned.repair->removedDegenerateTriangles == 1,
            "Requested export cleanup missing");
    auto original = backend.importGeometry(*source);
    auto repaired = backend.importGeometry(*cleaned.mesh);
    auto difference = backend.createWorker(original.geometry)->difference(repaired.geometry);
    require(difference.status == GAGeometryStatus::Success && !difference.geometry->bounds(),
            "Cleanup changed the fixture solid");
    difference = backend.createWorker(repaired.geometry)->difference(original.geometry);
    require(difference.status == GAGeometryStatus::Success && !difference.geometry->bounds(),
            "Cleanup lost fixture volume");
    GASpatialMotionRequest placed;
    placed.source = original.geometry;
    constexpr double UnrepresentableOffset = 1e20;
    placed.localToScene.steps = {{{{UnrepresentableOffset, 0, 0}, {}}, false}};
    auto moved = GACgalSpatialMotionAdapter().prepare(placed);
    require(moved.status == GAGeometryStatus::Success, "Native placement failed");
    for (bool repair : {false, true})
    {
        rejected = false;
        try
        {
            (void)gaPrepareSpatialSolidExport(GASpatialMeshSnapshot::fromGeometry(moved.geometry).build(), backend,
                                              repair ? &repairer : nullptr);
        }
        catch (const std::runtime_error&)
        {
            rejected = true;
        }
        require(rejected, "Collapsed export was accepted as a valid solid");
    }
    placed.source = moved.geometry;
    placed.localToScene.steps.front().inverted = true;
    auto restored = GACgalSpatialMotionAdapter().prepare(placed);
    difference = backend.createWorker(original.geometry)->difference(restored.geometry);
    require(difference.status == GAGeometryStatus::Success && !difference.geometry->bounds(),
            "Export failure damaged native source");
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
void resultSnapshot()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    GASpatialPreviewSession model(backend);
    const auto drain = [&]
    {
        while (model.pending())
        {
            model.poll();
            model.wait();
        }
    };
    require(model.load(cube(0, 2)), "Snapshot stock load");
    bool rejected = false;
    try
    {
        (void)model.captureMesh();
    }
    catch (const std::logic_error&)
    {
        rejected = true;
    }
    require(rejected, "Busy snapshot accepted");
    drain();
    require(model.subdivide(1), "Snapshot partition");
    drain();
    require(model.subtract(cube(-1, 1)), "Snapshot deletion");
    drain();
    const auto captured = model.captureMesh();
    require(captured.bodyCount() == 7, "Deleted leaf was exported");
    auto output = std::async(std::launch::async,
                             [captured]
                             {
                                 return captured.build();
                             })
                      .get();
    require(output->vertexCount() == 56 && output->indexCount() == 252 &&
                std::abs(signedVolume(*output) - 7.0) < VolumeTolerance,
            "Exported partitions lost faces, winding or volume");
    require(model.subtract(cube(-2, 3)), "Full deletion rejected");
    drain();
    require(model.captureMesh().bodyCount() == 0 && model.captureMesh().build()->empty(),
            "Empty scene exports stale leaves");
    auto retained = std::async(std::launch::async,
                               [captured]
                               {
                                   return captured.build();
                               })
                        .get();
    require(retained->vertexCount() == 56 && std::abs(signedVolume(*retained) - 7.0) < VolumeTolerance,
            "Later cuts modified captured geometry");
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
    require(!model.runPoses(cube(0, 1), {}), "Static-only preview accepted motion");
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
void stockImportPrecision()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>(GAGeometryInputPrecision{2});
    GASpatialPreviewSession preview(backend);
    std::shared_ptr<const GADataObject> source = cube(-0.375, 0.6875);
    const auto settle = [&]
    {
        while (preview.pending())
        {
            preview.poll();
            preview.wait();
        }
    };
    const auto checkBounds = [&](double low, double high)
    {
        const auto bounds = preview.bounds();
        require(bounds && bounds->min[0] == low && bounds->max[0] == high, "Incorrect stock import precision");
    };
    GAGeometryInputPrecision precision{4};
    require(preview.load(source, precision), "Submit stock with explicit grid");
    precision.coordinateDenominator = 0;
    settle();
    require(preview.error().empty(), "Explicit grid import failed");
    checkBounds(-0.5, 0.75);
    require(preview.load(source, precision), "Submit binary64 stock");
    settle();
    require(preview.error().empty(), "Explicit binary64 import failed");
    checkBounds(-0.375, 0.6875);
    require(preview.load(source), "Submit stock with backend default");
    settle();
    require(preview.error().empty(), "Default precision import failed");
    checkBounds(-0.5, 0.5);
    const auto frame = preview.frame();
    require(preview.load(cube(0, 0.125), {1}), "Submit stock that collapses on the grid");
    settle();
    require(!preview.error().empty() && preview.frame().meshes.at(0).geometry == frame.meshes.at(0).geometry,
            "Failed quantized import replaced the stock");
    checkBounds(-0.5, 0.5);
}
void operandImportPrecision()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>(GAGeometryInputPrecision{2});
    GASpatialPreviewSession model(backend, {}, {}, std::make_shared<GACgalSpatialMotionAdapter>(), {true});
    const auto settle = [&]
    {
        while (model.pending())
        {
            model.poll();
            model.wait();
        }
    };
    constexpr double ToolSide = 0.6875, Travel = 0.125;
    std::shared_ptr<const GADataObject> cutter = cube(0, ToolSide);
    ga::coordinates::RigidPose end;
    end.translation.x = Travel;
    const auto run = [&](GASpatialPreviewMotion motion, double side)
    {
        require(model.load(cube(0, 2)), "Load stock for operand precision");
        settle();
        const auto precision = motion.sourcePrecision;
        require(model.runPoses(cutter, motion), "Submit operand with requested precision");
        motion.sourcePrecision = GAGeometryInputPrecision{1};
        settle();
        const auto state = model.poseState();
        require(state.status == GASpatialPreviewPoseStatus::Completed && state.published == 2 &&
                    state.sourcePrecision == precision, "Lost operand precision during preparation");
        const double volume = signedVolume(*model.captureMesh().build());
        require(std::abs(volume - (8 - side * side * (side + Travel))) < VolumeTolerance,
                "Cut used the wrong tool dimensions or quantized its travel");
        const auto operand = model.captureOperand();
        const auto bounds = operand ? operand->request().source->bounds() : std::nullopt;
        require(bounds && bounds->max[0] == side, "Published tool has wrong dimensions");
    };
    GASpatialPreviewMotion sampled;
    sampled.waypoints = {{}, end};
    sampled.policy.sampling.maximumTranslationStep = Travel;
    sampled.sourcePrecision = GAGeometryInputPrecision{4};
    run(sampled, 0.75);
    GASpatialPreviewMotion mixed;
    mixed.policy.mode = GASpatialPoseSequenceMode::ExplicitOperations;
    mixed.operations = {{{}, GASpatialMotionOperation::Placement, {}},
                        {{}, GASpatialMotionOperation::ConvexTranslation, {Travel, 0, 0}}};
    mixed.sourcePrecision = GAGeometryInputPrecision{};
    run(mixed, ToolSide);
    mixed.sourcePrecision.reset();
    run(mixed, 0.5);

    const auto frame = model.frame();
    const auto publishedSource = model.captureOperand()->request().source;
    mixed.sourcePrecision = GAGeometryInputPrecision{1};
    require(model.runPoses(cube(0, 0.125), mixed), "Submit tool that collapses on the grid");
    settle();
    const auto failed = model.poseState();
    require(failed.status == GASpatialPreviewPoseStatus::Failed && !model.error().empty() && failed.published == 0 &&
                failed.sourcePrecision == mixed.sourcePrecision, "Collapsed tool started a pose sequence");
    const auto retained = model.captureOperand();
    require(frame.meshes.at(0).geometry == model.frame().meshes.at(0).geometry &&
                retained && retained->request().source == publishedSource, "Failed import changed the stock or tool");
}
void poseInputPrecision()
{
    auto geometry = std::make_shared<GACgalSpatialGeometryAdapter>();
    auto motion = std::make_shared<GACgalSpatialMotionAdapter>();
    GASpatialPreviewSession preview(geometry, {}, {}, motion, {true});
    const auto settle = [&]
    {
        while (preview.pending())
        {
            preview.poll();
            preview.wait();
        }
    };
    const ga::coordinates::PoseInputPrecision precision{4, 1};
    const ga::coordinates::RigidPose start{{0.875, 0, 0}, {0, 0, 0.6, 0.8}};
    auto end = start;
    end.translation.x = 1.375;
    for (bool sweep : {false, true})
    {
        require(preview.load(cube(0, 2)), "Load stock for pose precision");
        settle();
        GASpatialPreviewMotion request;
        request.posePrecision = precision;
        // The parent edge keeps its own precision while the sampled tool edge uses the request grid.
        request.parentToScene.steps.push_back({{{0.0625, 0, 0}, {}}, false, {}});
        if (sweep)
        {
            request.policy.mode = GASpatialPoseSequenceMode::ExplicitOperations;
            request.operations = {{start, GASpatialMotionOperation::ConvexTranslation, {0.375, 0, 0}}};
        }
        else
        {
            request.waypoints = {start, end};
            request.policy.sampling.maximumTranslationStep = 0.5;
        }
        require(preview.runPoses(cube(0, 1), request), "Submit precise pose cut");
        request.posePrecision = {};
        settle();
        const auto state = preview.poseState();
        require(state.status == GASpatialPreviewPoseStatus::Completed && state.posePrecision == precision &&
                    state.published == (sweep ? 1u : 2u), "Pose precision lost during execution");
        // The quaternion rounds to (0,0,1,1), a 90-degree rotation about Z.
        require(std::abs(signedVolume(*preview.captureMesh().build()) - 6.5) < VolumeTolerance,
                "Incorrect stock volume after quantized motion");
        const auto tool = preview.captureOperand();
        require(tool.has_value(), "Missing published operand");
        const auto placed = tool->prepare(*motion);
        require(placed.status == GAGeometryStatus::Success && placed.geometry, "Invalid published endpoint");
        const auto bounds = placed.geometry->bounds();
        require(bounds && bounds->min[0] == 0.5625 && bounds->max[0] == 1.5625 &&
                    bounds->min[1] == 0 && bounds->max[1] == 1, "Published tool lost rotation or translation precision");
        const auto overlay = preview.operandDisplay();
        require(overlay && overlay->model.elements[12] == 1.5625f && std::abs(overlay->model.elements[0]) < 1e-6 &&
                    std::abs(overlay->model.elements[1] - 1) < 1e-6, "Wireframe disagrees with cut endpoint");
    }
    const auto frame = preview.frame();
    GASpatialPreviewMotion invalid;
    invalid.posePrecision = precision;
    invalid.waypoints = {{{1e18, 0, 0}, {}}};
    require(preview.runPoses(cube(0, 1), invalid), "Submit unrepresentable pose");
    settle();
    require(preview.poseState().status == GASpatialPreviewPoseStatus::Failed && preview.poseState().published == 0 &&
                preview.frame().meshes.at(0).geometry == frame.meshes.at(0).geometry,
            "Invalid quantized translation published a cut");
}

void posePreview()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    GASpatialPreviewSession model(backend, {}, {}, std::make_shared<GACgalSpatialMotionAdapter>());
    const auto drainPreview = [&]
    {
        while (model.pending())
        {
            model.poll();
            model.wait();
        }
    };
    require(model.poseState().status == GASpatialPreviewPoseStatus::Idle, "Unexpected initial pose state");
    require(model.load(cube(0, 2)), "Pose stock rejected");
    drainPreview();
    std::shared_ptr<const GADataObject> cutter = cube(-1, 1);
    GASpatialPreviewMotion motion;
    ga::coordinates::RigidPose end;
    end.translation = {.5, 0, 0};
    end.rotation = ga::coordinates::axisAngle({0, 0, 1}, .2);
    motion.waypoints = {{}, end};
    motion.policy.sampling.maximumTranslationStep = .25;
    motion.policy.sampling.maximumRotationStepRadians = .2;
    const auto stockFrame = model.frame();
    auto request = motion;
    require(model.runPoses(cutter, request), "Pose command rejected");
    require(model.poseState().status == GASpatialPreviewPoseStatus::Preparing, "Pose command not preparing");
    request.waypoints.clear();
    require(!model.load(cube(0, 2)) && !model.subtract(cutter) && !model.subdivide(1), "Pose failed to reserve scene");
    drainPreview();
    const auto state = model.poseState();
    require(model.error().empty() && state.status == GASpatialPreviewPoseStatus::Completed && state.planned == 3 &&
                state.published == 3 && state.report && state.report->totals.booleans > 0,
            "Pose result/report missing");
    require(state.latest && state.latest->index == 2, "Last pose progress missing");
    auto frame = model.frame();
    require(frame.meshes.size() == 1 && frame.meshes.front().geometry != stockFrame.meshes.front().geometry,
            "Preview still displays the stock from before the pose sequence");
    auto invalid = motion;
    invalid.policy.sampling.maximumTranslationStep = 0;
    require(model.runPoses(cutter, invalid), "Invalid pose request not sent for validation");
    drainPreview();
    require(model.poseState().status == GASpatialPreviewPoseStatus::Failed && !model.poseState().report &&
                !model.error().empty(),
            "Sampling failure missing");
    require(frame.meshes[0].geometry == model.frame().meshes[0].geometry, "Sampling failure changed scene");
    require(model.runPoses(cutter, motion), "Prestart cancellation fixture");
    model.cancel();
    drainPreview();
    require(model.poseState().status == GASpatialPreviewPoseStatus::Cancelled && model.poseState().published == 0 &&
                !model.poseState().report,
            "Cancelled preparation published cuts");
    require(model.load(cube(0, 2)), "Prefix fixture reload");
    drainPreview();
    const auto reloaded = model.frame();
    require(model.runPoses(cutter, motion), "Prefix fixture start");
    while (model.poseState().published == 0 && model.pending())
    {
        model.poll();
        model.wait();
    }
    require(model.poseState().status == GASpatialPreviewPoseStatus::Running && model.poseState().published == 1, "First sample not observed independently");
    model.cancel();
    drainPreview();
    const auto cancelled = model.poseState();
    require(cancelled.status == GASpatialPreviewPoseStatus::Cancelled && cancelled.report &&
                cancelled.report->published == 1,
            "Cancellation did not preserve the published prefix");
    const auto prefix = model.frame();
    require(model.error().empty() && prefix.meshes.size() == 1 &&
                prefix.meshes.front().geometry != reloaded.meshes.front().geometry,
            "Cancelled prefix not displayed");
    require(model.subtract(cutter), "Static difference unavailable after pose cancellation");
    drainPreview();
    require(model.error().empty() && model.poseState().report &&
                model.poseState().report->sequence == cancelled.report->sequence,
            "Static difference failed or discarded the last pose report");
}
void mixedPreview()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    GASpatialPreviewSession model(backend, {}, {}, std::make_shared<GACgalSpatialMotionAdapter>());
    const auto drain = [&]
    {
        while (model.pending())
        {
            model.poll();
            model.wait();
        }
    };
    require(model.load(cube(0, 2)), "Mixed preview stock rejected");
    drain();
    require(model.subdivide(1), "Mixed preview partition rejected");
    drain();
    GASpatialPreviewMotion motion;
    motion.policy.mode = GASpatialPoseSequenceMode::ExplicitOperations;
    motion.operations = {{{}, GASpatialMotionOperation::Placement, {}},
                         {{}, GASpatialMotionOperation::ConvexTranslation, {1, 0, 0}}};
    require(model.runPoses(cube(0, 1), motion), "Mixed preview command rejected");
    motion.operations.clear(); // The accepted request owns its copy.
    drain();
    const auto state = model.poseState();
    require(model.error().empty() && state.status == GASpatialPreviewPoseStatus::Completed &&
                state.inputOperations == 2 && state.waypoints == 0 && state.planned == 2 && state.published == 2 &&
                state.report && state.report->totals.erased == 2 && model.frame().meshes.size() == 6,
            "Mixed command did not publish empty-leaf removal through the display");
    require(state.latest && state.latest->operation == GASpatialMotionOperation::ConvexTranslation &&
                state.latest->translation.x == 1,
            "Mixed progress lost displacement");
    const auto json = gaPoseReportJson(state);
    require(json.find("explicit_operations") != std::string::npos &&
                json.find("\"published_operations\": {\"placements\": 1, \"convex_translations\": 1, \"noncut_placements\": 0}") != std::string::npos,
            "Mixed report counts/semantics missing");
    const auto frame = model.frame();
    auto ambiguous = motion;
    ambiguous.waypoints = {{}};
    ambiguous.operations = {{{}, GASpatialMotionOperation::Placement, {}}};
    require(model.runPoses(cube(0, 1), ambiguous), "Mixed invalid request not queued");
    drain();
    require(model.poseState().status == GASpatialPreviewPoseStatus::Failed && !model.error().empty() &&
                !model.poseState().report && frame.meshes.front().geometry == model.frame().meshes.front().geometry,
            "Ambiguous inputs changed geometry or silently ignored waypoints");
    ambiguous.waypoints.clear();
    ambiguous.policy.mode = GASpatialPoseSequenceMode::SampledMotion;
    require(model.runPoses(cube(0, 1), ambiguous), "Wrong mode not queued");
    drain();
    require(model.poseState().status == GASpatialPreviewPoseStatus::Failed,
            "Operations silently accepted in waypoint mode");
    GASpatialPreviewMotion partial;
    partial.policy.mode = GASpatialPoseSequenceMode::ExplicitOperations;
    partial.operations = {{{{0, 1, 0}, {}}, GASpatialMotionOperation::Placement, {}},
                          {{{0, 1, 0}, {}}, GASpatialMotionOperation::ConvexTranslation, {1, 0, 0}}};
    require(model.runPoses(cube(0, 1), partial), "Partial mixed request rejected");
    while (model.pending() && model.poseState().published == 0)
    {
        model.poll();
        model.wait();
    }
    model.cancel();
    drain();
    const auto cancelled = model.poseState();
    require(cancelled.status == GASpatialPreviewPoseStatus::Cancelled && cancelled.report &&
                cancelled.settled && cancelled.published == 1 && model.frame().meshes.size() == 5 &&
                gaPoseReportMarkdown(cancelled).find("| Convex translation | 1 | 0 |") != std::string::npos,
            "Cancelled mixed run lost its published placement or counted the pending sweep");
}
void nonCuttingPlacement()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    auto motion = std::make_shared<GACgalSpatialMotionAdapter>();
    GASpatialPreviewSession model(backend, {}, {}, motion, {true});
    const auto drain = [&]
    {
        while (model.pending())
        {
            model.poll();
            model.wait();
        }
    };
    require(!model.repositionOperand({}) && !model.subtractPositionedOperand(), "Missing placement accepted");
    require(model.placeOperand(cube(0, 1), {}), "Placement without stock");
    drain();
    require(model.capturePositionedOperand() && model.operandDisplay() &&
                model.frame().meshes.empty() && !model.subtractPositionedOperand(),
            "Free placement created stock or cut endpoint");
    require(model.load(cube(0, 2)), "Placement stock");
    drain();
    require(!model.capturePositionedOperand() && !model.subtractPositionedOperand(), "Load retained obsolete placement");
    require(model.subdivide(1), "Placement partition");
    drain();
    const auto frame = model.frame();
    const auto revision = model.captureMesh().revision();
    ga::coordinates::FrameTransformSnapshot first;
    first.steps = {{{{5, 0, 0}, ga::coordinates::axisAngle({0, 0, 1}, std::acos(-1) / 2)}, false}};
    require(model.placeOperand(cube(0, 1), first), "Rotated placement");
    require(!model.placeOperand(cube(0, 1), {}), "Placement not exclusive");
    drain();
    auto active = model.capturePositionedOperand();
    require(active && model.captureMesh().revision() == revision &&
                model.frame().meshes.size() == 8 && model.operandDisplay(),
            "Placement changed stock or cut history");
    for (std::size_t i = 0; i < frame.meshes.size(); ++i)
        require(model.frame().meshes[i].id == frame.meshes[i].id &&
                    model.frame().meshes[i].geometry == frame.meshes[i].geometry,
                "Placement rebuilt stock display");
    const auto overlay = model.operandDisplay()->geometry;
    auto placed = active->prepare(*motion);
    require(placed.status == GAGeometryStatus::Success && std::abs(placed.geometry->bounds()->min[0] - 4) < 1e-12 &&
                std::abs(placed.geometry->bounds()->max[0] - 5) < 1e-12,
            "Absolute placement order wrong");
    const auto source = active->request().source;
    require(model.repositionOperand({}), "Reposition original source");
    drain();
    require(model.operandDisplay()->geometry == overlay && model.capturePositionedOperand()->request().source == source &&
                model.capturePositionedOperand()->prepare(*motion).geometry->bounds()->min[0] == 0,
            "Reposition reimported or accumulated previous transform");
    auto invalid = first;
    invalid.steps.front().localToParent.rotation = {0, 0, 0, 0};
    require(model.repositionOperand(invalid), "Invalid placement fixture");
    drain();
    require(!model.error().empty() && model.capturePositionedOperand()->request().localToScene.steps.empty() &&
                model.captureMesh().revision() == revision,
            "Failed placement changed published state");
    require(model.repositionOperand(first), "Cancel placement fixture");
    model.cancel();
    drain();
    require(model.capturePositionedOperand()->request().localToScene.steps.empty(), "Cancelled placement published");
    require(model.subtract(cube(-1, 1)), "Static cut");
    drain();
    const auto cutSource = model.capturePositionedOperand()->request().source;
    require(model.captureOperand() && model.captureOperand()->request().source == cutSource,
            "Static cut did not retain its native source");
    require(cutSource != source && model.repositionOperand(first), "Reposition the last cutting operand");
    drain();
    require(model.capturePositionedOperand()->request().source == cutSource &&
                model.frame().meshes.size() == 7, "Moving the last cutter changed the stock");

    GASpatialPreviewSession headless(backend, {}, {}, motion);
    require(headless.placeOperand(cube(0, 1), first), "Headless placement");
    while (headless.pending())
    {
        headless.poll();
        headless.wait();
    }
    require(headless.capturePositionedOperand() && !headless.operandDisplay(),
            "Native placement incorrectly depends on the optional wireframe");
    const auto retained = *headless.capturePositionedOperand();
    require(headless.load(cube(-1, 1)), "Replace scene before snapshot export");
    while (headless.pending())
    {
        headless.poll();
        headless.wait();
    }
    const auto exported = retained.buildExportMesh(*motion, *backend);
    require(!headless.capturePositionedOperand() && exported->vertexCount() == 8 &&
                std::abs(signedVolume(*exported) - 1) < VolumeTolerance,
            "Held native operand did not survive scene replacement");
    bool overBudget = false;
    try
    {
        (void)retained.buildExportMesh(*motion, *backend, {.maximumVertices = 7});
    }
    catch (const std::length_error&)
    {
        overBudget = true;
    }
    require(overBudget, "Operand export ignored the mesh snapshot budget");
}
void positionedCut()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    auto motion = std::make_shared<GACgalSpatialMotionAdapter>();
    GASpatialPreviewSession model(backend, {}, {}, motion);
    const auto drain = [&]
    {
        while (model.pending())
        {
            model.poll();
            model.wait();
        }
    };
    require(model.load(cube(0, 2)), "Positioned cut stock");
    drain();
    require(model.subdivide(1), "Positioned cut partition");
    drain();
    const auto revision = model.captureMesh().revision();
    require(model.placeOperand(cube(0, 1), {}), "Place cutter at first corner");
    drain();

    // Half a turn about Z puts the original unit cube in the opposite stock octant.
    ga::coordinates::FrameTransformSnapshot endpoint;
    endpoint.steps = {{{{2, 2, 1}, {0, 0, 1, 0}}, false}};
    require(model.repositionOperand(endpoint), "Reposition to opposite corner");
    drain();
    const auto source = model.capturePositionedOperand()->request().source;
    require(model.subtractPositionedOperand(), "Start cancellable positioned cut");
    model.cancel();
    drain();
    require(model.captureMesh().revision() == revision && model.captureMesh().bodyCount() == 8,
            "Cancelled positioned cut changed the stock");
    require(model.subtractPositionedOperand(), "Retry positioned cut");
    drain();
    const auto stock = model.captureMesh();
    require(model.error().empty() && stock.bodyCount() == 7 &&
                std::abs(signedVolume(*stock.build()) - 7) < VolumeTolerance,
            "Positioned cut removed more than the endpoint octant");
    for (const auto& draw : model.frame().meshes)
    {
        const auto& vertices = draw.geometry->triangles;
        require(std::any_of(vertices.begin(), vertices.end(), [](const auto& vertex)
        {
            const auto& p = vertex.position;
            return p[0] < 1 || p[1] < 1 || p[2] < 1;
        }), "Cut removed the source octant instead of the rotated endpoint");
    }
    require(!model.operandDisplay() && model.capturePositionedOperand()->request().source == source,
            "Positioned cut depended on the wireframe or replaced its source");
}
void restoreStock()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    GASpatialPreviewSession model(backend, {}, {}, std::make_shared<GACgalSpatialMotionAdapter>(), {true});
    const auto drainPreview = [&]
    {
        while (model.pending())
        {
            model.poll();
            model.wait();
        }
    };
    auto original = cube(0, 2);
    require(model.load(std::move(original)), "Restore initial source");
    drainPreview();
    require(model.subdivide(1), "Restore partition");
    drainPreview();
    require(model.subtract(cube(-1, 1)), "Restore cut");
    drainPreview();
    require(model.frame().meshes.size() == 7 && model.operandDisplay(), "Restore fixture incomplete");
    require(model.restoreInitialStock(), "Restore enqueue");
    model.cancel();
    drainPreview();
    require(model.frame().meshes.size() == 7 && model.operandDisplay(), "Cancelled restore damaged published result");
    require(model.restoreInitialStock(), "Restore after cancel");
    drainPreview();
    require(model.error().empty() && model.frame().meshes.size() == 1 &&
                !model.operandDisplay() && std::abs(signedVolume(*model.captureMesh().build()) - 8) < VolumeTolerance,
            "Restore did not recover original volume/clear operand");
    require(model.subtract(cube(-1, 3)), "Full deletion fixture");
    drainPreview();
    require(model.frame().meshes.empty() && model.hasInitialStock(), "Empty result lost stock source");
    ga::coordinates::FrameTransformSnapshot moved;
    moved.steps = {{{{10, 5, -3}, {0, 0, 1, 0}}, false}};
    require(model.setStockPlacement(moved), "Set current pose after complete stock removal");
    require(model.restoreInitialStock(), "Restore from empty");
    drainPreview();
    const auto restoredBounds = model.bounds();
    require(restoredBounds && restoredBounds->min == std::array<double, 3>{8, 3, -3} &&
                restoredBounds->max == std::array<double, 3>{10, 5, -1} &&
                std::abs(signedVolume(*model.captureMesh().build()) - 8) < VolumeTolerance,
            "Restore from empty lost the original geometry or the pose set after cutting");
    require(model.load(cube(0, 3)), "New source fixture");
    drainPreview();
    require(model.subtract(cube(-1, 1)), "New source cut");
    drainPreview();
    require(model.load(mesh({0, 0, 0, 1, 0, 0, 0, 1, 0}, {0, 1, 2})), "Failed load fixture");
    drainPreview();
    require(!model.error().empty() && model.restoreInitialStock(), "Failure discarded last successful source");
    drainPreview();
    require(model.error().empty() && std::abs(signedVolume(*model.captureMesh().build()) - 27) < VolumeTolerance,
            "Restored an outdated source after successful replacement");
}
void incrementalMotion()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    GASpatialPreviewSession model(backend, {}, {}, std::make_shared<GACgalSpatialMotionAdapter>());
    GASpatialJogSession jog(model);
    const auto drain = [&]
    {
        while (model.pending())
        {
            model.poll();
            model.wait();
        }
        jog.poll();
    };
    require(!jog.bind(cube(0, 1)), "Jog accepted an empty scene");
    require(model.load(cube(0, 2)), "Jog stock");
    drain();
    require(model.subdivide(1), "Jog partition");
    drain();
    require(jog.bind(cube(0, 1)), "Jog binding");
    const auto revision = model.requestRevision();
    require(!jog.translate({}) && !jog.translate({std::numeric_limits<double>::infinity(), 0, 0}) &&
                model.requestRevision() == revision,
            "Invalid jog changed request state");
    require(jog.translate({.5, 0, 0}), "Jog first step");
    require(jog.pose().translation.x == 0 && !jog.translate({.5, 0, 0}) && !jog.bind(cube(0, 1)),
            "Pending jog advanced or queued input");
    drain();
    require(jog.pose().translation.x == .5 && model.frame().meshes.size() == 7 &&
                std::abs(signedVolume(*model.captureMesh().build()) - 6.5) < VolumeTolerance,
            "First jog missed swept volume or deleted leaf");
    const auto retained = model.captureOperand()->request().source;
    require(jog.translate({.5, 0, 0}), "Jog second step");
    drain();
    require(jog.pose().translation.x == 1 && model.frame().meshes.size() == 6 &&
                std::abs(signedVolume(*model.captureMesh().build()) - 6) < VolumeTolerance,
            "Second jog restarted at origin or missed publication");
    require(model.captureOperand()->request().source == retained, "Jog reimported native source");
    require(jog.translate({.5, 0, 0}), "Cancel jog");
    model.cancel();
    drain();
    require(jog.pose().translation.x == 1 && jog.available() && !jog.pending(),
            "Cancelled unstarted jog advanced cursor");
    require(jog.translate({.5, 0, 0}), "Published cancel jog");
    while (model.pending() && model.poseState().published == 0)
    {
        model.poll();
        model.wait();
    }
    require(model.poseState().published == 1, "Published jog not observed");
    model.cancel();
    drain();
    require(jog.pose().translation.x == 1.5, "Late cancellation discarded published position");
    require(model.load(cube(0, 2)), "External replacement");
    drain();
    require(!jog.available() && !jog.translate({.5, 0, 0}), "External replacement retained stale cursor");
    require(jog.bind(mesh({0, 0, 0, 1, 0, 0, 0, 1, 0}, {0, 1, 2})), "Invalid source binding fixture");
    require(jog.translate({.5, 0, 0}), "Invalid source async request");
    drain();
    require(!jog.available() && !jog.error().empty() && jog.pose().translation.x == 0,
            "Failed import advanced or silently retried jog");
    require(jog.bind(cube(0, 1)) && jog.translate({.5, 0, 0}), "Jog restart after failure");
    drain();
    require(jog.available() && jog.error().empty() && jog.pose().translation.x == .5, "Jog recovery failed");
}
void nonconvexEndpointJog()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    auto motion = std::make_shared<GACgalSpatialMotionAdapter>();
    const auto hollow = backend->createWorker(box(*backend, 1, 2))->difference(box(*backend, 0, 3));
    require(hollow.status == GAGeometryStatus::Success, "Hollow jog fixture");
    std::shared_ptr<const GADataObject> data = GASpatialMeshSnapshot::fromGeometry(hollow.geometry).build();
    GASpatialPreviewSession model(backend, {}, {}, motion);
    GASpatialJogSession jog(model);
    const auto drain = [&]
    {
        while (model.pending())
        {
            model.poll();
            model.wait();
        }
        jog.poll();
    };
    require(model.load(cube(-1, 7)), "Endpoint stock");
    drain();
    require(jog.bind(data) && jog.translate({.25, 0, 0}), "Default sweep fixture");
    drain();
    require(!jog.available() && !jog.error().empty(), "Default sweep silently convexified hollow input");
    require(jog.bind(data, GASpatialJogMode::EndpointCut), "Endpoint bind");
    auto expected = box(*backend, -1, 7);
    GASpatialGeometry retained;
    for (double x : {.25, .5})
    {
        require(jog.translate({.25, 0, 0}), "Endpoint submission");
        drain();
        require(jog.available() && jog.error().empty() && jog.pose().translation.x == x, "Endpoint cut failed");
        const auto source = model.captureOperand()->request().source;
        if (retained)
            require(source == retained, "Endpoint jog reimported source");
        retained = source;
        GASpatialMotionRequest pose;
        pose.source = hollow.geometry;
        pose.localToScene.steps = {{{{x, 0, 0}, {}}, false}};
        auto placed = motion->prepare(pose);
        require(placed.status == GAGeometryStatus::Success, "Reference placement");
        auto cut = backend->createWorker(placed.geometry)->difference(expected);
        require(cut.status == GAGeometryStatus::Success, "Reference cut");
        expected = cut.geometry;
    }
    const auto actual = model.captureMesh().unite(*backend);
    require(actual.status == GAGeometryStatus::Success, "Endpoint union");
    const auto a = backend->createWorker(actual.geometry)->difference(expected);
    const auto b = backend->createWorker(expected)->difference(actual.geometry);
    require(a.status == GAGeometryStatus::Success && b.status == GAGeometryStatus::Success && !a.geometry->bounds() &&
                !b.geometry->bounds(),
            "Endpoint cuts differ from exact placement reference");
    GASpatialPreviewMotion invalid;
    invalid.sourcePrecision = GAGeometryInputPrecision{1000000};
    require(!model.runNativePoses(retained, invalid), "Native geometry requantized");
    require(!jog.bind(data, static_cast<GASpatialJogMode>(99)), "Unknown jog mode accepted");
    require(jog.bind(data, GASpatialJogMode::EndpointCut) && jog.translate({.25, 0, 0}), "Endpoint rebind");
    drain();
    require(model.captureOperand()->request().source != retained, "Rebind kept old native cache");
}
void nonCutSequence()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    auto motion = std::make_shared<GACgalSpatialMotionAdapter>();
    GASpatialPreviewSession model(backend, {}, {}, motion, {true});
    const auto settle = [&]
    {
        while (model.pending())
        {
            model.poll();
            model.wait();
        }
        model.poll();
    };
    require(model.load(cube(0, 2)), "Noncut load");
    settle();
    require(model.subdivide(1), "Noncut partition");
    settle();
    const auto before = model.frame();
    const auto revision = model.captureMesh().revision();
    GASpatialPreviewMotion moves;
    moves.policy.mode = GASpatialPoseSequenceMode::ExplicitOperations;
    moves.operations = {{{}, GASpatialMotionOperation::Placement, {}, false}};
    require(model.runPoses(cube(0, 1), moves), "Noncut preview start");
    settle();
    require(model.error().empty() && model.captureMesh().revision() == revision && model.frame().meshes.size() == 8 &&
                !model.captureOperand() && model.capturePositionedOperand() && model.operandDisplay() &&
                model.poseState().report->totals.booleans == 0,
            "Noncut changed stock/last-cut state");
    for (std::size_t i = 0; i < before.meshes.size(); ++i)
        require(before.meshes[i].geometry == model.frame().meshes[i].geometry &&
                    before.meshes[i].id == model.frame().meshes[i].id,
                "Noncut rebuilt stock caches");
    moves.operations.push_back({{{1, 1, 1}, {}}, GASpatialMotionOperation::Placement, {}, true});
    moves.operations.push_back({{}, GASpatialMotionOperation::Placement, {}, false});
    require(model.runPoses(cube(0, 1), moves), "Mixed preview start");
    settle();
    const auto state = model.poseState();
    require(model.error().empty() && state.published == 3 && state.report->publishedOperations.nonCutPlacements == 2 &&
                state.report->publishedOperations.placements == 1 && model.frame().meshes.size() == 7,
            "Mixed sequence removed material at non-cut pose");
    require(model.captureOperand()->prepare(*motion).geometry->bounds()->min[0] == 1 &&
                model.capturePositionedOperand()->prepare(*motion).geometry->bounds()->min[0] == 0 &&
                model.operandDisplay()->model.elements[12] == 1 && model.operandDisplay()->sample == 1,
            "Move-only step replaced the published cutting overlay");
    require(gaPoseReportJson(state).find("\"cut\": false") != std::string::npos,
            "Slow diagnostics lost noncut identity");
}
void publishedSweepEndpoint()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    auto motion = std::make_shared<GACgalSpatialMotionAdapter>();
    GASpatialPreviewSession model(backend, {}, {}, motion, {true, true});
    const auto settle = [&]
    {
        while (model.pending())
        {
            model.poll();
            model.wait();
        }
        model.poll();
        require(model.error().empty(), "Endpoint preview failed");
    };
    require(model.load(cube(0, 2)), "Load endpoint stock");
    settle();
    require(model.subdivide(1), "Partition endpoint stock");
    settle();
    GASpatialPreviewMotion moves;
    moves.policy.mode = GASpatialPoseSequenceMode::ExplicitOperations;
    GASpatialPoseOperation sweep{{}, GASpatialMotionOperation::ConvexTranslation};
    sweep.translationEndpoints = GASpatialTranslationEndpoints{{}, {2, 0, 0}};
    moves.operations = {sweep};
    require(model.runPoses(cube(0, 1), moves), "Run endpoint sweep");
    settle();
    const auto state = model.poseState();
    require(state.published == 1 && model.frame().meshes.size() == 6 && state.latest &&
                state.latest->translationEndpoints && state.latest->translationEndpoints->to.x == 2,
            "Published sweep lost its cutting segment or endpoints");

    moves.posePrecision = {10, 0};
    sweep.pose.translation.x = .14;
    sweep.translationEndpoints = GASpatialTranslationEndpoints{{.14, 0, 0}, {.26, 0, 0}};
    moves.operations = {sweep};
    require(model.runPoses(cube(0, 1), moves), "Run quantized endpoint sweep");
    settle();
    const auto path = model.workflowView(GASpatialWorkflowStep::Toolpath);
    require(!path.frame.meshes.empty() && path.frame.meshes.front().geometry->lines.at(1).position[0] == .3f,
            "Toolpath ends at a different position from the cut");
    const auto cut = model.operandDisplay();
    require(cut && cut->model.elements[12] == .3f && cut->sceneRevision == model.captureMesh().revision(),
            "Cutting wireframe lost the rounded endpoint or scene revision");

    moves.operations = {{{{8, 0, 0}, {}}, GASpatialMotionOperation::Placement, {}, false}};
    require(model.runPoses(cube(0, .5), moves), "Move a different tool after cutting");
    settle();
    const auto held = model.captureOperand();
    const auto current = model.capturePositionedOperand();
    const auto overlay = model.operandDisplay();
    require(held && current && held->request().source != current->request().source &&
                current->prepare(*motion).geometry->bounds()->min[0] == 8 &&
                overlay && overlay->geometry == cut->geometry && overlay->model == cut->model,
            "Move-only step changed the last cutting tool or pose");
    const auto mesh = held->buildExportMesh(*motion, *backend);
    require(std::abs(signedVolume(*mesh) - 1) < VolumeTolerance, "Exported a sweep hull instead of the cutter");
    const auto v = mesh->view();
    bool left = false, right = false;
    for (std::size_t i = 0; i < v.vertexCount; ++i)
    {
        const double x = v.positions[CoordinateCount * i];
        require(std::abs(x - .3) < 1e-12 || std::abs(x - 1.3) < 1e-12, "Exported cutter at the wrong endpoint");
        left |= std::abs(x - .3) < 1e-12;
        right |= std::abs(x - 1.3) < 1e-12;
    }
    require(left && right, "Export lost an endpoint face");

    // Rebasing the two original positions must keep the fractional end after a large start.
    moves.posePrecision = {};
    sweep.pose.translation.x = 0x1p54;
    sweep.translationEndpoints = GASpatialTranslationEndpoints{{0x1p54, 0, 0}, {.25, 0, 0}};
    moves.operations = {sweep};
    require(model.runPoses(cube(0, 1), moves), "Run large-coordinate sweep");
    settle();
    require(model.operandDisplay()->model.elements[12] == .25f &&
                model.captureOperand()->prepare(*motion).geometry->bounds()->min[0] == .25,
            "Large-coordinate sweep rounded away the published fractional endpoint");
}
void mergePartitions()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    GASpatialPreviewSession model(backend, {}, {}, std::make_shared<GACgalSpatialMotionAdapter>(), {true});
    const auto drain = [&]
    {
        while (model.pending())
        {
            model.poll();
            model.wait();
        }
    };
    require(!model.mergePartitions(), "Empty merge accepted");
    require(model.load(cube(0, 2)), "Merge stock");
    drain();
    require(model.subdivide(1), "Merge partition");
    drain();
    require(model.subtract(cube(-1, 1)), "Merge cut");
    drain();
    const auto expected = backend->createWorker(box(*backend, -1, 1))->difference(box(*backend, 0, 2));
    require(expected.status == GAGeometryStatus::Success && expected.geometry, "Reference stock difference failed");
    const auto operand = model.operandDisplay();
    ga::coordinates::FrameTransformSnapshot pose;
    pose.steps = {{{{10, 5, 1}, {0, 0, 1, 1}}, false}};
    require(model.setStockPlacement(pose), "Set stock pose before merge");
    model.poll();
    const auto stockModel = model.frame().meshes.front().model;
    const auto worldBefore = model.captureWorldMesh().unite(*backend);
    require(worldBefore.status == GAGeometryStatus::Success, "Capture world reference");
    require(model.mergePartitions() && !model.mergePartitions() && !model.subdivide(), "Merge exclusivity");
    model.cancel();
    drain();
    require(model.frame().meshes.size() == 7, "Cancelled merge changed scene");
    require(model.mergePartitions(), "Merge retry");
    drain();
    require(model.error().empty() && model.frame().meshes.size() == 1 &&
                std::abs(signedVolume(*model.captureMesh().build()) - 7) < VolumeTolerance,
            "Merged cut geometry wrong");
    require(model.operandDisplay() && model.operandDisplay()->geometry == operand->geometry &&
                model.operandDisplay()->model == operand->model &&
                model.operandDisplay()->sceneRevision == model.captureMesh().revision(),
            "Merge lost operand or display revision");
    require(model.frame().meshes.front().model == stockModel, "Merge reset stock pose");
    const auto sameGeometry = [&](const GASpatialGeometryResult& a, const GASpatialGeometryResult& b)
    {
        require(a.status == GAGeometryStatus::Success && a.geometry &&
                    b.status == GAGeometryStatus::Success && b.geometry, "Missing union geometry");
        const auto ab = backend->createWorker(b.geometry)->difference(a.geometry);
        const auto ba = backend->createWorker(a.geometry)->difference(b.geometry);
        require(ab.status == GAGeometryStatus::Success && ab.geometry && !ab.geometry->bounds() &&
                    ba.status == GAGeometryStatus::Success && ba.geometry && !ba.geometry->bounds(),
                "Merge changed the exact stock geometry");
    };
    sameGeometry(expected, model.captureMesh().unite(*backend));
    sameGeometry(worldBefore, model.captureWorldMesh().unite(*backend));
    require(model.subdivide(1), "Repartition merged geometry");
    drain();
    require(model.frame().meshes.size() > 1, "Merged geometry could not be subdivided");
    require(model.restoreInitialStock(), "Merge lost initial stock");
    drain();
    require(model.frame().meshes.front().model == stockModel &&
                std::abs(signedVolume(*model.captureMesh().build()) - 8) < VolumeTolerance,
            "Merge overwrote restore baseline");
    require(model.setStockPlacement({}), "Reset stock pose");
    require(model.subdivide(1), "Restored scene cannot repartition");
    drain();
    require(model.frame().meshes.size() == 8 && model.subtract(cube(-1, 3)), "Post-merge partition/cut");
    drain();
    require(!model.mergePartitions(), "Empty union semantics");
}
void stockPlacement()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    auto motion = std::make_shared<GACgalSpatialMotionAdapter>();
    GASpatialPreviewSession model(backend, {}, {}, motion, {true});
    const auto drain = [&]
    {
        while (model.pending())
        {
            model.poll();
            model.wait();
        }
        model.poll();
    };
    const auto same = [&](const GASpatialGeometry& a, const GASpatialGeometry& b)
    {
        auto left = backend->createWorker(a)->difference(b), right = backend->createWorker(b)->difference(a);
        require(left.status == GAGeometryStatus::Success && right.status == GAGeometryStatus::Success &&
                    !left.geometry->bounds() && !right.geometry->bounds(),
                "World/local exact sets differ");
    };
    require(!model.setStockPlacement({}), "Stock pose accepted before stock load");
    require(model.load(cube(0, 2)), "Stock placement load");
    drain();
    require(model.subdivide(1), "Stock placement partition");
    drain();
    const auto before = model.frame();
    const auto local = model.captureMesh();
    const auto revision = local.revision();
    ga::coordinates::FrameTransformSnapshot path;
    path.steps = {{{{10, 5, 1}, {.2, .3, .4, 1}}, false}, {{{.25, .5, .125}, {.1, 0, .2, 1}}, true}};
    require(model.placeOperand(cube(0, 1), {}), "Place world-space operand before moving stock");
    drain();
    const auto operandBefore = model.operandDisplay();
    require(model.setStockPlacement(path), "Stock placement rejected");
    model.poll();
    require(model.captureMesh().revision() == revision && model.frame().meshes.size() == 8, "Stock pose rebuilt scene");
    for (std::size_t i = 0; i < before.meshes.size(); ++i)
        require(model.frame().meshes[i].id == before.meshes[i].id &&
                    model.frame().meshes[i].geometry == before.meshes[i].geometry &&
                    model.frame().meshes[i].model != before.meshes[i].model,
                "Stock pose rebuilt caches or failed display");
    GASpatialMotionRequest worldStock;
    worldStock.source = box(*backend, 0, 2);
    worldStock.localToScene = path;
    const auto referenceStock = motion->prepare(worldStock);
    require(referenceStock.status == GAGeometryStatus::Success &&
                model.bounds()->contains(*referenceStock.geometry->bounds()),
            "World stock bounds are not conservative");
    const auto heldWorld = model.captureWorldMesh();
    require(std::abs(signedVolume(*heldWorld.build()) - 8) < VolumeTolerance, "Held world stock lost volume");
    const auto worldModel = model.frame().meshes.front().model;
    require(operandBefore && model.operandDisplay() && model.operandDisplay()->model == operandBefore->model &&
                model.operandDisplay()->geometry == operandBefore->geometry, "Moving stock also moved the operand");
    require(model.load(std::make_shared<GAMeshDataObject>()), "Queue invalid stock replacement");
    drain();
    require(!model.error().empty() && model.frame().meshes.front().model == worldModel &&
                model.captureMesh().revision() == revision, "Failed load replaced the previous stock pose");
    auto invalid = path;
    invalid.steps.front().localToParent.rotation = {0, 0, 0, 0};
    require(!model.setStockPlacement(invalid) && model.frame().meshes.front().model == worldModel &&
                model.captureMesh().revision() == revision,
            "Invalid pose partially published");
    GASpatialPreviewMotion cut;
    cut.parentToScene = path;
    cut.policy.mode = GASpatialPoseSequenceMode::ExplicitOperations;
    cut.operations = {{{}, GASpatialMotionOperation::ConvexTranslation, {.3, .2, -.1}}};
    GASpatialMotionRequest worldCut;
    worldCut.source = box(*backend, .2, .8);
    worldCut.localToScene = path;
    worldCut.operation = GASpatialMotionOperation::ConvexTranslation;
    worldCut.translation = {.3, .2, -.1};
    auto tool = motion->prepare(worldCut);
    require(tool.status == GAGeometryStatus::Success, "World cutter fixture");
    auto expected = backend->createWorker(tool.geometry)->difference(referenceStock.geometry);
    require(expected.status == GAGeometryStatus::Success && model.runPoses(cube(.2, .8), cut), "World sweep request");
    require(!model.setStockPlacement({}), "Busy stock pose accepted");
    drain();
    require(model.error().empty() && model.poseState().published == 1 &&
                model.poseState().latest->step.statistics.booleans > 0,
            "Stock-local sweep query missed world cutter");
    const auto referenceMesh = GASpatialMeshSnapshot::fromGeometry(expected.geometry).build();
    require(std::abs(signedVolume(*model.captureWorldMesh().build()) - signedVolume(*referenceMesh)) < VolumeTolerance,
            "Stock-local sweep disagrees with the world reference difference");
    require(std::abs(signedVolume(*heldWorld.build()) - 8) < VolumeTolerance, "Held snapshot changed after cutting");
    auto operand = model.captureOperand()->prepare(*motion);
    auto endpoint = worldCut;
    endpoint.operation = GASpatialMotionOperation::Placement;
    endpoint.translation = {};
    endpoint.localToScene.steps.push_back({{{.3, .2, -.1}, {}}, false});
    same(operand.geometry, motion->prepare(endpoint).geometry);
    const auto stockModel = model.frame().meshes.front().model;
    require(model.restoreInitialStock(), "Restore rotated stock");
    drain();
    const auto restored = model.frame();
    require(restored.meshes.size() == 1 && restored.meshes.front().model == stockModel &&
                model.stockPlacement().steps.size() == path.steps.size() &&
                model.bounds()->contains(*referenceStock.geometry->bounds()) &&
                std::abs(signedVolume(*model.captureMesh().build()) - 8) < VolumeTolerance &&
                !model.captureOperand() && !model.capturePositionedOperand(),
            "Restore changed stock placement, lost initial geometry or retained a cutting operand");
    require(model.load(cube(0, 2)), "Stock replacement reset");
    drain();
    require(model.stockPlacement().steps.empty() && model.bounds()->min[0] == 0, "New stock retained old placement");
    require(model.subdivide(1), "Translated static partition");
    drain();
    ga::coordinates::FrameTransformSnapshot translated;
    translated.steps = {{{{10, 10, 10}, {}}, false}};
    require(model.setStockPlacement(translated) && model.subtract(cube(10, 11)), "World static subtraction");
    drain();
    require(model.error().empty() && model.frame().meshes.size() == 7 &&
                std::abs(signedVolume(*model.captureMesh().build()) - 7) < VolumeTolerance,
            "Static operand ignored stock frame");
    translated.steps.front().localToParent.translation = {11, 11, 11};
    require(model.placeOperand(cube(0, 1), translated), "World free placement");
    drain();
    require(model.subtractPositionedOperand(), "World positioned cut");
    drain();
    require(model.error().empty() && model.frame().meshes.size() == 6 &&
                std::abs(signedVolume(*model.captureMesh().build()) - 6) < VolumeTolerance,
            "Positioned cut ignored stock frame");
}
void operandPoseDisplay()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    GASpatialPreviewSession model(backend, {}, {}, std::make_shared<GACgalSpatialMotionAdapter>(), {true});
    const auto drain = [&]
    {
        while (model.pending())
        {
            model.poll();
            model.wait();
        }
    };
    require(model.load(cube(0, 2)), "Operand display stock");
    drain();
    const auto stock = model.frame().meshes.front().geometry;
    const auto revision = model.captureMesh().revision();
    GASpatialPreviewMotion motion;
    motion.policy.mode = GASpatialPoseSequenceMode::ExplicitOperations;
    motion.parentToScene.steps = {{{{10, 0, 0}, ga::coordinates::axisAngle({0, 0, 1}, std::acos(-1) / 2)}, false}};
    motion.operations = {{{}, GASpatialMotionOperation::Placement, {}},
                         {{{1, 0, 0}, {}}, GASpatialMotionOperation::Placement, {}},
                         {{{1, 0, 0}, {}}, GASpatialMotionOperation::ConvexTranslation, {2, 0, 0}}};
    require(model.runPoses(cube(0, .25), motion), "Operand display operations");
    std::shared_ptr<const ga::render::MeshGeometry> geometry;
    std::size_t observed = 0;
    while (model.pending())
    {
        model.poll();
        if (const auto display = model.operandDisplay())
        {
            if (!geometry)
                geometry = display->geometry;
            require(display->geometry == geometry, "Pose updates rebuilt source display mesh");
            require(display->sceneRevision == revision && model.frame().meshes.front().geometry == stock,
                    "Nonintersecting operation rebuilt stock or lost display revision");
            observed = std::max(observed, display->sample.value() + 1);
        }
        model.wait();
    }
    const auto display = model.operandDisplay();
    require(observed == 3 && display && display->sample == 2 && geometry->triangles.size() == 36,
            "No-op poses did not update the display");
    const auto held = model.captureOperand();
    require(held.has_value(), "Published sweep endpoint missing");
    GACgalSpatialMotionAdapter placement;
    const auto placed = held->prepare(placement);
    require(placed.status == GAGeometryStatus::Success && placed.geometry, "Endpoint placement failed");
    const auto bounds = placed.geometry->bounds();
    require(bounds && std::abs(bounds->min[0] - 11.75) < 1e-12 && std::abs(bounds->max[0] - 12) < 1e-12 &&
                std::abs(bounds->min[1] - 1) < 1e-12 &&
                std::abs(signedVolume(*held->buildExportMesh(placement, *backend)) - .015625) < VolumeTolerance,
            "Published snapshot used swept geometry or misplaced the endpoint");
    const auto& m = display->model.elements;
    require(std::abs(m[12] - 12) < 1e-5 && std::abs(m[13] - 1) < 1e-5 && std::abs(m[1] - 1) < 1e-5,
            "Sweep endpoint did not use parent rotation followed by scene displacement");
    for (const auto& v : geometry->triangles)
        require(v.position[0] <= .25f, "Displayed swept hull instead of source operand");
    require(model.subdivide(1), "Partition displayed stock");
    drain();
    const auto partitioned = model.operandDisplay();
    require(partitioned && partitioned->sceneRevision != revision &&
                partitioned->sceneRevision == model.captureMesh().revision() &&
                partitioned->geometry == geometry && partitioned->model == display->model,
            "Stock subdivision lost the last operand or left its revision behind");
    require(model.runPoses(cube(0, .25), motion), "Cancelled display fixture");
    model.cancel();
    drain();
    require(model.operandDisplay()->geometry == geometry && model.operandDisplay()->model == display->model,
            "Unpublished cancelled request changed operand display");
    auto invalid = motion;
    invalid.operations.clear();
    require(model.runPoses(cube(0, .25), invalid), "Failed display fixture");
    drain();
    require(model.poseState().status == GASpatialPreviewPoseStatus::Failed &&
                model.operandDisplay()->geometry == geometry,
            "Preparation failure changed published operand");
    require(model.load(cube(0, 2)), "Operand display clear");
    drain();
    require(!model.operandDisplay() && !model.captureOperand() && held->prepare(placement).geometry,
            "Stock replacement did not retire the cut record or invalidated a captured snapshot");
    GASpatialPreviewMotion rotating;
    rotating.waypoints = {{}, {{.5, 0, 0}, ga::coordinates::axisAngle({0, 0, 1}, .2)}};
    rotating.policy.sampling.maximumTranslationStep = .25;
    rotating.policy.sampling.maximumRotationStepRadians = .2;
    require(model.runPoses(cube(0, .25), rotating), "Rotating display fixture");
    while (model.pending() && model.poseState().published == 0)
    {
        model.poll();
        model.wait();
    }
    model.cancel();
    drain();
    require(model.captureOperand() && model.captureOperand()->request().localToScene.approximatePose().translation.x == 0,
            "Cancellation exported a step beyond its published prefix");
    require(model.poseState().published == 1 && model.operandDisplay() && model.operandDisplay()->sample == 0 &&
                model.operandDisplay()->sceneRevision == model.captureMesh().revision(),
            "Cancelled prefix displayed an uncommitted pose");
    require(model.runPoses(cube(0, .25), rotating), "Rotating restart");
    drain();
    require(model.captureOperand() &&
                std::abs(model.captureOperand()->request().localToScene.approximatePose().translation.x - .25) < 1e-12,
            "Failed step replaced the last published native pose");
    require(model.poseState().status == GASpatialPreviewPoseStatus::Failed && model.poseState().published == 2 &&
                model.operandDisplay()->sample == 1 &&
                std::abs(model.operandDisplay()->model.elements[0] - std::cos(.1)) < 1e-5 &&
                std::abs(model.operandDisplay()->model.elements[12] - .25) < 1e-5,
            "Non-manifold rejection advanced display beyond the committed prefix");
    require(model.load(cube(0, 2)), "Valid rotation fixture reload");
    drain();
    require(model.runPoses(cube(-1, 1), rotating), "Valid rotating operand");
    drain();
    require(model.error().empty(), "Valid rotation failed");
    require(model.poseState().published == 3 && model.operandDisplay()->sample == 2 &&
                std::abs(model.operandDisplay()->model.elements[0] - std::cos(.2)) < 1e-5 &&
                std::abs(model.operandDisplay()->model.elements[12] - .5) < 1e-5,
            "Sampled rotation model wrong");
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
        resultSnapshot();
        solidExportPreparation();
        stockImportPrecision();
        operandImportPrecision();
        poseInputPrecision();
        posePreview();
        mixedPreview();
        nonCuttingPlacement();
        positionedCut();
        restoreStock();
        incrementalMotion();
        nonconvexEndpointJog();
        mergePartitions();
        nonCutSequence();
        publishedSweepEndpoint();
        stockPlacement();
        operandPoseDisplay();
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
