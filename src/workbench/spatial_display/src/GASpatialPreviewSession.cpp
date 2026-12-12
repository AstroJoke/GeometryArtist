#include "GASpatialPreviewSession.h"

#include "GASpatialDisplayScheduler.h"
#include "GASpatialMeshProjection.h"
#include "GASpatialPoseReportWriter.h"

#include <algorithm>
#include <stdexcept>
#include <thread>
#include <utility>

namespace
{
constexpr std::size_t ImportQueueLimit = 1;
enum class StockReplacement { None, Load, Restore, Merge };
struct ImportJob
{
    std::shared_ptr<const ga::render::MeshGeometry> operand;
    std::string operandError;
    GASpatialWorkflowView toolpath;
    StockReplacement replacement = StockReplacement::None;
    ga::coordinates::FrameTransformSnapshot outputFromScene;
    std::optional<GASpatialOperandSnapshot> placement;
    GASpatialGeometry placedCutter;
    ga::render::Matrix4f model;
    GASpatialGeometryResult result;
    std::shared_ptr<const GASpatialPoseSequence> sequence;
};

} // namespace

class GASpatialPreviewSession::Impl
{
public:
    Impl(std::shared_ptr<const IGASpatialGeometryBackend> b, GASpatialSessionPolicy p, ga::session::Wakeup w,
         std::shared_ptr<const IGASpatialMotionBackend> m, GASpatialPreviewDisplayPolicy displayPolicy,
         GASpatialPoseDiagnosticPolicy diagnosticPolicy)
        : backend(std::move(b))
        , motion(std::move(m))
        , policy(p)
        , displayPolicy(displayPolicy)
        , poseState{.diagnostics = GASpatialPoseDiagnostics(diagnosticPolicy)}
        , wakeup(std::move(w))
        , scene(makeScene())
        , display(std::make_unique<GASpatialDisplayScheduler>(scene->scene(), wakeup))
        , imports({ImportQueueLimit}, wakeup)
    {
    }
    std::unique_ptr<GASpatialPoseSession> makeScene() const
    {
        if (motion)
            return std::make_unique<GASpatialPoseSession>(backend, motion, policy, wakeup);
        return std::make_unique<GASpatialPoseSession>(backend, policy, wakeup);
    }
    const std::thread::id owner = std::this_thread::get_id();
    std::shared_ptr<const IGASpatialGeometryBackend> backend;
    std::shared_ptr<const IGASpatialMotionBackend> motion;
    GASpatialSessionPolicy policy;
    GASpatialPreviewDisplayPolicy displayPolicy;
    std::optional<GASpatialOperandSnapshot> positionedOperand;
    std::optional<GASpatialOperandSnapshot> lastCutOperand;
    std::optional<GASpatialOperandDisplay> desiredOperand, lastCutDisplay, publishedOperand;
    std::string desiredOperandError, lastCutDisplayError, publishedOperandError;
    bool showLastCut = false;
    bool operandDirty = false;
    GASpatialWorkflowView stockView, cutterView, pathView;
    bool workflowChanged = false;

    void publishInputs(const ImportJob& job)
    {
        if (!displayPolicy.prepareWorkflowViews)
            return;
        cutterView = {};
        if (job.operand)
        {
            cutterView.frame.meshes.push_back({1, job.operand, {}, GASpatialDefaultOperandColor});
            cutterView.bounds = job.result.geometry->bounds();
        }
        cutterView.error = job.operandError;
        pathView = job.toolpath;
        workflowChanged = true;
    }

