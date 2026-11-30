#include "GASpatialBooleanSession.h"

#include <atomic>
#include <future>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>
using namespace ga::spatial_scene;
namespace
{
void require(bool value, const char* message)
{
    if (!value)
        throw std::runtime_error(message);
}
class Shape : public IGASpatialGeometrySnapshot
{
public:
    explicit Shape(std::optional<Bounds> b)
        : box(b)
    {
    }
    std::optional<Bounds> bounds() const noexcept override
    {
        return box;
    }
    GADataHandle exportGeometry(const char*, GADataStore&) const override
    {
        return GAInvalidDataHandle;
    }
    std::optional<Bounds> box;
};
GASpatialGeometry box(double low, double high)
{
    return std::make_shared<Shape>(Bounds{{low, low, low}, {high, high, high}});
}
struct Control
{
    std::atomic<int> factories = 0, differences = 0;
    bool throwFilter = false;
    std::vector<ConservativeHalfspace> planes;
    std::atomic<unsigned> filters = 0;
    std::atomic<bool> notified = false;
    bool fail = false, throwFactory = false, synchronizePair = false;
    std::thread::id owner = std::this_thread::get_id();
    std::promise<void> entered, release;
    std::shared_future<void> gate;
};
class Worker : public IGASpatialBooleanWorker
{
public:
    explicit Worker(std::shared_ptr<Control> c)
        : control(std::move(c))
    {
    }
    GASpatialGeometryResult difference(const GASpatialGeometry& input) override
    {
        const auto calls = ++control->differences;
        if (control->synchronizePair)
        {
            require(!paired.exchange(true), "One worker processed both synchronized leaves");
            if (calls == 2)
                control->release.set_value();
            require(control->gate.wait_for(std::chrono::seconds(5)) == std::future_status::ready,
                    "Two candidate calls did not overlap");
        }
        else if (control->gate.valid())
        {
            if (!control->notified.exchange(true))
                control->entered.set_value();
            if (control->gate.wait_for(std::chrono::seconds(5)) != std::future_status::ready)
                throw std::runtime_error("Test gate timed out");
        }
        if (control->fail && input->bounds()->min[0] > 0)
            throw std::runtime_error("Injected candidate failure");
        return {GAGeometryStatus::Success, std::make_shared<Shape>(std::nullopt), {}};
    }
    std::atomic<bool> paired = false;
    std::shared_ptr<Control> control;
};
class Backend : public IGASpatialGeometryBackend
{
public:
    std::shared_ptr<Control> control = std::make_shared<Control>();
    GASpatialGeometryResult importGeometry(const GADataObject&) const override
    {
        return {};
    }
    std::vector<ConservativeHalfspace> candidateHalfspaces(const GASpatialGeometry&,
                                                           const GASpatialCandidateFilterPolicy&) const override
    {
        require(std::this_thread::get_id() != control->owner, "Filter prepared on owner");
        ++control->filters;
        if (control->throwFilter)
            throw std::runtime_error("Injected filter failure");
        return control->planes;
    }
    std::unique_ptr<IGASpatialBooleanWorker> createWorker(const GASpatialGeometry&) const override
    {
        require(std::this_thread::get_id() != control->owner, "Worker created on owner thread");
        ++control->factories;
        if (control->throwFactory)
            throw std::runtime_error("Injected preparation failure");
        return std::make_unique<Worker>(control);
    }
};
void drain(GASpatialBooleanSession& session)
{
    while (session.pending())
    {
        session.poll();
        session.wait();
    }
}
void sequenceAndEmptyMotion(std::size_t limit, std::size_t expectedWorkers)
{
    auto backend = std::make_shared<Backend>();
    if (expectedWorkers == 2)
    {
        backend->control->synchronizePair = true;
        backend->control->gate = backend->control->release.get_future().share();
    }
    GASpatialBooleanSession session(backend, {{8}, limit});
    auto original = box(0, 2);
    const auto a = session.insert(original), b = session.insert(box(3, 5));
    std::vector<GASpatialStepReport> reports;
    auto receive = [&](const auto& report)
    {
        reports.push_back(report);
    };
    const auto before = session.revision();
    require(session.submitDifference(box(10, 11), receive).has_value(), "Submit rejected");
    drain(session);
    require(reports.back().status == GASpatialStepStatus::Published && reports.back().statistics.candidates == 0 &&
                backend->control->factories == 0 && session.revision() == before,
            "Empty move prepared geometry");
    session.submitDifference(box(-1, 6), receive);
    session.submitDifference(box(-1, 6), receive);
    drain(session);
    require(reports[1].status == GASpatialStepStatus::Published && reports[1].statistics.erased == 2 &&
                reports[2].statistics.candidates == 0 && session.ids().empty(),
            "Next step used old scene");
    const auto& stats = reports[1].statistics;
    require(stats.preparedWorkers == expectedWorkers && stats.usedWorkers == expectedWorkers &&
                stats.booleans == 2 && backend->control->differences == 2 &&
                backend->control->factories == expectedWorkers, "Incorrect step worker allocation");
    require(reports[2].statistics.preparedWorkers == 0 && reports[2].statistics.usedWorkers == 0,
            "Empty step allocated a worker");
    require(original->bounds().has_value() && !session.get(a) && !session.get(b),
            "Input mutated or empty leaf retained");
    const auto next = session.insert(box(0, 2));
    session.clear();
    require(session.insert(box(0, 2)) > next, "Clear reused identity");
    bool rejected = std::async(std::launch::async,
                               [&]
                               {
                                   try
                                   {
                                       session.ids();
                                       return false;
                                   }
                                   catch (const std::logic_error&)
                                   {
                                       return true;
                                   }
                               })
                        .get();
    require(rejected, "Foreign owner thread accepted");
}
void failureIsAtomic()
{
    auto backend = std::make_shared<Backend>();
    backend->control->fail = true;
    GASpatialBooleanSession session(backend, {{8}});
    const auto a = session.insert(box(0, 2)), b = session.insert(box(3, 5));
    auto original = session.get(a)->geometry;
    const auto before = session.revision();
    GASpatialStepReport report;
    session.submitDifference(box(-1, 6),
                             [&](const auto& r)
                             {
                                 report = r;
                             });
    drain(session);
    require(report.status == GASpatialStepStatus::Failed && report.message == "Injected candidate failure" &&
                session.revision() == before &&
                session.get(a)->geometry == original && session.get(b).has_value(),
            "Failure partially published");
    backend->control->throwFactory = true;
    session.submitDifference(box(-1, 6),
                             [&](const auto& r)
                             {
                                 report = r;
                             });
    drain(session);
    require(report.status == GASpatialStepStatus::Failed && report.message == "Injected preparation failure" &&
                session.revision() == before,
            "Preparation failure published");
}
class Preparation : public IGASpatialOperandPreparation
{
public:
    std::optional<Bounds> enclosure;
    GASpatialGeometry output;
    mutable std::atomic<int> calls = 0;
    const std::thread::id owner = std::this_thread::get_id();
    std::optional<Bounds> bounds() const noexcept override
    {
        return enclosure;
    }
    GASpatialGeometryResult prepare() const override
    {
        ++calls;
        require(std::this_thread::get_id() != owner, "Preparation ran on owner thread");
        return {GAGeometryStatus::Success, output, {}};
    }
};
void deferredPreparation()
{
    auto backend = std::make_shared<Backend>();
    GASpatialBooleanSession session(backend, {{8}, 1});
    const auto id = session.insert(box(0, 2));
    auto original = session.get(id)->geometry;
    auto prepare = std::make_shared<Preparation>();
    prepare->enclosure = Bounds{{10, 10, 10}, {11, 11, 11}};
    GASpatialStepReport report;
    session.submitPreparedDifference(prepare,
                                     [&](const auto& r)
                                     {
                                         report = r;
                                     });
    drain(session);
    require(report.status == GASpatialStepStatus::Published && prepare->calls == 0 && backend->control->factories == 0,
            "Miss prepared geometry");
    prepare = std::make_shared<Preparation>();
    prepare->enclosure = Bounds{{0, 0, 0}, {2, 2, 2}};
    prepare->output = box(-1, 3);
    session.submitPreparedDifference(prepare,
                                     [&](const auto& r)
                                     {
                                         report = r;
                                     });
    drain(session);
    require(report.status == GASpatialStepStatus::Failed && session.get(id)->geometry == original &&
                prepare->calls == 1,
            "Escaped enclosure accepted");
    prepare = std::make_shared<Preparation>();
    prepare->enclosure = Bounds{{0, 0, 0}, {2, 2, 2}};
    prepare->output = std::make_shared<Shape>(std::nullopt);
    const auto revision = session.revision();
    session.submitPreparedDifference(prepare,
                                     [&](const auto& r)
                                     {
                                         report = r;
                                     });
    drain(session);
    require(report.status == GASpatialStepStatus::Published && session.revision() == revision &&
                report.statistics.preparedWorkers == 0 && report.statistics.preparedBoundsRejected == 1,
            "Prepared empty operand changed scene");
    const auto far = session.insert(box(4, 5));
    prepare = std::make_shared<Preparation>();
    prepare->enclosure = Bounds{{0, 0, 0}, {5, 5, 5}};
    prepare->output = box(0, 2);
    session.submitPreparedDifference(prepare,
                                     [&](const auto& r)
                                     {
                                         report = r;
                                     });
    drain(session);
    require(report.status == GASpatialStepStatus::Published && !session.get(id) && session.get(far) &&
                prepare->calls == 1 && report.statistics.candidates == 2 && report.statistics.preparedBoundsRejected == 1 &&
                report.statistics.booleans == 1,
            "Deferred hit did not publish");
}
void candidateFiltering()
{
    for (int mode = 0; mode < 6; ++mode)
    {
        auto backend = std::make_shared<Backend>();
        ConservativeHalfspace plane;
        plane.normal[0] = {1, 1};
        plane.offset = {-2.5, -2.5};
        if (mode == 3)
            plane.normal[0] = {-std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity()};
        if (mode == 4)
            plane.normal[0] = {0, 1};
        if (mode == 5)
            plane.offset = {2, 2};
        backend->control->planes = {plane};
        backend->control->throwFilter = mode == 2;
        GASpatialSessionPolicy policy;
        policy.maxWorkers = 2;
        policy.candidateFilter.enabled = mode != 0;
        GASpatialBooleanSession session(backend, policy);
        const auto a = session.insert(box(0, 2)), b = session.insert(box(3, 5)), revision = session.revision();
        const auto held = session.get(b)->geometry;
        GASpatialStepReport report;
        session.submitDifference(box(-1, 6),
                                 [&](const auto& r)
                                 {
                                     report = r;
                                 });
        drain(session);
        const std::size_t rejected = mode == 1 ? 1 : mode == 5 ? 2 : 0;
        require(report.status == GASpatialStepStatus::Published && report.statistics.candidates == 2 &&
                    report.statistics.halfspaceRejected == rejected &&
                    report.statistics.booleanCandidates == 2 - rejected && report.statistics.booleans == 2 - rejected,
                "Filter candidate accounting incorrect");
        require(report.statistics.filterFailures == (mode == 2 ? 1u : 0u) &&
                    backend->control->filters == (mode == 0 ? 0u : 1u),
                "Disabled/failing filter behavior incorrect");
        if (rejected)
            require(session.get(b)->geometry == held, "Rejected candidate ownership replaced");
        if (mode == 5)
            require(session.revision() == revision && session.get(a) && backend->control->factories == 0,
                    "Entirely rejected batch created workers or changed scene");
    }
    auto backend = std::make_shared<Backend>();
    GASpatialBooleanSession session(backend);
    const auto id = session.insert(box(0, 1)), revision = session.revision();
    auto preparation = std::make_shared<Preparation>();
    preparation->enclosure = Bounds{{0, 0, 0}, {5, 5, 5}};
    preparation->output = box(3, 4);
    GASpatialStepReport report;
    session.submitPreparedDifference(preparation,
                                     [&](const auto& r)
                                     {
                                         report = r;
                                     });
    drain(session);
    require(report.statistics.candidates == 1 && report.statistics.preparedBoundsRejected == 1 &&
                report.statistics.booleans == 0 && backend->control->filters == 0 && session.revision() == revision &&
                session.get(id),
            "Actual prepared bounds did not refine broad query");
}
void interruptedPublication(bool cancel)
{
    auto backend = std::make_shared<Backend>();
    auto control = backend->control;
    control->gate = control->release.get_future().share();
    auto entered = control->entered.get_future();
    GASpatialBooleanSession session(backend, {{8}});
    const auto id = session.insert(box(0, 2));
    std::vector<GASpatialStepReport> reports;
    auto receive = [&](const auto& r)
    {
        reports.push_back(r);
    };
    session.submitDifference(box(-1, 6), receive);
    if (cancel)
        session.submitDifference(box(-1, 6), receive);
    session.poll();
    require(entered.wait_for(std::chrono::seconds(5)) == std::future_status::ready, "Worker never started");
    require(!session.betweenSteps() && session.get(id).has_value(), "Worker modified live geometry");
    if (cancel)
        session.cancel();
    else
    {
        session.clear();
        require(session.insert(box(0, 2)) > id, "Reset reused ID");
    }
    const auto version = session.revision();
    control->release.set_value();
    drain(session);
    require(session.revision() == version && session.ids().size() == 1, "Interrupted result overwrote live scene");
    for (const auto& report : reports)
        require(report.status == (cancel ? GASpatialStepStatus::Cancelled : GASpatialStepStatus::Stale),
                "Incorrect interrupted status");
    require(reports.size() == (cancel ? 2u : 1u), "Completion lost");
}
} // namespace
int main()
{
    try
    {
        const std::size_t teamSize = GASpatialBooleanSession::openMpEnabled() ? 2 : 1;
        sequenceAndEmptyMotion(1, 1);
        sequenceAndEmptyMotion(2, teamSize);
        sequenceAndEmptyMotion(GAAutomaticSpatialWorkerLimit, teamSize);
        deferredPreparation();
        candidateFiltering();
        failureIsAtomic();
        interruptedPublication(false);
        interruptedPublication(true);
        std::cout << "Spatial transaction lifecycle passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
