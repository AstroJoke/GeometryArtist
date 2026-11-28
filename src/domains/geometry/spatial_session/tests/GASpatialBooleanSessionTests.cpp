#include "GASpatialBooleanSession.h"

#include <atomic>
#include <future>
#include <iostream>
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
    std::atomic<bool> notified = false;
    bool fail = false, throwFactory = false;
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
        ++control->differences;
        if (control->gate.valid())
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
void sequenceAndEmptyMotion()
{
    auto backend = std::make_shared<Backend>();
    GASpatialBooleanSession session(backend, {{8}});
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
    require(report.status == GASpatialStepStatus::Failed && session.revision() == before &&
                session.get(a)->geometry == original && session.get(b).has_value(),
            "Failure partially published");
    backend->control->throwFactory = true;
    session.submitDifference(box(-1, 6),
                             [&](const auto& r)
                             {
                                 report = r;
                             });
    drain(session);
    require(report.status == GASpatialStepStatus::Failed && session.revision() == before,
            "Preparation failure published");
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
        sequenceAndEmptyMotion();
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