    void updateOperand(const ImportJob& job, std::optional<std::size_t> sample = {})
    {
        showLastCut = sample && !job.sequence->operation(*sample).cut && lastCutOperand.has_value();
        if (sample)
            positionedOperand.emplace(job.result.geometry, gaSpatialOperandEndPlacement(job.sequence->request(*sample)));
        else if (job.placement)
            positionedOperand = job.placement;
        else
            positionedOperand.emplace(job.result.geometry);
        if (!sample)
            publishInputs(job);
        if (!displayPolicy.prepareOperand)
            return;
        operandDirty = true;
        desiredOperand.reset();
        desiredOperandError = job.operandError;
        if (!job.operand)
            return;
        try
        {
            auto model = job.model;
            if (sample)
            {
                model = gaSpatialOperandModel(positionedOperand->request().localToScene);
            }
            desiredOperand = GASpatialOperandDisplay{job.operand, model, 0, sample};
        }
        catch (const std::exception& error)
        {
            desiredOperandError = error.what();
        }
    }
    void publishCutOperand(const ImportJob& job, std::optional<std::size_t> sample = {})
    {
        updateOperand(job, sample);
        lastCutOperand = positionedOperand;
        lastCutDisplay = desiredOperand;
        lastCutDisplayError = desiredOperandError;
    }
    std::uint64_t requestRevision = 0;
    GASpatialPreviewPoseState poseState;
    ga::session::Wakeup wakeup;
    std::unique_ptr<GASpatialPoseSession> scene;
    std::unique_ptr<GASpatialDisplayScheduler> display;
    GASpatialGeometry initialStock;
    std::shared_ptr<const ImportJob> replacementJob;
    ga::coordinates::FrameTransformSnapshot stockToWorld;
    ga::render::Matrix4f stockModel;
    bool stockPlacementDirty = false;
    ga::coordinates::FrameTransformSnapshot worldToStock() const
    {
        auto result = stockToWorld;
        std::swap(result.from, result.to);
        std::reverse(result.steps.begin(), result.steps.end());
        for (auto& step : result.steps)
            step.inverted = !step.inverted;
        return result;
    }
    std::optional<ga::spatial_scene::Bounds> worldBounds(const ga::coordinates::FrameTransformSnapshot& placement) const
    {
        std::optional<ga::spatial_scene::Bounds> result;
        for (auto id : scene->scene().ids())
        {
            const auto body = scene->scene().get(id);
            auto bounds = std::optional(body->object.bounds);
            if (!placement.steps.empty())
            {
                GASpatialMotionRequest request;
                request.source = body->geometry;
                request.localToScene = placement;
                bounds = motion->enclose(request);
            }
            if (!bounds)
                continue;
            if (!bounds->valid())
                throw std::invalid_argument("Invalid world stock bounds");
            if (!result)
                result = bounds;
            else
                for (std::size_t axis = 0; axis < result->min.size(); ++axis)
                {
                    result->min[axis] = std::min(result->min[axis], bounds->min[axis]);
                    result->max[axis] = std::max(result->max[axis], bounds->max[axis]);
                }
        }
        return result;
    }
    std::unique_ptr<GASpatialPoseSession> replacementScene;
    std::unique_ptr<GASpatialDisplayScheduler> replacementDisplay;
    std::shared_ptr<ImportJob> imported;
    std::string error;
    std::optional<ga::spatial_scene::Bounds> publishedBounds;
    ga::session::TaskQueue imports;
    bool enqueueImport(const std::shared_ptr<ImportJob>& job, ga::session::Operation operation, bool poseRequest = false)
    {
        operation.complete = [this, job, poseRequest](const ga::session::StepCompletion& result)
        {
            if (result.status == ga::session::StepStatus::Published)
                imported = job;
            else if (result.status == ga::session::StepStatus::Failed)
            {
                try
                {
                    if (result.error)
                        std::rethrow_exception(result.error);
                    throw std::runtime_error("Spatial preparation failed");
                }
                catch (const std::exception& e)
                {
                    error = e.what();
                }
                catch (...)
                {
                    error = "Unknown spatial preparation failure";
                }
                if (poseRequest)
                {
                    poseState.status = GASpatialPreviewPoseStatus::Failed;
                    poseState.message = error;
                }
            }
        };
        if (!imports.submit(std::move(operation)))
            return false;
        ++requestRevision;
        error.clear();
        return true;
    }
    void notify() const noexcept
    {
        try
        {
            if (wakeup)
                wakeup();
        }
        catch (...)
        {
        }
    }
    void check() const
    {
        if (owner != std::this_thread::get_id())
            throw std::logic_error("Spatial preview owner thread required");
    }
};
GASpatialPreviewSession::GASpatialPreviewSession(std::shared_ptr<const IGASpatialGeometryBackend> backend,
                                                 GASpatialSessionPolicy policy, ga::session::Wakeup wakeup,
                                                 std::shared_ptr<const IGASpatialMotionBackend> motion,
                                                 GASpatialPreviewDisplayPolicy displayPolicy,
                                                 GASpatialPoseDiagnosticPolicy diagnosticPolicy)
    : impl_(std::make_unique<Impl>(std::move(backend), policy, std::move(wakeup), std::move(motion), displayPolicy,
                                   diagnosticPolicy))
{
}
GASpatialPreviewSession::~GASpatialPreviewSession() = default;
bool GASpatialPreviewSession::load(std::shared_ptr<const GADataObject> data)
{
    return submit(std::move(data), true);
}
bool GASpatialPreviewSession::load(std::shared_ptr<const GADataObject> data, GAGeometryInputPrecision precision)
{
    return submit(std::move(data), true, {}, precision);
}
bool GASpatialPreviewSession::hasInitialStock() const
{
    impl_->check();
    return bool(impl_->initialStock);
}
bool GASpatialPreviewSession::restoreInitialStock()
{
    impl_->check();
    if (pending() || !impl_->initialStock)
        return false;
    auto job = std::make_shared<ImportJob>();
    job->replacement = StockReplacement::Restore;
    job->result = {GAGeometryStatus::Success, impl_->initialStock, {}};
    impl_->imported = std::move(job);
    ++impl_->requestRevision;
    impl_->error.clear();
    impl_->notify();
    return true;
}
bool GASpatialPreviewSession::subtract(std::shared_ptr<const GADataObject> data)
{
    return submit(std::move(data), false);
}
bool GASpatialPreviewSession::placeOperand(std::shared_ptr<const GADataObject> data,
                                          ga::coordinates::FrameTransformSnapshot placement)
{
    return submitPlacement(std::move(data), {}, std::move(placement), false);
}
bool GASpatialPreviewSession::repositionOperand(ga::coordinates::FrameTransformSnapshot placement)
{
    impl_->check();
    if (!impl_->positionedOperand)
        return false;
    return submitPlacement({}, impl_->positionedOperand->request().source, std::move(placement), false);
}
bool GASpatialPreviewSession::subtractPositionedOperand()
{
    impl_->check();
    if (pending() || !impl_->positionedOperand || impl_->scene->scene().ids().empty())
        return false;
    auto request = impl_->positionedOperand->request();
    return submitPlacement({}, std::move(request.source), std::move(request.localToScene), true);
}
std::optional<GASpatialOperandSnapshot> GASpatialPreviewSession::captureOperand() const
{
    impl_->check();
    if (pending())
        throw std::logic_error("Cannot capture a cutting operand while preview work is pending");
    return impl_->lastCutOperand;
}
std::optional<GASpatialOperandSnapshot> GASpatialPreviewSession::capturePositionedOperand() const
{
    impl_->check();
    if (pending())
        throw std::logic_error("Cannot capture operand placement while preview work is pending");
    return impl_->positionedOperand;
}
bool GASpatialPreviewSession::submitPlacement(std::shared_ptr<const GADataObject> data, GASpatialGeometry source,
                                             ga::coordinates::FrameTransformSnapshot placement, bool cut)
{
    impl_->check();
    if (pending() || !impl_->motion || (!source && !data))
        return false;

    auto job = std::make_shared<ImportJob>();
    if (cut)
    {
        job->outputFromScene = impl_->worldToStock();
        // The current wireframe may be hidden or unavailable. The cut uses the native placement.
        if (const auto& overlay = impl_->desiredOperand)
        {
            job->model = overlay->model;
            job->operand = overlay->geometry;
        }
        if (!job->operand && !impl_->cutterView.frame.meshes.empty())
            job->operand = impl_->cutterView.frame.meshes.front().geometry;
        job->operandError = impl_->desiredOperandError;
    }
    const auto cachedMesh = source && impl_->desiredOperand ? impl_->desiredOperand->geometry : nullptr;
    ga::session::Operation operation;
    operation.compute = [job, backend = impl_->backend, motion = impl_->motion, display = impl_->displayPolicy.prepareOperand || impl_->displayPolicy.prepareWorkflowViews,
                         data = std::move(data), source = std::move(source), placement = std::move(placement), cachedMesh, cut]
    {
        job->result = source ? GASpatialGeometryResult{GAGeometryStatus::Success, source, {}} : backend->importGeometry(*data);
        if (job->result.status != GAGeometryStatus::Success || !job->result.geometry)
            throw std::runtime_error(job->result.message.empty() ? "Operand import failed" : job->result.message);

        // Validate an absolute placement from the native source before publishing the overlay.
        job->placement.emplace(job->result.geometry, placement);
        auto request = job->placement->request();
        request.outputFromScene = job->outputFromScene;
        auto placed = motion->prepare(request);
        if (placed.status != GAGeometryStatus::Success || !placed.geometry)
            throw std::runtime_error(placed.message.empty() ? "Operand placement failed" : placed.message);
        if (cut)
            job->placedCutter = std::move(placed.geometry);
        else if (display)
        {
            job->model = gaSpatialOperandModel(placement);
            job->operand = cachedMesh ? cachedMesh : gaProjectSpatialMesh(job->result.geometry);
        }
    };
    return impl_->enqueueImport(job, std::move(operation));
}
bool GASpatialPreviewSession::runPoses(std::shared_ptr<const GADataObject> data, GASpatialPreviewMotion motion)
{
    impl_->check();
    if (!impl_->motion)
        return false;
    const auto precision = motion.sourcePrecision;
    return submit(std::move(data), false, std::move(motion), precision);
}
bool GASpatialPreviewSession::runNativePoses(GASpatialGeometry source, GASpatialPreviewMotion motion)
{
    impl_->check();
    if (!impl_->motion || !source || (motion.sourcePrecision && motion.sourcePrecision->coordinateDenominator != 0))
        return false;
    return submit({}, false, std::move(motion), {}, std::move(source));
}
std::uint64_t GASpatialPreviewSession::requestRevision() const
{
    impl_->check();
    return impl_->requestRevision;
}
GASpatialPreviewPoseState GASpatialPreviewSession::poseState() const
{
    impl_->check();
    return impl_->poseState;
}
bool GASpatialPreviewSession::submit(std::shared_ptr<const GADataObject> data, bool replace,
                                    std::optional<GASpatialPreviewMotion> motion,
                                    std::optional<GAGeometryInputPrecision> precision, GASpatialGeometry source)
{
    impl_->check();
    if ((!data && !source) || pending() || (!replace && impl_->scene->scene().ids().empty()))
        return false;
    const bool poseRequest = motion.has_value();
    const auto waypointCount = motion ? motion->waypoints.size() : 0;
    const auto operationCount = motion ? motion->operations.size() : 0;
    const auto posePrecision = motion ? motion->posePrecision : ga::coordinates::PoseInputPrecision{};
    const auto sampling = motion ? std::optional(motion->policy) : std::nullopt;
    auto job = std::make_shared<ImportJob>();
    job->replacement = replace ? StockReplacement::Load : StockReplacement::None;
    if (!replace)
        job->outputFromScene = impl_->worldToStock();
    ga::session::Operation operation;
    operation.compute = [job, data = std::move(data), backend = impl_->backend, motion = std::move(motion), precision,
                         source = std::move(source),
                         placementBackend = impl_->motion, workflow = impl_->displayPolicy.prepareWorkflowViews,
                         prepareOperand = !replace && (impl_->displayPolicy.prepareOperand || impl_->displayPolicy.prepareWorkflowViews)]
    {
        const bool explicitOperations = motion && motion->policy.mode == GASpatialPoseSequenceMode::ExplicitOperations;
        if (motion)
        {
            if (explicitOperations && (motion->operations.empty() || !motion->waypoints.empty()))
                throw std::invalid_argument("Explicit operations require an operation list and no waypoints");
            if (!explicitOperations && (motion->waypoints.empty() || !motion->operations.empty()))
                throw std::invalid_argument("Waypoint mode requires waypoints and no operations");
        }
        job->result = source    ? GASpatialGeometryResult{GAGeometryStatus::Success, source, {}}
                      : precision ? backend->importGeometry(*data, *precision)
                                  : backend->importGeometry(*data);
        if (job->result.status != GAGeometryStatus::Success || !job->result.geometry)
            throw std::runtime_error(job->result.message.empty() ? "Solid import failed" : job->result.message);
        if (explicitOperations)
            job->sequence = std::make_shared<GASpatialPoseSequence>(job->result.geometry, motion->sourceFrame,
                                                                    motion->parentToScene, motion->operations,
                                                                    motion->policy.maximumSamples, motion->posePrecision);
        else if (motion)
            job->sequence = std::make_shared<GASpatialPoseSequence>(job->result.geometry, motion->sourceFrame,
                                                                    motion->parentToScene, motion->waypoints,
                                                                    motion->policy, motion->posePrecision);
        if (!motion && !job->outputFromScene.steps.empty())
        {
            GASpatialMotionRequest request;
            request.source = job->result.geometry;
            request.outputFromScene = job->outputFromScene;
            auto placed = placementBackend->prepare(request);
            if (placed.status != GAGeometryStatus::Success || !placed.geometry)
                throw std::runtime_error(placed.message.empty() ? "World-to-stock placement failed" : placed.message);
            job->placedCutter = std::move(placed.geometry);
        }
        if (workflow && job->sequence)
        {
            try
            {
                job->toolpath = gaProjectToolpath(*job->sequence, motion->policy.mode);
            }
            catch (const std::exception& e)
            {
                job->toolpath.error = e.what();
            }
        }
        if (prepareOperand)
        {
            try
            {
                job->operand = gaProjectSpatialMesh(job->result.geometry);
            }
            catch (const std::exception& e)
            {
                job->operandError = e.what();
            }
            catch (...)
            {
                job->operandError = "Unknown operand display preparation failure";
            }
        }
    };
    if (!impl_->enqueueImport(job, std::move(operation), poseRequest))
        return false;
    if (poseRequest)
    {
        auto diagnostics = std::move(impl_->poseState.diagnostics);
        diagnostics.clear();
        impl_->poseState = {.diagnostics = std::move(diagnostics)};
        impl_->poseState.accepted = ga::session::StepClock::now();
        impl_->poseState.sourcePrecision = precision;
        impl_->poseState.posePrecision = posePrecision;
        impl_->poseState.sampling = sampling;
        impl_->poseState.waypoints = waypointCount;
        impl_->poseState.inputOperations = operationCount;
        impl_->poseState.status = GASpatialPreviewPoseStatus::Preparing;
    }
    return true;
}
bool GASpatialPreviewSession::mergePartitions()
{
    impl_->check();
    if (pending() || impl_->scene->scene().ids().empty())
        return false;
    auto job = std::make_shared<ImportJob>();
    job->replacement = StockReplacement::Merge;
    ga::session::Operation operation;
    // Join stock-local bodies. The existing stock pose is applied to the published frame.
    operation.compute = [job, snapshot = captureMesh(), backend = impl_->backend]
    {
        job->result = snapshot.unite(*backend);
        if (job->result.status != GAGeometryStatus::Success || !job->result.geometry)
            throw std::runtime_error(job->result.message.empty() ? "Native union failed" : job->result.message);
    };
    return impl_->enqueueImport(job, std::move(operation));
}
bool GASpatialPreviewSession::subdivide(unsigned depth)
{
    impl_->check();
    if (pending() || impl_->scene->scene().ids().empty())
        return false;
    try
    {
        impl_->scene->setSubdivisionCompletion(
            [this](const auto& result)
            {
                if (result.status == GASpatialStepStatus::Failed)
                    impl_->error = result.message;
            });
        impl_->scene->requestPrepartition(depth);
        ++impl_->requestRevision;
        impl_->error.clear();
        // Wake the owner so the first maintenance job can start.
        impl_->notify();
        return true;
    }
    catch (const std::exception& e)
    {
        impl_->error = e.what();
        return false;
    }
}
bool GASpatialPreviewSession::poll()
{
    impl_->check();
    impl_->imports.poll();
    if (impl_->imported)
    {
        const auto imported = std::exchange(impl_->imported, {});
        try
        {
            if (imported->replacement != StockReplacement::None)
            {
                auto scene = impl_->makeScene();
                scene->insert(imported->result.geometry);
                auto display = std::make_unique<GASpatialDisplayScheduler>(scene->scene(), impl_->wakeup);
                impl_->replacementDisplay = std::move(display);
                impl_->replacementScene = std::move(scene);
                impl_->replacementJob = imported;
                impl_->replacementDisplay->request();
            }
            else if (imported->placement && !imported->placedCutter)
            {
                impl_->updateOperand(*imported);
                // A preview with no stock needs its first empty frame at revision zero.
                if (impl_->displayPolicy.prepareOperand && impl_->display->revision() != impl_->scene->scene().revision())
                    impl_->display->request();
            }
            else if (imported->sequence)
            {
                impl_->poseState.planned = imported->sequence->size();
                if (!impl_->scene->start(
                        imported->sequence,
                        [this](const GASpatialPoseReport& report)
                        {
                            impl_->poseState.report = report;
                            impl_->poseState.message = report.message;
                            impl_->poseState.published = report.published;
                            switch (report.status)
                            {
                            case GASpatialPoseStatus::Completed:
                                impl_->poseState.status = GASpatialPreviewPoseStatus::Completed;
                                break;
                            case GASpatialPoseStatus::Cancelled:
                                impl_->poseState.status = GASpatialPreviewPoseStatus::Cancelled;
                                break;
                            case GASpatialPoseStatus::Stale:
                                impl_->poseState.status = GASpatialPreviewPoseStatus::Stale;
                                break;
                            case GASpatialPoseStatus::Failed:
                                impl_->poseState.status = GASpatialPreviewPoseStatus::Failed;
                                break;
                            }
                            if (report.status == GASpatialPoseStatus::Failed ||
                                report.status == GASpatialPoseStatus::Stale)
                                impl_->error = report.message;
                        },
                        [this, imported](const GASpatialPoseProgress& progress)
                        {
                            impl_->poseState.latest = progress;
                            gaAccumulatePoseTimings(impl_->poseState.timings, progress.step);
                            impl_->poseState.diagnostics.record(progress);
                            if (progress.step.status == GASpatialStepStatus::Published)
                            {
                                ++impl_->poseState.published;
                                if (progress.cut)
                                    impl_->publishCutOperand(*imported, progress.index);
                                else
                                    impl_->updateOperand(*imported, progress.index);
                            }
                        }, imported->outputFromScene))
                    throw std::runtime_error("Spatial pose runner is busy");
                impl_->publishInputs(*imported);
                impl_->poseState.status = GASpatialPreviewPoseStatus::Running;
            }
            else if (!impl_->scene->submitDifference(imported->placedCutter ? imported->placedCutter : imported->result.geometry,
                                                     [this, imported](const auto& result)
                                                     {
                                                         if (result.status == GASpatialStepStatus::Published)
                                                             impl_->publishCutOperand(*imported);
                                                         else if (result.status == GASpatialStepStatus::Failed)
                                                             impl_->error = result.message;
                                                     }))
                throw std::runtime_error("Spatial difference submission failed");
        }
        catch (const std::exception& e)
        {
            impl_->error = e.what();
            if (imported->sequence)
            {
                impl_->poseState.status = GASpatialPreviewPoseStatus::Failed;
                impl_->poseState.message = impl_->error;
            }
        }
    }
    bool replaced = false;
    if (impl_->replacementDisplay)
    {
        if (impl_->replacementDisplay->poll())
        {
            // Publish the replacement only after its first frame is ready.
            impl_->display = std::move(impl_->replacementDisplay);
            impl_->scene = std::move(impl_->replacementScene);
            const auto job = std::exchange(impl_->replacementJob, {});
            if (job->replacement == StockReplacement::Load)
            {
                impl_->initialStock = job->result.geometry;
                if (impl_->displayPolicy.prepareWorkflowViews)
                    impl_->stockView = {impl_->display->frame(), impl_->initialStock->bounds(), {}};
                impl_->stockToWorld = {};
                impl_->stockModel = {};
            }
            if (job->replacement != StockReplacement::Merge)
            {
                impl_->cutterView = {};
                impl_->pathView = {};
                impl_->positionedOperand.reset();
                impl_->lastCutOperand.reset();
                impl_->lastCutDisplay.reset();
                impl_->lastCutDisplayError.clear();
                impl_->showLastCut = false;
                impl_->desiredOperand.reset();
                impl_->publishedOperand.reset();
                impl_->desiredOperandError.clear();
                impl_->publishedOperandError.clear();
                impl_->operandDirty = false;
            }
            replaced = true;
        }
        else if (!impl_->replacementDisplay->pending())
        {
            impl_->error = impl_->replacementDisplay->error();
            impl_->replacementDisplay.reset();
            impl_->replacementScene.reset();
            impl_->replacementJob.reset();
        }
    }
    const auto revision = impl_->scene->scene().revision();
    impl_->scene->poll();
    if (impl_->scene->scene().revision() != revision)
        impl_->display->request();
    const bool stockChanged = impl_->display->poll() || replaced;
    if (stockChanged)
        impl_->publishedBounds = impl_->worldBounds(impl_->stockToWorld);
    const bool changed = std::exchange(impl_->stockPlacementDirty, false) || stockChanged;
    const bool workflowChanged = std::exchange(impl_->workflowChanged, false);
    settlePoseReport();
    // A committed pose can move on a miss even when the stock revision stays the same.
    if ((changed || impl_->operandDirty) && impl_->display->revision() == impl_->scene->scene().revision())
    {
        const bool operandChanged = impl_->operandDirty;
        impl_->publishedOperand = impl_->showLastCut ? impl_->lastCutDisplay : impl_->desiredOperand;
        impl_->publishedOperandError = impl_->showLastCut ? impl_->lastCutDisplayError : impl_->desiredOperandError;
        if (impl_->publishedOperand)
            impl_->publishedOperand->sceneRevision = impl_->scene->scene().revision();
        impl_->operandDirty = false;
        return changed || operandChanged || workflowChanged;
    }
    return changed || workflowChanged;
}
void GASpatialPreviewSession::settlePoseReport()
{
    auto& state = impl_->poseState;
    if (gaPoseReportTerminal(state.status) && !state.settled && !pending())
    {
        state.settled = ga::session::StepClock::now();
        state.displayError = impl_->display->error();
    }
}
void GASpatialPreviewSession::wait()
{
    impl_->check();
    impl_->imports.wait();
    impl_->scene->wait();
    impl_->display->wait();
    if (impl_->replacementDisplay)
        impl_->replacementDisplay->wait();
}
void GASpatialPreviewSession::cancel()
{
    impl_->check();
    if (impl_->poseState.status == GASpatialPreviewPoseStatus::Preparing)
        impl_->poseState.status = GASpatialPreviewPoseStatus::Cancelled;
    impl_->imports.cancel();
    impl_->imported.reset();
    impl_->scene->cancel();
    if (impl_->replacementDisplay)
        impl_->replacementDisplay->clear();
    settlePoseReport();
    impl_->notify();
}
bool GASpatialPreviewSession::pending() const
{
    impl_->check();
    return impl_->imports.pending() || bool(impl_->imported) || bool(impl_->replacementDisplay) ||
           impl_->scene->pending() || impl_->display->pending();
}
ga::render::MeshFrame GASpatialPreviewSession::frame() const
{
    impl_->check();
    auto frame = impl_->display->frame();
    for (auto& draw : frame.meshes)
        draw.model = impl_->stockModel;
    return frame;
}
GASpatialWorkflowView GASpatialPreviewSession::workflowView(GASpatialWorkflowStep step) const
{
    impl_->check();
    switch (step)
    {
    case GASpatialWorkflowStep::Stock: return impl_->stockView;
    case GASpatialWorkflowStep::Cutter: return impl_->cutterView;
    case GASpatialWorkflowStep::Toolpath: return impl_->pathView;
    case GASpatialWorkflowStep::MachinedStock: return {frame(), bounds(), {}};
    }
    throw std::invalid_argument("Unknown workflow step");
}
std::optional<ga::spatial_scene::Bounds> GASpatialPreviewSession::bounds() const
{
    impl_->check();
    return impl_->publishedBounds;
}
GASpatialDisplayStatistics GASpatialPreviewSession::displayStatistics() const
{
    impl_->check();
    return impl_->display->statistics();
}
std::string GASpatialPreviewSession::error() const
{
    impl_->check();
    return impl_->error.empty() ? impl_->display->error() : impl_->error;
}

