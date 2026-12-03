#include "GADataStore.h"
#include "GAMeshDataObject.h"
#include "GASpatialMeshProjection.h"
#include "GASpatialPreviewSession.h"

#include <atomic>
#include <cmath>
#include <future>
#include <iostream>
#include <numbers>
#include <thread>

namespace
{
void require(bool value, const char* message)
{
    if (!value)
        throw std::runtime_error(message);
}
struct Gate
{
    std::promise<void> entered, release;
    std::shared_future<void> released = release.get_future().share();
};
class Shape final : public IGASpatialGeometrySnapshot
{
public:
    bool fail = false;
    std::shared_ptr<Gate> gate;
    mutable std::atomic<unsigned> exports = 0;
    std::optional<ga::spatial_scene::Bounds> bounds() const noexcept override
    {
        return ga::spatial_scene::Bounds{{0, 0, 0}, {1, 1, 1}};
    }
    GADataHandle exportGeometry(const char*, GADataStore& store) const override
    {
        ++exports;
        if (gate)
        {
            gate->entered.set_value();
            require(gate->released.wait_for(std::chrono::seconds(5)) == std::future_status::ready,
                    "Display gate timed out");
        }
        if (fail)
            throw std::runtime_error("Injected projection failure");
        const double positions[] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
        const std::uint32_t indices[] = {0, 1, 2};
        auto mesh = std::make_unique<GAMeshDataObject>();
        require(mesh->setData({positions, 3, indices, 3}), "Fixture");
        return store.registe(std::move(mesh));
    }
};
class Worker final : public IGASpatialBooleanWorker
{
public:
    explicit Worker(GASpatialGeometry output)
        : output(std::move(output))
    {
    }
    GASpatialGeometry output;
    GASpatialGeometryResult difference(const GASpatialGeometry&) override
    {
        return {GAGeometryStatus::Success, output, {}};
    }
};
class Backend final : public IGASpatialGeometryBackend
{
public:
    std::shared_ptr<Shape> stock = std::make_shared<Shape>(), operand = std::make_shared<Shape>(),
                           result = std::make_shared<Shape>();
    GASpatialGeometryResult importGeometry(const GADataObject& data) const override
    {
        return {GAGeometryStatus::Success, data.name() == "operand" ? operand : stock, {}};
    }
    std::unique_ptr<IGASpatialBooleanWorker> createWorker(const GASpatialGeometry&) const override
    {
        return std::make_unique<Worker>(result);
    }
};
void drain(GASpatialPreviewSession& model)
{
    while (model.pending())
    {
        model.poll();
        model.wait();
    }
}
void synchronizedDisplay()
{
    auto backend = std::make_shared<Backend>();
    GASpatialPreviewSession model(backend, {}, {}, {}, {true, true});
    auto stock = std::make_shared<GAMeshDataObject>("stock"), operand = std::make_shared<GAMeshDataObject>("operand");
    require(model.load(stock), "Load");
    drain(model);
    require(!model.operandDisplay(), "Stock treated as operand");
    const auto before = model.frame().meshes.front().geometry;
    auto gate = std::make_shared<Gate>();
    backend->result->gate = gate;
    auto entered = gate->entered.get_future();
    require(model.subtract(operand), "Difference");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (entered.wait_for(std::chrono::seconds(0)) != std::future_status::ready &&
           std::chrono::steady_clock::now() < deadline)
    {
        model.poll();
        std::this_thread::yield();
    }
    const bool reached = entered.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    const bool synchronized = !model.operandDisplay() && model.frame().meshes.front().geometry == before;
    gate->release.set_value(); // Release even on assertion failure so destruction cannot block.
    require(reached && synchronized, "Operand advanced before delayed stock display");
    drain(model);
    const auto display = model.operandDisplay();
    require(display && display->model == ga::render::Matrix4f{} && !display->sample &&
                display->sceneRevision == model.captureMesh().revision(),
            "Static operand/revision missing");
    const auto stockView = model.workflowView(GASpatialWorkflowStep::Stock);
    const auto cutter = model.workflowView(GASpatialWorkflowStep::Cutter);
    const auto machined = model.workflowView(GASpatialWorkflowStep::MachinedStock);
    require(stockView.frame.meshes.front().geometry == before && cutter.frame.meshes.front().geometry == display->geometry &&
                machined.frame.meshes.front().geometry != before && model.workflowView(GASpatialWorkflowStep::Toolpath).frame.meshes.empty(),
            "Workflow inputs were replaced by the Boolean result");
    require(backend->operand->exports == 1 && model.frame().meshes.size() == 1 && model.captureMesh().bodyCount() == 1,
            "Operand reexported or inserted into stock");
    backend->result = std::make_shared<Shape>();
    backend->operand->fail = true;
    require(model.subtract(operand), "Projection failure difference");
    drain(model);
    require(model.error().empty() && !model.operandDisplay() && !model.operandDisplayError().empty(),
            "Display failure failed the Boolean or retained stale operand");
    backend->operand->fail = false;
    backend->result = std::make_shared<Shape>();
    require(model.subtract(operand), "Recovery");
    drain(model);
    require(model.operandDisplay() && model.operandDisplayError().empty(), "Recovery failed");
    require(model.load(stock), "Replace");
    drain(model);
    require(!model.operandDisplay(), "Replacement retained old operand");
    auto defaultBackend = std::make_shared<Backend>();
    GASpatialPreviewSession defaultModel(defaultBackend);
    require(defaultModel.load(stock), "Default load");
    drain(defaultModel);
    require(defaultModel.subtract(operand), "Default subtract");
    drain(defaultModel);
    require(!defaultModel.operandDisplay() && defaultBackend->operand->exports == 0, "Opt-out still projected operand");
}
void pathProjection()
{
    using namespace ga::coordinates;
    auto source = std::make_shared<Shape>();
    FrameTransformSnapshot parent;
    parent.steps.push_back({{{4, 2, 0}, {}}, false, {}});
    const std::vector<GASpatialPoseOperation> ops{
        {{{0.26, 0, 0}, {}}, GASpatialMotionOperation::ConvexTranslation, {.37, 0, 0}},
        {{{9, 0, 0}, {}}, GASpatialMotionOperation::Placement, {}}};
    GASpatialPoseSequence explicitPath(source, {}, parent, ops, 2, {4, 0});
    auto view = gaProjectToolpath(explicitPath, GASpatialPoseSequenceMode::ExplicitOperations);
    const auto& lines = view.frame.meshes.at(0).geometry->lines;
    require(lines.size() == 10 && lines[0].position[0] == 4.25f && lines[1].position[0] == 4.5f &&
                lines[0].position[1] == 2 && lines[6].position[0] == 13 && view.bounds->max[0] >= 13,
            "Explicit sweeps or disconnected placements use the wrong world coordinates");
    const std::vector<RigidPose> poses{{}, {{2, 0, 0}, {}}};
    GASpatialPoseSequencePolicy policy;
    policy.sampling.maximumTranslationStep = 2;
    policy.mode = GASpatialPoseSequenceMode::IndependentPlacements;
    const GASpatialPoseSequence independent(source, {}, {}, poses, policy);
    require(gaProjectToolpath(independent, policy.mode).frame.meshes.front().geometry->lines.size() == 8,
            "Independent placements gained connecting travel");
    policy.mode = GASpatialPoseSequenceMode::SampledMotion;
    const GASpatialPoseSequence sampled(source, {}, {}, poses, policy);
    const auto sampledView = gaProjectToolpath(sampled, policy.mode);
    require(sampledView.frame.meshes.front().geometry->lines.size() == 10,
            "Connected samples lost their path segment");
}
void matricesAndIds()
{
    using namespace ga::coordinates;
    FrameTransformSnapshot path;
    path.steps = {{{{4, 0, 0}, axisAngle({1, 0, 0}, std::numbers::pi / 2)}, false},
                  {{{1, 2, 3}, axisAngle({0, 0, 1}, std::numbers::pi / 2)}, false}};
    const auto matrix = gaSpatialOperandModel(path, {5, -2, 1});
    require(std::abs(matrix.elements[4] + matrix.elements[12] - 6) < 1e-5 &&
                std::abs(matrix.elements[5] + matrix.elements[13] - 4) < 1e-5 &&
                std::abs(matrix.elements[6] + matrix.elements[14] - 5) < 1e-5,
            "Parent/rotation/scene displacement order wrong");
    path.steps = {{{{1e100, 0, 0}, {}}, false}};
    bool rejected = false;
    try
    {
        (void)gaSpatialOperandModel(path);
    }
    catch (const std::exception&)
    {
        rejected = true;
    }
    require(rejected, "Non-float display placement accepted");
    ga::render::MeshFrame frame;
    const auto geometry = std::make_shared<ga::render::MeshGeometry>();
    constexpr auto MaximumId = (std::numeric_limits<std::uint64_t>::max)();
    frame.meshes.push_back({MaximumId, geometry});
    frame.meshes.push_back({MaximumId - 1, geometry});
    const GASpatialOperandDisplay operand{geometry, matrix, 9, 2};
    gaAppendSpatialOperand(frame, operand);
    ga::render::validateMeshFrame(frame);
    const auto& draw = frame.meshes.back();
    require(draw.id == MaximumId - 2 && draw.geometry == geometry && draw.model == matrix && draw.wireframe &&
                !draw.batchGroup,
            "Overlay identity/style aliases stock or copies source");
}
} // namespace
int main()
{
    try
    {
        synchronizedDisplay();
        matricesAndIds();
        pathProjection();
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
