#include "GASpatialBooleanSession.h"
#include "IGASpatialSubdivisionBackend.h"

#include <atomic>
#include <future>
#include <iostream>
#include <stdexcept>

using namespace ga::spatial_scene;
namespace
{
void require(bool ok, const char* message)
{
    if (!ok)
        throw std::runtime_error(message);
}
class Shape : public IGASpatialGeometrySnapshot
{
public:
    explicit Shape(Bounds value)
        : value_(value)
    {
    }
    std::optional<Bounds> bounds() const noexcept override
    {
        return value_;
    }
    std::optional<std::size_t> boundaryFaceCount() const noexcept override
    {
        return 12;
    }
    GADataHandle exportGeometry(const char*, GADataStore&) const override
    {
        return GAInvalidDataHandle;
    }

private:
    Bounds value_;
};
GASpatialGeometry box(double lo, double hi)
{
    return std::make_shared<Shape>(Bounds{{lo, lo, lo}, {hi, hi, hi}});
}
class Worker : public IGASpatialBooleanWorker
{
public:
    std::shared_future<void> gate;
    std::promise<void>* entered = nullptr;
    GASpatialGeometryResult difference(const GASpatialGeometry& input) override
    {
        if (gate.valid())
        {
            entered->set_value();
            require(gate.wait_for(std::chrono::seconds(5)) == std::future_status::ready, "Cut gate timeout");
        }
        return {GAGeometryStatus::Success, input, {}};
    }
};
class Backend : public IGASpatialGeometryBackend, public IGASpatialSubdivisionBackend
{
public:
    mutable std::atomic<int> calls = 0;
    mutable std::promise<void> entered, cutEntered;
    std::shared_future<void> cutGate;
    std::promise<void> release;
    std::shared_future<void> gate;
    bool fail = false, duplicate = false;
    const std::thread::id owner = std::this_thread::get_id();
    GASpatialGeometryResult importGeometry(const GADataObject&) const override
    {
        return {};
    }
    std::unique_ptr<IGASpatialBooleanWorker> createWorker(const GASpatialGeometry&) const override
    {
        auto worker = std::make_unique<Worker>();
        worker->gate = cutGate;
        worker->entered = &cutEntered;
        return worker;
    }
    GASpatialPartitionResult partition(const GASpatialGeometry& source, const OctreeCell& cell, double) const override
    {
        require(owner != std::this_thread::get_id(), "Partition ran on owner");
        if (++calls == 1)
            entered.set_value();
        if (gate.valid())
            require(gate.wait_for(std::chrono::seconds(5)) == std::future_status::ready, "Gate timeout");
        if (fail)
            return {GAGeometryStatus::Failed, {}, "Injected failure"};
        GASpatialPartitionResult result;
        for (unsigned char i = 0; i < topology::kChildCount; ++i)
        {
            auto bounds = cell.child(i).bounds();
            bool occupied = true;
            for (int axis = 0; axis < topology::kAxisCount; ++axis)
            {
                bounds.min[axis] = std::max(bounds.min[axis], source->bounds()->min[axis]);
                bounds.max[axis] = std::min(bounds.max[axis], source->bounds()->max[axis]);
                occupied = occupied && bounds.min[axis] < bounds.max[axis];
            }
            if (occupied)
                result.children.push_back(
                    {duplicate ? static_cast<unsigned char>(0) : i, std::make_shared<Shape>(bounds)});
        }
        result.status = GAGeometryStatus::Success;
        return result;
    }
};
void drain(GASpatialBooleanSession& session)
{
    std::size_t turns = 0;
    while (session.pending())
    {
        require(++turns < 1000, "Session did not drain");
        session.poll();
        session.wait();
    }
}
void depthAndBudget()
{
    auto backend = std::make_shared<Backend>();
    GASpatialBooleanSession session(backend);
    auto source = box(0, 8);
    const auto root = session.insert(source);
    require(!session.pending() && !session.poll() && backend->calls == 0, "Insert partitioned implicitly");
    std::size_t reports = 0;
    session.setSubdivisionCompletion(
        [&](const auto& r)
        {
            require(r.status == GASpatialStepStatus::Published && r.children.size() == 8, "Depth publication failed");
            require(r.timeline.computed && r.completed >= *r.timeline.computed, "Missing maintenance timeline");
            ++reports;
        });
    session.requestPrepartition(2);
    drain(session);
    require(session.ids().size() == 64 && reports == 9 && !session.get(root), "Depth request not propagated");
    for (const auto id : session.ids())
        require(session.cell(id)->root == root && session.cell(id)->path.size() == 2, "Lost root/path");
    require(source->bounds()->max[0] == 8, "Input mutated");
    GASpatialSessionPolicy settings;
    settings.subdivision.maxObjects = 7;
    GASpatialBooleanSession limited(backend, settings);
    const auto id = limited.insert(source), revision = limited.revision();
    GASpatialSubdivisionReport report;
    limited.setSubdivisionCompletion(
        [&](const auto& r)
        {
            report = r;
        });
    limited.requestPrepartition();
    drain(limited);
    require(report.status == GASpatialStepStatus::Failed && limited.get(id)->geometry == source &&
                limited.revision() == revision && limited.ids().size() == 1,
            "Budget failure partially published");
}
void requestLimits()
{
    GASpatialSessionPolicy policy;
    policy.subdivision.maxDepth = 1;
    auto backend = std::make_shared<Backend>();
    GASpatialBooleanSession session(backend, policy);
    session.insert(box(0, 2));
    session.requestPrepartition(4);
    drain(session);
    require(session.ids().size() == 8 && backend->calls == 1, "Depth cap ignored");

    policy.subdivision.maxSnapshotFaces = 11;
    GASpatialBooleanSession faceLimited(backend, policy);
    faceLimited.insert(box(0, 2));
    faceLimited.requestPrepartition();
    require(!faceLimited.pending(), "Face budget ignored");

    policy.subdivision.maxSnapshotFaces = 12;
    policy.subdivision.minChildExtent = 1;
    GASpatialBooleanSession extentLimited(backend, policy);
    extentLimited.insert(box(0, 2));
    extentLimited.requestPrepartition();
    require(!extentLimited.pending(), "Extent limit ignored");
}
void failureAndDuplicate()
{
    for (bool duplicate : {false, true})
    {
        auto backend = std::make_shared<Backend>();
        backend->fail = !duplicate;
        backend->duplicate = duplicate;
        GASpatialBooleanSession session(backend);
        const auto id = session.insert(box(0, 2)), revision = session.revision();
        GASpatialSubdivisionReport report;
        session.setSubdivisionCompletion(
            [&](const auto& r)
            {
                report = r;
            });
        session.requestPrepartition();
        drain(session);
        require(report.status == GASpatialStepStatus::Failed && session.revision() == revision && session.get(id),
                "Malformed partition partially published");
        for (int i = 0; i < 5; ++i)
            session.poll();
        require(backend->calls == 1, "Failed revision retried endlessly");
    }
}
void staleAndCancel()
{
    for (int mode = 0; mode < 4; ++mode)
    {
        auto backend = std::make_shared<Backend>();
        backend->gate = backend->release.get_future().share();
        GASpatialBooleanSession session(backend);
        const auto id = session.insert(box(0, 2));
        GASpatialSubdivisionReport report;
        bool received = false;
        session.setSubdivisionCompletion(
            [&](const auto& r)
            {
                report = r;
                received = true;
            });
        session.requestPrepartition();
        session.poll();
        require(backend->entered.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready,
                "No background work");
        if (mode == 0)
        {
            session.submitDifference(box(0, 1),
                                     [](const auto& r)
                                     {
                                         require(r.status == GASpatialStepStatus::Published, "Cut failed");
                                     });
            session.poll(); // marks the parent used before the maintenance result can publish
        }
        else if (mode == 1)
            session.cancel();
        else if (mode == 2)
            session.erase(id);
        else
            session.insert(box(10, 12)); // unrelated ownership change must not invalidate the parent
        backend->release.set_value();
        drain(session);
        require(received, "No completion notification");
        const auto expected = mode == 1   ? GASpatialStepStatus::Cancelled
                              : mode == 3 ? GASpatialStepStatus::Published
                                          : GASpatialStepStatus::Stale;
        require(report.status == expected, "Incorrect maintenance validity");
        require(session.ids().size() == (mode == 3 ? 9 : mode == 2 ? 0 : 1), "Incorrect scene after maintenance");
    }
}
void publicationWindow()
{
    auto backend = std::make_shared<Backend>();
    backend->gate = backend->release.get_future().share();
    std::promise<void> releaseCut, maintenanceReady;
    auto ready = maintenanceReady.get_future();
    backend->cutGate = releaseCut.get_future().share();
    std::atomic<bool> notified = false;
    const auto owner = std::this_thread::get_id();
    GASpatialBooleanSession session(backend, {},
                                    [&]
                                    {
                                        if (std::this_thread::get_id() != owner && !notified.exchange(true))
                                            maintenanceReady.set_value();
                                    });
    const auto first = session.insert(box(0, 2)), second = session.insert(box(10, 12));
    GASpatialSubdivisionReport report;
    session.setSubdivisionCompletion(
        [&](const auto& r)
        {
            report = r;
        });
    session.requestPrepartition();
    session.poll();
    require(backend->entered.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready,
            "Partition not started");
    GASpatialStepReport cutReport;
    session.submitDifference(box(10, 11),
                             [&](const auto& r)
                             {
                                 cutReport = r;
                             });
    session.poll();
    require(backend->cutEntered.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready,
            "Cut not started");
    backend->release.set_value();
    require(ready.wait_for(std::chrono::seconds(5)) == std::future_status::ready, "No maintenance completion wakeup");
    session.poll();
    require(session.ids().size() == 2 && session.get(first) && session.get(second),
            "Maintenance published during active cut");
    releaseCut.set_value();
    drain(session);
    require(cutReport.status == GASpatialStepStatus::Published && report.status == GASpatialStepStatus::Published &&
                session.ids().size() == 9 && session.get(second),
            "Unrelated cut or maintenance invalidated");
}
void idlePolicy()
{
    auto backend = std::make_shared<Backend>();
    GASpatialSessionPolicy policy;
    policy.subdivision.faceLimit = 1;
    policy.subdivision.booleanTimeLimitMs = 0;
    policy.subdivision.idleSteps = 2;
    policy.subdivision.maxDepth = 1;
    GASpatialBooleanSession session(backend, policy);
    SubdivisionReason reason = SubdivisionReason::Prepartition;
    session.setSubdivisionCompletion([&](const auto& report) { reason = report.ticket.reason; });
    session.insert(box(0, 2));
    for (int i = 0; i < 10; ++i)
        session.poll();
    require(backend->calls == 0, "Polling advanced idle age");
    session.submitDifference(box(10, 12), [](const auto&) {});
    drain(session);
    require(backend->calls == 0, "Partition started before idle limit");
    session.submitDifference(box(10, 12), [](const auto&) {});
    drain(session);
    require(backend->calls == 1 && session.ids().size() == 8 && reason == SubdivisionReason::Overload, "Idle overload not scheduled");
}
void slowDifferenceTriggersSubdivision()
{
    auto backend = std::make_shared<Backend>();
    std::promise<void> release;
    backend->cutGate = release.get_future().share();
    GASpatialSessionPolicy policy;
    policy.subdivision.faceLimit = 0;
    policy.subdivision.booleanTimeLimitMs = 1;
    policy.subdivision.idleSteps = 1;
    policy.subdivision.maxDepth = 1;
    GASpatialBooleanSession session(backend, policy);
    const auto root = session.insert(box(0, 2));
    session.submitDifference(box(0, 1), [](const auto& r) { require(r.status == GASpatialStepStatus::Published, "Cut failed"); });
    session.poll();
    require(backend->cutEntered.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready,
            "Cut did not enter worker");
    std::this_thread::sleep_for(std::chrono::milliseconds(3));
    release.set_value();
    drain(session);
    require(session.get(root).has_value() && backend->calls == 0, "Used leaf split too early");
    session.submitDifference(box(10, 12), [](const auto&) {});
    drain(session);
    require(!session.get(root) && backend->calls == 1 && session.ids().size() == 8, "Slow leaf did not split");
}
} // namespace
int main()
{
    try
    {
        depthAndBudget();
        requestLimits();
        failureAndDuplicate();
        staleAndCancel();
        publicationWindow();
        idlePolicy();
        slowDifferenceTriggersSubdivision();
        std::cout << "Subdivision sessions passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
