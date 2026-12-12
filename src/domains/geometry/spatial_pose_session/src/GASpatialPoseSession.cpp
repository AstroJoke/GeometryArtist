#include "GASpatialPoseSession.h"

#include "GASpatialMotionPreparation.h"

#include <limits>
#include <stdexcept>
#include <thread>

namespace
{
void countOperation(GASpatialPoseOperationCounts& counts, const GASpatialPoseOperation& operation)
{
    if (!operation.cut)
        ++counts.nonCutPlacements;
    else if (operation.operation == GASpatialMotionOperation::ConvexTranslation)
        ++counts.convexTranslations;
    else
        ++counts.placements;
}
}

class GASpatialPoseSession::Impl
{
public:
    Impl(std::shared_ptr<const IGASpatialGeometryBackend> geometry,
         std::shared_ptr<const IGASpatialMotionBackend> motion, GASpatialSessionPolicy policy,
         ga::session::Wakeup wakeup)
        : motion(std::move(motion))
        , wakeup(std::move(wakeup))
        , spatial(std::move(geometry), policy, this->wakeup)
    {
    }
    void check() const
    {
        if (std::this_thread::get_id() != owner || inCallback)
            throw std::logic_error("Pose session requires its owner outside callbacks");
    }
    void idle() const
    {
        check();
        if (sequence || spatial.pending())
            throw std::logic_error("Drain or cancel the active session before editing");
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
    template <class Function> void callback(Function&& fn)
    {
        inCallback = true;
        try
        {
            fn();
        }
        catch (...)
        {
            inCallback = false;
            throw;
        }
        inCallback = false;
    }
    void finish()
    {
        report.completed = ga::session::StepClock::now();
        auto complete = std::move(completion);
        sequence.reset();
        progress = {};
        terminal = false;
        callback(
            [&]
            {
                complete(report);
            });
    }
    void prepareNext()
    {
        try
        {
            auto request = sequence->request(index);
            request.outputFromScene = outputFromScene;
            if (!sequence->operation(index).cut)
            {
                // Validate only immutable placement bounds; do not allocate a Boolean job or native copy.
                GASpatialStepReport step;
                step.timeline.submitted = ga::session::StepClock::now();
                step.timeline.prepareStarted = step.timeline.submitted;
                const GASpatialMotionPreparation validation(motion, std::move(request));
                step.timeline.prepared = ga::session::StepClock::now();
                step.timeline.publishStarted = step.timeline.prepared;
                step.completed = ga::session::StepClock::now();
                step.status = GASpatialStepStatus::Published;
                step.sceneRevision = spatial.revision();
                ready = std::move(step);
                return;
            }
            auto preparation = std::make_shared<GASpatialMotionPreparation>(motion, std::move(request));
            const auto ticket = spatial.submitPreparedDifference(std::move(preparation),
                                                                 [this](const GASpatialStepReport& step)
                                                                 {
                                                                     ready = step;
                                                                     inFlight = false;
                                                                 });
            if (!ticket)
                throw std::runtime_error("Pose sample queue unexpectedly full");
            inFlight = true;
        }
        catch (const std::exception& error)
        {
            report.message = error.what();
            report.status = GASpatialPoseStatus::Failed;
            terminal = true;
        }
        catch (...)
        {
            report.message = "Pose preparation failed";
            report.status = GASpatialPoseStatus::Failed;
            terminal = true;
        }
    }
    void consume()
    {
        auto step = std::move(*ready);
        ready.reset();
        report.lastStep = step;
        auto& totals = report.totals;
        totals.candidates += step.statistics.candidates;
        totals.preparedBoundsRejected += step.statistics.preparedBoundsRejected;
        totals.halfspacePlanes += step.statistics.halfspacePlanes;
        totals.halfspaceTested += step.statistics.halfspaceTested;
        totals.halfspaceRejected += step.statistics.halfspaceRejected;
        totals.filterFailures += step.statistics.filterFailures;
        totals.booleanCandidates += step.statistics.booleanCandidates;
        totals.booleans += step.statistics.booleans;
        totals.filterPreparationMs += step.statistics.filterPreparationMs;
        totals.filterEvaluationMs += step.statistics.filterEvaluationMs;
        totals.visitedCells += step.statistics.visitedCells;
        totals.testedObjects += step.statistics.testedObjects;
        totals.preparedWorkers += step.statistics.preparedWorkers;
        totals.usedWorkers += step.statistics.usedWorkers;
        totals.updated += step.statistics.updated;
        totals.erased += step.statistics.erased;
        if (step.status == GASpatialStepStatus::Published)
        {
            ++report.published;
            countOperation(report.publishedOperations, sequence->operation(index));
        }
        else
        {
            report.status = step.status == GASpatialStepStatus::Cancelled ? GASpatialPoseStatus::Cancelled
                            : step.status == GASpatialStepStatus::Stale   ? GASpatialPoseStatus::Stale
                                                                          : GASpatialPoseStatus::Failed;
            report.message = step.message;
            terminal = true;
        }
        const auto sampledIndex = index++;
        if (cancelRequested)
        {
            report.status = GASpatialPoseStatus::Cancelled;
            terminal = true;
        }
        else if (!terminal && index == sequence->size())
        {
            report.status = GASpatialPoseStatus::Completed;
            terminal = true;
        }
        // Notify after spatial.poll returns and before the next submission; callback errors do not undo cuts.
        if (progress)
            callback([&]
            {
                const auto& op = sequence->operation(sampledIndex);
                progress({report.sequence, sampledIndex, op.pose, std::move(step), op.operation, op.translation,
                          op.cut, op.translationEndpoints});
            });
    }
    std::shared_ptr<const IGASpatialMotionBackend> motion;
    ga::session::Wakeup wakeup;
    std::thread::id owner = std::this_thread::get_id();
    bool inCallback = false, inFlight = false, cancelRequested = false, terminal = false;
    std::uint64_t nextSequence = 1;
    std::size_t index = 0;
    std::shared_ptr<const GASpatialPoseSequence> sequence;
    GASpatialPoseCompletion completion;
    GASpatialPoseProgressCallback progress;
    ga::coordinates::FrameTransformSnapshot outputFromScene;
    GASpatialPoseReport report;
    std::optional<GASpatialStepReport> ready;
    // Destroy/join spatial work before destroying state captured by its callbacks.
    GASpatialBooleanSession spatial;
};
GASpatialPoseSession::GASpatialPoseSession(std::shared_ptr<const IGASpatialGeometryBackend> geometry,
                                           std::shared_ptr<const IGASpatialMotionBackend> motion,
                                           GASpatialSessionPolicy policy, ga::session::Wakeup wakeup)
    : impl_(std::make_unique<Impl>(std::move(geometry), std::move(motion), policy, std::move(wakeup)))
{
    if (!impl_->motion)
        throw std::invalid_argument("Missing pose motion backend");
}
GASpatialPoseSession::GASpatialPoseSession(std::shared_ptr<const IGASpatialGeometryBackend> geometry,
                                           GASpatialSessionPolicy policy, ga::session::Wakeup wakeup)
    : impl_(std::make_unique<Impl>(std::move(geometry), nullptr, policy, std::move(wakeup)))
{
}
GASpatialPoseSession::~GASpatialPoseSession() = default;
const GASpatialBooleanSession& GASpatialPoseSession::scene() const
{
    impl_->check();
    return impl_->spatial;
}
ga::spatial_scene::ObjectId GASpatialPoseSession::insert(GASpatialGeometry geometry)
{
    impl_->idle();
    return impl_->spatial.insert(std::move(geometry));
}
bool GASpatialPoseSession::erase(ga::spatial_scene::ObjectId id)
{
    impl_->idle();
    return impl_->spatial.erase(id);
}
void GASpatialPoseSession::clear()
{
    impl_->idle();
    impl_->spatial.clear();
}
bool GASpatialPoseSession::submitDifference(GASpatialGeometry operand, GASpatialStepCompletion complete)
{
    impl_->check();
    if (impl_->sequence || impl_->spatial.pending())
        return false;
    return impl_->spatial
        .submitDifference(std::move(operand),
                          [this, complete = std::move(complete)](const auto& report)
                          {
                              if (complete)
                                  impl_->callback(
                                      [&]
                                      {
                                          complete(report);
                                      });
                          })
        .has_value();
}
void GASpatialPoseSession::requestPrepartition(unsigned depth)
{
    impl_->idle();
    impl_->spatial.requestPrepartition(depth);
}
void GASpatialPoseSession::setSubdivisionCompletion(GASpatialSubdivisionCompletion complete)
{
    impl_->idle();
    impl_->spatial.setSubdivisionCompletion([this, complete = std::move(complete)](const auto& report)
    {
        if (complete)
            impl_->callback([&] { complete(report); });
    });
}
bool GASpatialPoseSession::start(std::shared_ptr<const GASpatialPoseSequence> sequence,
                                 GASpatialPoseCompletion complete, GASpatialPoseProgressCallback progress,
                                 ga::coordinates::FrameTransformSnapshot outputFromScene)
{
    impl_->check();
    if (!impl_->motion)
        throw std::logic_error("Pose motion backend unavailable");
    if (!sequence || !complete)
        throw std::invalid_argument("Missing sequence or completion callback");
    if (impl_->sequence || impl_->spatial.pending())
        return false;
    if (impl_->nextSequence == std::numeric_limits<std::uint64_t>::max())
        throw std::overflow_error("Sequence ID exhausted");
    if (!outputFromScene.steps.empty() && !impl_->motion->supportsOutputFrame())
        throw std::invalid_argument("Motion backend does not support an output coordinate frame");
    impl_->outputFromScene = std::move(outputFromScene);
    impl_->report = {};
    impl_->report.sequence = impl_->nextSequence++;
    impl_->report.planned = sequence->size();
    for (std::size_t i = 0; i < sequence->size(); ++i)
        countOperation(impl_->report.plannedOperations, sequence->operation(i));
    impl_->report.started = ga::session::StepClock::now();
    impl_->sequence = std::move(sequence);
    impl_->completion = std::move(complete);
    impl_->progress = std::move(progress);
    impl_->index = 0;
    impl_->inFlight = false;
    impl_->cancelRequested = false;
    impl_->terminal = false;
    impl_->ready.reset();
    impl_->notify();
    return true;
}
bool GASpatialPoseSession::poll()
{
    impl_->check();
    if (impl_->sequence && impl_->terminal)
    {
        impl_->finish();
        return true;
    }
    if (impl_->sequence && !impl_->inFlight && !impl_->ready)
        impl_->prepareNext();
    const auto changed = impl_->spatial.poll();
    const bool publishedPose = impl_->ready.has_value();
    if (impl_->ready)
        impl_->consume();
    if (impl_->sequence && impl_->terminal)
    {
        impl_->finish();
        return true;
    }
    // A completed sample needs another owner wakeup even if the spatial queue became empty.
    if (impl_->sequence && !impl_->inFlight)
        impl_->notify();
    return changed || publishedPose;
}
void GASpatialPoseSession::wait()
{
    impl_->check();
    impl_->spatial.wait();
}
void GASpatialPoseSession::cancel()
{
    impl_->check();
    impl_->spatial.cancel();
    if (impl_->sequence)
    {
        impl_->cancelRequested = true;
        if (!impl_->inFlight)
        {
            impl_->report.status = GASpatialPoseStatus::Cancelled;
            impl_->terminal = true;
        }
        impl_->notify();
    }
}
bool GASpatialPoseSession::active() const
{
    impl_->check();
    return bool(impl_->sequence);
}
bool GASpatialPoseSession::pending() const
{
    impl_->check();
    return impl_->sequence || impl_->spatial.pending();
}
