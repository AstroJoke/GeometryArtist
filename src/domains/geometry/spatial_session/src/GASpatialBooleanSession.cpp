#include "GASpatialBooleanSession.h"

#include "GASpatialOctree.h"
#include "IGASpatialSubdivisionBackend.h"

#include <algorithm>
#include <exception>
#include <limits>
#include <map>
#include <stdexcept>
#include <thread>
#include <utility>
#ifdef GA_SPATIAL_USE_OPENMP
#include <omp.h>
#endif

namespace
{
using namespace ga::spatial_scene;
int workerCount(std::size_t candidates, std::size_t limit, bool maintenance)
{
    int available = 1;
#ifdef GA_SPATIAL_USE_OPENMP
    available = std::max(1, omp_get_max_threads());
#endif
    if (maintenance && available > 1)
        --available;
    const auto requested = limit ? std::min(limit, static_cast<std::size_t>(available)) : available;
    return static_cast<int>(std::min(candidates, static_cast<std::size_t>(requested)));
}
bool positiveOverlap(const Bounds& a, const Bounds& b)
{
    for (int axis = 0; axis < topology::kAxisCount; ++axis)
        if (a.max[axis] <= b.min[axis] || b.max[axis] <= a.min[axis])
            return false;
    return true;
}
class StaticOperand : public IGASpatialOperandPreparation
{
public:
    explicit StaticOperand(GASpatialGeometry geometry)
        : geometry_(std::move(geometry))
    {
    }
    std::optional<Bounds> bounds() const noexcept override
    {
        return geometry_->bounds();
    }
    GASpatialGeometryResult prepare() const override
    {
        return {GAGeometryStatus::Success, geometry_, {}};
    }

private:
    GASpatialGeometry geometry_;
};
struct Job
{
    std::shared_ptr<const IGASpatialOperandPreparation> preparation;
    std::optional<Bounds> enclosure;
    GASpatialGeometry operand;
    std::uint64_t revision = 0;
    std::vector<GASpatialBody> inputs;
    std::vector<GASpatialGeometryResult> outputs;
    std::vector<std::unique_ptr<IGASpatialBooleanWorker>> workers;
    GASpatialStepStatistics statistics;
    GASpatialCandidateFilterPolicy filterPolicy;
    bool timeDifferences = false;
    std::vector<double> booleanMs;
};
struct PartitionJob
{
    SubdivisionTicket ticket;
    OctreeCell cell;
    GASpatialGeometry source;
    GASpatialPartitionResult result;
};
} // namespace
class GASpatialBooleanSession::Impl
{
public:
    Impl(std::shared_ptr<const IGASpatialGeometryBackend> value, GASpatialSessionPolicy settings,
         ga::session::Wakeup wakeup)
        : backend(std::move(value))
        , policy(settings)
        , partitionBackend(std::dynamic_pointer_cast<const IGASpatialSubdivisionBackend>(backend))
        , subdivision(settings.subdivision)
        , maintenance({1}, wakeup)
        , session(settings.queue, std::move(wakeup))
    {
        if (!backend)
            throw std::invalid_argument("Missing spatial geometry backend");
    }
    void checkOwner() const
    {
        if (owner != std::this_thread::get_id() || inCallback)
            throw std::logic_error("Spatial session requires its owner thread outside callbacks");
    }
    void checkRevision() const
    {
        if (version == std::numeric_limits<std::uint64_t>::max())
            throw std::overflow_error("Scene revision exhausted");
    }
    void prepare(Job& job)
    {
        subdivision.beginStep();
        job.timeDifferences = partitionBackend && policy.subdivision.enabled && policy.subdivision.booleanTimeLimitMs > 0;
        job.filterPolicy = policy.candidateFilter;
        job.revision = version;
        const auto& bounds = job.enclosure;
        if (!bounds)
            return;
        const auto query = tree.query(*bounds);
        job.statistics.visitedCells = query.visitedCells;
        job.statistics.testedObjects = query.testedObjects;
        for (const auto id : query.ids)
        {
            const auto object = *tree.get(id);
            if (positiveOverlap(object.bounds, *bounds))
            {
                job.inputs.push_back({object, bodies.at(id)});
                observe(subdivision, object, bodies.at(id), 0, true);
            }
        }
        job.statistics.candidates = job.inputs.size();
        job.workers.resize(workerCount(job.inputs.size(), policy.maxWorkers, maintenance.pending()));
    }
    static void preparePrivate(Job& job, const IGASpatialGeometryBackend& backend)
    {
        if (job.workers.empty())
            return;
        const auto prepared = job.preparation->prepare();
        if (prepared.status != GAGeometryStatus::Success || !prepared.geometry)
            throw std::runtime_error(prepared.message.empty() ? "Operand preparation failed" : prepared.message);
        job.operand = prepared.geometry;
        const auto actual = job.operand->bounds();
        if (!actual)
        {
            job.statistics.preparedBoundsRejected = job.inputs.size();
            job.inputs.clear();
            job.workers.clear();
            return;
        }
        if (!actual->valid() || !job.enclosure->contains(*actual))
            throw std::runtime_error("Prepared operand escaped its conservative query enclosure");
        job.statistics.preparedBoundsRejected = std::erase_if(job.inputs,
                                                              [&](const auto& input)
                                                              {
                                                                  return !positiveOverlap(input.object.bounds, *actual);
                                                              });
        if (!job.inputs.empty() && job.filterPolicy.enabled)
        {
            std::vector<ConservativeHalfspace> planes;
            const auto began = ga::session::StepClock::now();
            try
            {
                planes = backend.candidateHalfspaces(job.operand, job.filterPolicy);
            }
            catch (...)
            {
                ++job.statistics.filterFailures;
            }
            const auto preparedAt = ga::session::StepClock::now();
            job.statistics.filterPreparationMs = std::chrono::duration<double, std::milli>(preparedAt - began).count();
            job.statistics.halfspacePlanes = planes.size();
            if (!planes.empty())
            {
                job.statistics.halfspaceTested = job.inputs.size();
                job.statistics.halfspaceRejected =
                    std::erase_if(job.inputs,
                                  [&](const auto& input)
                                  {
                                      return outsideConvexHalfspaces(input.object.bounds, planes);
                                  });
            }
            job.statistics.filterEvaluationMs =
                std::chrono::duration<double, std::milli>(ga::session::StepClock::now() - preparedAt).count();
        }
        // Compact captured IDs/snapshots only; copy operands for workers after conservative rejection.
        job.statistics.booleanCandidates = job.inputs.size();
        job.outputs.resize(job.inputs.size());
        if (job.timeDifferences)
            job.booleanMs.resize(job.inputs.size());
        job.workers.resize(std::min(job.workers.size(), job.inputs.size()));
        const auto count = static_cast<int>(job.workers.size());
        if (!count)
            return;
        std::vector<std::exception_ptr> errors(count);
#ifdef GA_SPATIAL_USE_OPENMP
#pragma omp parallel for num_threads(count) schedule(static)
#endif
        for (int i = 0; i < count; ++i)
        {
            try
            {
                job.workers[i] = backend.createWorker(job.operand);
                if (!job.workers[i])
                    throw std::runtime_error("Backend returned no worker");
            }
            catch (...)
            {
                errors[i] = std::current_exception();
            }
        }
        for (const auto& worker : job.workers)
            if (worker)
                ++job.statistics.preparedWorkers;
        for (const auto& error : errors)
            if (error)
                std::rethrow_exception(error);
    }
    static GASpatialGeometryResult difference(Job& job, std::size_t index, IGASpatialBooleanWorker& worker)
    {
        if (!job.timeDifferences)
            return worker.difference(job.inputs[index].geometry);
        const auto started = ga::session::StepClock::now();
        auto result = worker.difference(job.inputs[index].geometry);
        job.booleanMs[index] = std::chrono::duration<double, std::milli>(ga::session::StepClock::now() - started).count();
        return result;
    }
    static void compute(Job& job)
    {
        const auto count = static_cast<int>(job.workers.size());
        if (!count)
            return;
        if (count == 1)
        {
            job.statistics.usedWorkers = 1;
            for (std::size_t i = 0; i < job.inputs.size(); ++i)
            {
                ++job.statistics.booleans;
                job.outputs[i] = difference(job, i, *job.workers.front());
                if (job.outputs[i].status != GAGeometryStatus::Success || !job.outputs[i].geometry)
                    break;
            }
            return;
        }
#ifdef GA_SPATIAL_USE_OPENMP
        if (job.inputs.size() > static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()))
            throw std::overflow_error("Candidate range exhausted");
        job.statistics.booleans = job.inputs.size();
        std::vector<std::exception_ptr> errors(job.inputs.size());
#pragma omp parallel num_threads(count)
        {
            const int worker = omp_get_thread_num();
#pragma omp single
            job.statistics.usedWorkers = omp_get_num_threads();
#pragma omp for schedule(dynamic, 1)
            for (std::ptrdiff_t i = 0; i < static_cast<std::ptrdiff_t>(job.inputs.size()); ++i)
            {
                // Keep exceptions inside the team until every candidate has finished.
                try
                {
                    job.outputs[i] = difference(job, i, *job.workers[worker]);
                }
                catch (...)
                {
                    errors[i] = std::current_exception();
                }
            }
        }
        for (const auto& error : errors)
            if (error)
                std::rethrow_exception(error);
#endif
    }
    void publish(Job& job, GASpatialStepReport& report)
    {
        if (version != job.revision)
        {
            report.status = GASpatialStepStatus::Stale;
            return;
        }
        std::vector<OctreeReduction> changes;
        changes.reserve(job.inputs.size());
        for (std::size_t i = 0; i < job.inputs.size(); ++i)
        {
            const auto& output = job.outputs[i];
            if (output.status != GAGeometryStatus::Success || !output.geometry)
                throw std::runtime_error(output.message.empty() ? "Spatial difference failed" : output.message);
            auto bounds = output.geometry->bounds();
            if (bounds)
            {
                if (!bounds->valid())
                    throw std::runtime_error("Invalid result enclosure");
                // A difference is a subset. Intersect conservative bounds to avoid roundoff relocation.
                for (int axis = 0; axis < topology::kAxisCount; ++axis)
                {
                    bounds->min[axis] = std::max(bounds->min[axis], job.inputs[i].object.bounds.min[axis]);
                    bounds->max[axis] = std::min(bounds->max[axis], job.inputs[i].object.bounds.max[axis]);
                }
                if (!bounds->valid())
                    throw std::runtime_error("Difference is outside input enclosure");
            }
            changes.push_back({job.inputs[i].object.id, job.inputs[i].object.revision, bounds});
        }
        if (!changes.empty())
        {
            checkRevision();
            auto nextPolicy = subdivision;
            for (std::size_t i = 0; i < changes.size(); ++i)
            {
                if (changes[i].bounds)
                {
                    auto object = job.inputs[i].object;
                    ++object.revision;
                    observe(nextPolicy, object, job.outputs[i].geometry, job.timeDifferences ? job.booleanMs[i] : 0, true);
                }
                else
                    nextPolicy.erase(changes[i].id);
            }
            tree.reduce(changes);
            for (std::size_t i = 0; i < changes.size(); ++i)
            {
                if (changes[i].bounds)
                {
                    bodies.at(changes[i].id).swap(job.outputs[i].geometry);
                    ++report.statistics.updated;
                }
                else
                {
                    bodies.erase(changes[i].id);
                    ++report.statistics.erased;
                }
            }
            subdivision = std::move(nextPolicy);
            ++version;
        }
        report.status = GASpatialStepStatus::Published;
    }
    void observe(DeferredSubdivision& state, Object object, const GASpatialGeometry& geometry, double ms, bool used)
    {
        if (!partitionBackend || !policy.subdivision.enabled)
            return;
        const auto location = *tree.cell(object.id);
        object.bounds = location.bounds();
        state.observe(object, geometry->boundaryFaceCount().value_or(0), ms, used,
                      static_cast<unsigned>(location.path.size()));
    }
    void publishPartition(PartitionJob& job, GASpatialSubdivisionReport& report)
    {
        if (!subdivision.current(job.ticket))
        {
            report.status = GASpatialStepStatus::Stale;
            return;
        }
        if (job.result.status != GAGeometryStatus::Success || job.result.children.empty())
            throw std::runtime_error(job.result.message.empty() ? "Partition failed" : job.result.message);
        checkRevision();
        const auto parent = *tree.get(job.ticket.id);
        std::vector<OctreeChild> children;
        for (const auto& child : job.result.children)
        {
            if (!child.geometry || !child.geometry->bounds() || !child.geometry->bounds()->valid())
                throw std::runtime_error("Invalid partition child");
            auto bounds = *child.geometry->bounds();
            const auto domain = job.cell.child(child.octant).bounds();
            for (int axis = 0; axis < topology::kAxisCount; ++axis)
            {
                bounds.min[axis] = std::max({bounds.min[axis], domain.min[axis], parent.bounds.min[axis]});
                bounds.max[axis] = std::min({bounds.max[axis], domain.max[axis], parent.bounds.max[axis]});
            }
            children.push_back({child.octant, bounds});
        }
        // Prepare ownership and policy first; only no-throw moves/swaps follow tree.split's commit.
        auto nextBodies = bodies;
        auto nextPolicy = subdivision;
        nextBodies.erase(job.ticket.id);
        nextPolicy.erase(job.ticket.id);
        report.children = tree.split(job.ticket.id, job.ticket.revision, children, policy.subdivision.maxObjects,
                                     [&](std::span<const Object> objects)
                                     {
                                         for (std::size_t i = 0; i < objects.size(); ++i)
                                         {
                                             const auto& geometry = job.result.children[i].geometry;
                                             nextBodies.emplace(objects[i].id, geometry);
                                             auto object = objects[i];
                                             object.bounds = job.cell.child(children[i].octant).bounds();
                                             nextPolicy.observe(object, geometry->boundaryFaceCount().value_or(0), 0,
                                                                false, job.ticket.depth + 1);
                                             if (job.ticket.reason == SubdivisionReason::Prepartition)
                                                 nextPolicy.requestPrepartition(object.id, job.ticket.targetDepth);
                                         }
                                     });
        bodies.swap(nextBodies);
        subdivision = std::move(nextPolicy);
        ++version;
        report.status = GASpatialStepStatus::Published;
    }
    void schedulePartition()
    {
        if (!partitionBackend || maintenance.pending())
            return;
        const auto ticket = subdivision.select(tree.size());
        if (!ticket)
            return;
        auto job = std::make_shared<PartitionJob>();
        job->ticket = *ticket;
        job->cell = *tree.cell(ticket->id);
        job->source = bodies.at(ticket->id);
        ga::session::Operation operation;
        operation.compute = [job, backend = partitionBackend, extent = policy.subdivision.minChildExtent]
        {
            job->result = backend->partition(job->source, job->cell, extent);
        };
        operation.complete = [this, job](const ga::session::StepCompletion& done)
        {
            GASpatialSubdivisionReport report;
            report.ticket = job->ticket;
            report.timeline = done.timeline;
            if (done.status == ga::session::StepStatus::Cancelled)
                report.status = GASpatialStepStatus::Cancelled;
            else
            {
                try
                {
                    if (done.error)
                        std::rethrow_exception(done.error);
                    publishPartition(*job, report);
                }
                catch (const std::exception& error)
                {
                    report.message = error.what();
                }
                catch (...)
                {
                    report.message = "Partition failed";
                }
            }
            report.sceneRevision = version;
            report.completed = ga::session::StepClock::now();
            if (subdivisionComplete)
            {
                inCallback = true;
                try
                {
                    subdivisionComplete(report);
                }
                catch (...)
                {
                    inCallback = false;
                    throw;
                }
                inCallback = false;
            }
        };
        maintenance.submit(std::move(operation));
    }
    std::shared_ptr<const IGASpatialGeometryBackend> backend;
    const GASpatialSessionPolicy policy;
    std::shared_ptr<const IGASpatialSubdivisionBackend> partitionBackend;
    DeferredSubdivision subdivision;
    GASpatialSubdivisionCompletion subdivisionComplete;
    std::thread::id owner = std::this_thread::get_id();
    bool inCallback = false;
    Octree tree;
    std::map<ObjectId, GASpatialGeometry> bodies;
    std::uint64_t version = 1;
    // Destroy/join the session before scene resources and backend.
    ga::session::TaskQueue maintenance;
    ga::session::TaskQueue session;
};
GASpatialBooleanSession::GASpatialBooleanSession(std::shared_ptr<const IGASpatialGeometryBackend> backend,
                                                 GASpatialSessionPolicy policy, ga::session::Wakeup wakeup)
    : impl_(std::make_unique<Impl>(std::move(backend), policy, std::move(wakeup)))
{
}
GASpatialBooleanSession::~GASpatialBooleanSession() = default;
ObjectId GASpatialBooleanSession::insert(GASpatialGeometry geometry)
{
    impl_->checkOwner();
    impl_->checkRevision();
    if (!geometry || !geometry->bounds() || !geometry->bounds()->valid())
        throw std::invalid_argument("Scene insertion requires nonempty bounded geometry");
    const auto id = impl_->tree.insert(*geometry->bounds());
    try
    {
        impl_->bodies.emplace(id, geometry);
        impl_->observe(impl_->subdivision, *impl_->tree.get(id), geometry, 0, false);
    }
    catch (...)
    {
        impl_->tree.erase(id);
        impl_->bodies.erase(id);
        impl_->subdivision.erase(id);
        throw;
    }
    ++impl_->version;
    return id;
}
bool GASpatialBooleanSession::erase(ObjectId id)
{
    impl_->checkOwner();
    impl_->checkRevision();
    if (!impl_->tree.erase(id))
        return false;
    impl_->bodies.erase(id);
    impl_->subdivision.erase(id);
    ++impl_->version;
    return true;
}
void GASpatialBooleanSession::clear()
{
    impl_->checkOwner();
    impl_->checkRevision();
    impl_->tree.clear();
    impl_->bodies.clear();
    impl_->subdivision.clear();
    ++impl_->version;
}
std::optional<GASpatialBody> GASpatialBooleanSession::get(ObjectId id) const
{
    impl_->checkOwner();
    const auto object = impl_->tree.get(id);
    if (!object)
        return std::nullopt;
    return GASpatialBody{*object, impl_->bodies.at(id)};
}
std::vector<ObjectId> GASpatialBooleanSession::ids() const
{
    impl_->checkOwner();
    return impl_->tree.ids();
}
std::uint64_t GASpatialBooleanSession::revision() const
{
    impl_->checkOwner();
    return impl_->version;
}
std::optional<ga::session::StepTicket> GASpatialBooleanSession::submitDifference(GASpatialGeometry operand,
                                                                                 GASpatialStepCompletion complete)
{
    impl_->checkOwner();
    if (!operand || !complete)
        throw std::invalid_argument("Invalid spatial operation");
    return submitPreparedDifference(std::make_shared<StaticOperand>(std::move(operand)), std::move(complete));
}
std::optional<ga::session::StepTicket>
GASpatialBooleanSession::submitPreparedDifference(std::shared_ptr<const IGASpatialOperandPreparation> operand,
                                                  GASpatialStepCompletion complete)
{
    impl_->checkOwner();
    if (!operand || !complete)
        throw std::invalid_argument("Invalid operand preparation");
    const auto bounds = operand->bounds();
    if (bounds && !bounds->valid())
        throw std::invalid_argument("Invalid preparation enclosure");
    auto job = std::make_shared<Job>();
    job->preparation = std::move(operand);
    job->enclosure = bounds;
    auto* impl = impl_.get();
    ga::session::Operation operation;
    operation.prepare = [impl, job]
    {
        impl->prepare(*job);
    };
    operation.prepareBackground = [backend = impl->backend, job]
    {
        Impl::preparePrivate(*job, *backend);
    };
    operation.compute = [job]
    {
        Impl::compute(*job);
    };
    operation.complete = [impl, job, complete = std::move(complete)](const ga::session::StepCompletion& done)
    {
        GASpatialStepReport report;
        report.ticket = done.ticket;
        report.timeline = done.timeline;
        report.statistics = job->statistics;
        if (done.status == ga::session::StepStatus::Cancelled)
            report.status = GASpatialStepStatus::Cancelled;
        else
        {
            try
            {
                if (done.error)
                    std::rethrow_exception(done.error);
                impl->publish(*job, report);
            }
            catch (const std::exception& error)
            {
                report.message = error.what();
            }
            catch (...)
            {
                report.message = "Spatial operation failed";
            }
        }
        // Callback errors do not roll back publication; always restore the re-entry guard.
        report.sceneRevision = impl->version;
        report.completed = ga::session::StepClock::now();
        impl->inCallback = true;
        try
        {
            complete(report);
        }
        catch (...)
        {
            impl->inCallback = false;
            throw;
        }
        impl->inCallback = false;
    };
    return impl_->session.submit(std::move(operation));
}
std::optional<OctreeCell> GASpatialBooleanSession::cell(ObjectId id) const
{
    impl_->checkOwner();
    return impl_->tree.cell(id);
}
void GASpatialBooleanSession::requestPrepartition(unsigned targetDepth)
{
    impl_->checkOwner();
    if (!impl_->partitionBackend)
        throw std::logic_error("Backend does not support partitioning");
    for (const auto id : impl_->tree.ids())
        impl_->subdivision.requestPrepartition(id, targetDepth);
    impl_->schedulePartition();
}
void GASpatialBooleanSession::setSubdivisionCompletion(GASpatialSubdivisionCompletion complete)
{
    impl_->checkOwner();
    impl_->subdivisionComplete = std::move(complete);
}
bool GASpatialBooleanSession::poll()
{
    impl_->checkOwner();
    bool changed = false;
    if (impl_->session.betweenSteps())
    {
        // Maintenance can compute alongside cuts, but publishes only between foreground steps.
        changed = impl_->maintenance.poll();
        impl_->schedulePartition();
        if (!changed)
            changed = impl_->maintenance.poll();
    }
    changed = impl_->session.poll() || changed;
    if (impl_->session.betweenSteps())
    {
        impl_->schedulePartition();
        changed = impl_->maintenance.poll() || changed;
    }
    return changed;
}
void GASpatialBooleanSession::wait()
{
    impl_->checkOwner();
    impl_->session.wait();
    if (impl_->session.betweenSteps())
        impl_->maintenance.wait();
}
void GASpatialBooleanSession::cancel()
{
    impl_->checkOwner();
    // Cancel queued depth requests; later Boolean steps may trigger fresh overload maintenance.
    DeferredSubdivision next(impl_->policy.subdivision);
    for (const auto& [id, geometry] : impl_->bodies)
        impl_->observe(next, *impl_->tree.get(id), geometry, 0, false);
    impl_->subdivision = std::move(next);
    impl_->session.cancel();
    impl_->maintenance.cancel();
}
bool GASpatialBooleanSession::pending() const
{
    impl_->checkOwner();
    return impl_->session.pending() || impl_->maintenance.pending() ||
           (impl_->partitionBackend && impl_->subdivision.pending(impl_->tree.size()));
}
bool GASpatialBooleanSession::betweenSteps() const
{
    impl_->checkOwner();
    return impl_->session.betweenSteps();
}
bool GASpatialBooleanSession::openMpEnabled() noexcept
{
#ifdef GA_SPATIAL_USE_OPENMP
    return true;
#else
    return false;
#endif
}