GASpatialMeshSnapshot GASpatialPreviewSession::captureMesh() const
{
    impl_->check();
    if (pending())
        throw std::logic_error("Cannot capture a mesh while preview work is pending");
    return GASpatialMeshSnapshot::capture(impl_->scene->scene());
}

std::optional<GASpatialOperandDisplay> GASpatialPreviewSession::operandDisplay() const
{
    impl_->check();
    return impl_->publishedOperand;
}
std::string GASpatialPreviewSession::operandDisplayError() const
{
    impl_->check();
    return impl_->publishedOperandError;
}

bool GASpatialPreviewSession::setStockPlacement(ga::coordinates::FrameTransformSnapshot placement)
{
    impl_->check();
    if (pending() || !impl_->initialStock || impl_->display->revision() != impl_->scene->scene().revision() ||
        (!placement.steps.empty() && (!impl_->motion || !impl_->motion->supportsOutputFrame())))
        return false;
    try
    {
        auto model = gaSpatialOperandModel(placement);
        // The full original stock must also be displayable if restored after a partial or complete cut.
        if (!placement.steps.empty())
        {
            GASpatialMotionRequest request;
            request.source = impl_->initialStock;
            request.localToScene = placement;
            const auto initialBounds = impl_->motion->enclose(request);
            if (!initialBounds || !initialBounds->valid())
                throw std::invalid_argument("Invalid initial stock bounds at this placement");
        }
        auto bounds = impl_->worldBounds(placement);
        impl_->stockToWorld = std::move(placement);
        impl_->stockModel = model;
        impl_->publishedBounds = bounds;
        impl_->stockPlacementDirty = true;
        ++impl_->requestRevision;
        impl_->error.clear();
        impl_->notify();
        return true;
    }
    catch (const std::exception& error)
    {
        impl_->error = error.what();
        return false;
    }
}
ga::coordinates::FrameTransformSnapshot GASpatialPreviewSession::stockPlacement() const
{
    impl_->check();
    return impl_->stockToWorld;
}
GASpatialMeshSnapshot GASpatialPreviewSession::captureWorldMesh() const
{
    return captureMesh().withPlacement(impl_->motion, impl_->stockToWorld);
}
