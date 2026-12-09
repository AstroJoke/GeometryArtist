#include "GASpatialPoseSession.h"

#include <atomic>
#include <future>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace ga::coordinates;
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
    explicit Shape(unsigned generation = 0)
        : generation(generation)
    {
    }
    std::optional<ga::spatial_scene::Bounds> bounds() const noexcept override
    {
        return ga::spatial_scene::Bounds{{-5, -5, -5}, {5, 5, 5}};
    }
    GADataHandle exportGeometry(const char*, GADataStore&) const override
    {
        return GAInvalidDataHandle;
    }
    const unsigned generation;
};
struct Control
{
    std::atomic<unsigned> prepared = 0, computed = 0;
    unsigned failAt = 0, gateAt = 0;
    bool throwEnclosure = false, allowTranslations = false;
    std::vector<GASpatialMotionRequest> observed;
    std::promise<void> entered, release;
    std::shared_future<void> gate;
    GASpatialGeometry expectedSource;
    std::thread::id owner = std::this_thread::get_id();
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
        const auto call = ++control->computed;
        require(std::this_thread::get_id() != control->owner, "Difference on owner");
        if (call == control->failAt)
            return {GAGeometryStatus::Failed, {}, "Injected sample failure"};
        const auto shape = std::dynamic_pointer_cast<const Shape>(input);
        return {GAGeometryStatus::Success, std::make_shared<Shape>(shape->generation + 1), {}};
    }
    std::shared_ptr<Control> control;
};
class Geometry : public IGASpatialGeometryBackend
{
public:
    explicit Geometry(std::shared_ptr<Control> c)
        : control(std::move(c))
    {
    }
    GASpatialGeometryResult importGeometry(const GADataObject&) const override
    {
        return {};
    }
    std::unique_ptr<IGASpatialBooleanWorker> createWorker(const GASpatialGeometry&) const override
    {
        return std::make_unique<Worker>(control);
    }
    std::shared_ptr<Control> control;
};
class Motion : public IGASpatialMotionBackend
{
public:
    explicit Motion(std::shared_ptr<Control> c)
        : control(std::move(c))
    {
    }
    std::optional<ga::spatial_scene::Bounds> enclose(const GASpatialMotionRequest& r) const override
    {
        if (control->throwEnclosure)
            throw std::runtime_error("Injected enclosure failure");
        require(r.source == control->expectedSource &&
                    (control->allowTranslations || r.operation == GASpatialMotionOperation::Placement),
                "Lost original source or used sweep");
        return r.source->bounds();
    }
    GASpatialGeometryResult prepare(const GASpatialMotionRequest& r) const override
    {
        const auto call = ++control->prepared;
        control->observed.push_back(r);
        require(std::this_thread::get_id() != control->owner, "Pose preparation on owner");
        if (call == control->gateAt)
        {
            control->entered.set_value();
            require(control->gate.wait_for(std::chrono::seconds(5)) == std::future_status::ready,
                    "Preparation gate timeout");
        }
        return {GAGeometryStatus::Success, r.source, {}};
    }
    std::shared_ptr<Control> control;
};
std::shared_ptr<const GASpatialPoseSequence> sequence(const GASpatialGeometry& source)
{
    const RigidPose points[] = {{{0, 0, 0}, {}}, {{3, 0, 0}, axisAngle({0, 0, 1}, std::numbers::pi)}};
    GASpatialPoseSequencePolicy policy;
    policy.sampling.maximumTranslationStep = 1;
    policy.sampling.maximumRotationStepRadians = std::numbers::pi / 2;
    return std::make_shared<const GASpatialPoseSequence>(source, FrameId{7}, FrameTransformSnapshot{}, points, policy);
}
void drain(GASpatialPoseSession& session)
{
    unsigned turns = 0;
    while (session.pending())
    {
        require(++turns < 100, "Runner did not drain");
        session.poll();
        session.wait();
    }
}
void nonCutSteps()
{
    auto control = std::make_shared<Control>();
    auto source = std::make_shared<Shape>();
    control->expectedSource = source;
    GASpatialPoseSession session(std::make_shared<Geometry>(control), std::make_shared<Motion>(control));
    const auto id = session.insert(source);
    const auto revision = session.scene().revision();
    const GASpatialPoseOperation rows[] = {{{}, GASpatialMotionOperation::Placement, {}, false},
                                           {{{1, 2, 3}, {}}, GASpatialMotionOperation::Placement, {}, false}};
    auto seq = std::make_shared<GASpatialPoseSequence>(source, FrameId{}, FrameTransformSnapshot{}, rows, std::size(rows));
    GASpatialPoseReport report;
    unsigned progress = 0;
    bool movesPublishedInOrder = true;
    require(session.start(
                seq,
                [&](const auto& done)
                {
                    report = done;
                },
                [&](const auto& step)
                {
                    movesPublishedInOrder &= !step.cut && step.index == progress && step.step.ticket.id == 0 &&
                                             !step.step.timeline.computeStarted && step.step.statistics.booleans == 0;
                    ++progress;
                }),
            "Noncut start");
    drain(session);
    require(movesPublishedInOrder && progress == 2 && report.published == 2 && report.publishedOperations.nonCutPlacements == 2 &&
                report.publishedOperations.placements == 0 && control->prepared == 0 && control->computed == 0 &&
                session.scene().revision() == revision && session.scene().get(id)->geometry == source,
            "Non-cut sequence mutated stock or invoked native worker");
    require(session.start(seq,
                          [&](const auto& done)
                          {
                              report = done;
                          }),
            "Noncut cancel start");
    session.cancel();
    drain(session);
    require(report.status == GASpatialPoseStatus::Cancelled && report.published == 0, "Cancel published non-cut pose");
    control->throwEnclosure = true;
    require(session.start(seq,
                          [&](const auto& done)
                          {
                              report = done;
                          }),
            "Noncut invalid start");
    drain(session);
    require(report.status == GASpatialPoseStatus::Failed && report.published == 0 && control->computed == 0,
            "Invalid non-cut bounds published or computed");
    bool rejected = false;
    try
    {
        const GASpatialPoseOperation bad[] = {{{}, GASpatialMotionOperation::ConvexTranslation, {1, 0, 0}, false}};
        GASpatialPoseSequence invalid(source, {}, {}, bad, std::size(bad));
    }
    catch (const std::invalid_argument&)
    {
        rejected = true;
    }
    require(rejected, "Non-cut sweep accepted");
}
void construction()
{
    auto source = std::make_shared<Shape>();
    RigidPose points[] = {{{0, 0, 0}, {}}, {{1, 0, 0}, {}}, {{1, 0, 0}, {0, 0, 0, -1}}, {{2, 0, 0}, {}}};
    FrameTransformSnapshot parent;
    parent.from = {3};
    parent.to = {4};
    parent.revision = 12;
    parent.steps = {{{{9, 0, 0}, {}}, false}};
    GASpatialPoseSequencePolicy policy;
    policy.sampling.maximumTranslationStep = 1;
    GASpatialPoseSequence plan(source, {7}, parent, points, policy);
    points[1].translation.x = 100;
    parent.steps.clear();
    require(plan.size() == 3 && plan.pose(1).translation.x == 1,
            "Repeated/shared endpoints duplicated or input not captured");
    auto request = plan.request(1);
    require(request.localToScene.from == FrameId{7} && request.localToScene.to == FrameId{4} &&
                request.localToScene.revision == 12 && request.localToScene.steps.size() == 2 &&
                request.localToScene.steps[0].localToParent.translation.x == 1 &&
                request.localToScene.steps[1].localToParent.translation.x == 9,
            "Coordinate edge order/metadata lost");
    policy.maximumSamples = 2;
    bool rejected = false;
    try
    {
        GASpatialPoseSequence invalid(source, {}, {}, points, policy);
    }
    catch (const std::exception&)
    {
        rejected = true;
    }
    require(rejected, "Total/input budget ignored");
    RigidPose invalidPoint{{}, {0, 0, 0, 0}};
    rejected = false;
    try
    {
        GASpatialPoseSequence invalid(source, {}, {}, std::span(&invalidPoint, 1));
    }
    catch (const std::exception&)
    {
        rejected = true;
    }
    require(rejected, "Invalid endpoint accepted");
}
void independentPlacements()
{
    auto source = std::make_shared<Shape>();
    GASpatialPoseSequencePolicy policy;
    policy.mode = GASpatialPoseSequenceMode::IndependentPlacements;
    policy.maximumSamples = 3;
    policy.sampling.maximumSegments = 0; // Not applicable in this mode.
    RigidPose points[] = {{{1000, 0, 0}, {}}, {{-1000, 0, 0}, {0, 0, 0, 2}}, {{-1000, 0, 0}, {0, 0, 0, 2}}};
    const GASpatialPoseSequence plan(source, {}, {}, points, policy);
    require(plan.size() == 3 && plan.pose(1).translation.x == -1000 && plan.pose(2).rotation.w == 1,
            "Independent placements interpolated, deduplicated or not normalized");
    points[1].translation.x = std::numeric_limits<double>::infinity();
    bool rejected = false;
    try
    {
        GASpatialPoseSequence invalid(source, {}, {}, points, policy);
    }
    catch (const std::invalid_argument&)
    {
        rejected = true;
    }
    require(rejected, "Non-finite independent placement accepted");
    points[1].translation.x = 0;
    points[2].rotation = {0, 0, 0, 0};
    rejected = false;
    try
    {
        GASpatialPoseSequence invalid(source, {}, {}, points, policy);
    }
    catch (const std::invalid_argument&)
    {
        rejected = true;
    }
    require(rejected, "Invalid later placement quaternion accepted");
}
void budgetsAndPreparationFailure()
{
    auto control = std::make_shared<Control>();
    control->expectedSource = std::make_shared<Shape>();
    const RigidPose points[] = {{{0, 0, 0}, {}}, {{2, 0, 0}, {}}, {{4, 0, 0}, {}}};
    GASpatialPoseSequencePolicy policy;
    policy.maximumSamples = 4;
    policy.sampling.maximumTranslationStep = 1;
    bool rejected = false;
    try
    {
        GASpatialPoseSequence invalid(control->expectedSource, {}, {}, points, policy);
    }
    catch (const std::length_error&)
    {
        rejected = true;
    }
    require(rejected, "Aggregate budget was applied only per segment");
    const RigidPose still{};
    const GASpatialPoseSequence stationary(control->expectedSource, {}, {}, std::span(&still, 1));
    require(stationary.size() == 1, "Zero motion omitted initial cut");
    control->throwEnclosure = true;
    GASpatialPoseSession session(std::make_shared<Geometry>(control), std::make_shared<Motion>(control));
    const auto id = session.insert(std::make_shared<Shape>());
    GASpatialPoseReport report;
    unsigned completions = 0;
    session.start(sequence(control->expectedSource),
                  [&](const auto& r)
                  {
                      report = r;
                      ++completions;
                  });
    drain(session);
    require(completions == 1 && report.status == GASpatialPoseStatus::Failed && report.published == 0 &&
                !report.lastStep && !report.message.empty() && control->prepared == 0 &&
                std::dynamic_pointer_cast<const Shape>(session.scene().get(id)->geometry)->generation == 0,
            "Owner preparation failure did not finish cleanly");
}
void orderedReplayAndFailure()
{
    for (unsigned failure : {0u, 3u})
    {
        auto control = std::make_shared<Control>();
        control->expectedSource = std::make_shared<Shape>();
        control->failAt = failure;
        GASpatialPoseSession session(std::make_shared<Geometry>(control), std::make_shared<Motion>(control));
        const auto id = session.insert(std::make_shared<Shape>());
        const auto plan = sequence(control->expectedSource);
        GASpatialPoseReport report;
        unsigned callbacks = 0, progress = 0;
        require(session.start(
                    plan,
                    [&](const auto& r)
                    {
                        report = r;
                        ++callbacks;
                    },
                    [&](const auto& p)
                    {
                        require(p.index == progress++, "Progress ordering wrong");
                        bool guarded = false;
                        try
                        {
                            session.active();
                        }
                        catch (const std::logic_error&)
                        {
                            guarded = true;
                        }
                        require(guarded, "Callback re-entry permitted");
                    }),
                "Start rejected");
        require(!session.start(plan, [](const auto&) {}), "Busy runner accepted second sequence");
        require(!session.submitDifference(control->expectedSource), "Static cut interrupted active sequence");
        bool editRejected = false;
        try
        {
            session.clear();
        }
        catch (const std::logic_error&)
        {
            editRejected = true;
        }
        require(editRejected, "Editing active sequence allowed");
        drain(session);
        const auto count = failure ? failure - 1 : plan->size();
        require(callbacks == 1 && report.published == count && report.planned == 4 &&
                    report.status == (failure ? GASpatialPoseStatus::Failed : GASpatialPoseStatus::Completed),
                "Wrong final report");
        require(std::dynamic_pointer_cast<const Shape>(session.scene().get(id)->geometry)->generation == count,
                "Next sample used stale input or successful prefix lost");
        require(control->computed == (failure ? failure : 4) && control->prepared == control->computed,
                "Ran samples after failure");
        require(report.completed >= report.started && report.totals.candidates == control->computed,
                "Summary not accumulated");
        if (!failure)
        {
            const auto run = report.sequence;
            require(session.start(plan,
                                  [&](const auto& r)
                                  {
                                      report = r;
                                  }),
                    "Replay rejected");
            drain(session);
            require(report.sequence > run && report.published == 4 &&
                        std::dynamic_pointer_cast<const Shape>(session.scene().get(id)->geometry)->generation == 8,
                    "Replay failed");
        }
    }
}
void explicitOperations()
{
    auto control = std::make_shared<Control>();
    control->expectedSource = std::make_shared<Shape>();
    control->allowTranslations = true;
    std::vector<GASpatialPoseOperation> operations{
        {{{1, 0, 0}, {}}, GASpatialMotionOperation::Placement, {}},
        {{{100, 0, 0}, {}}, GASpatialMotionOperation::ConvexTranslation, {0, 2, 0}},
        {{{100, 0, 0}, {}}, GASpatialMotionOperation::Placement, {}}};
    FrameTransformSnapshot parent;
    parent.from = {5};
    parent.to = {6};
    parent.revision = 18;
    parent.steps = {{{{9, 0, 0}, {0, 0, 1, 1}}, false}};
    auto plan =
        std::make_shared<const GASpatialPoseSequence>(control->expectedSource, FrameId{4}, parent, operations, 3);
    operations[1].translation.y = 123;
    parent.steps.clear();
    const auto request = plan->request(1);
    require(plan->size() == 3 && request.operation == GASpatialMotionOperation::ConvexTranslation &&
                request.translation.y == 2 && request.translation.x == 0 && request.localToScene.steps.size() == 2 &&
                request.localToScene.steps.front().localToParent.translation.x == 100 &&
                request.localToScene.revision == 18,
            "Explicit source/pose/scene displacement not captured independently");
    auto rejected = [&](std::vector<GASpatialPoseOperation> bad, std::size_t budget = 3)
    {
        try
        {
            GASpatialPoseSequence invalid(control->expectedSource, {}, {}, bad, budget);
            return false;
        }
        catch (const std::exception&)
        {
            return true;
        }
    };
    auto bad = operations;
    bad[1].translationEndpoints = GASpatialTranslationEndpoints{{1, 0, 0}, {2, 0, 0}};
    require(rejected(bad), "Sequence accepted both a displacement and endpoints");
    bad[1].translation = {};
    bad[1].translationEndpoints->to.z = std::numeric_limits<double>::infinity();
    require(rejected(bad), "Sequence accepted a nonfinite endpoint");
    bad = operations;
    bad[0].translationEndpoints = GASpatialTranslationEndpoints{};
    require(rejected(bad), "Placement accepted sweep endpoints");
    bad = operations;
    bad[0].translation.x = 1;
    require(rejected(bad), "Placement ignored displacement");
    bad = operations;
    bad[1].operation = static_cast<GASpatialMotionOperation>(99);
    require(rejected(bad), "Unknown operation accepted");
    bad = operations;
    bad[2].pose.rotation = {0, 0, 0, 0};
    require(rejected(bad), "Invalid late pose was accepted");
    bad = operations;
    bad[1].translation.z = std::numeric_limits<double>::infinity();
    require(rejected(bad) && rejected(operations, 2) && rejected({}), "Invalid displacement or budget accepted");
    GASpatialPoseSession session(std::make_shared<Geometry>(control), std::make_shared<Motion>(control));
    session.insert(std::make_shared<Shape>());
    GASpatialPoseReport report;
    unsigned progress = 0;
    session.start(
        plan,
        [&](const auto& r)
        {
            report = r;
        },
        [&](const auto& p)
        {
            require(p.index == progress++, "Mixed ordering lost");
            const auto& op = plan->operation(p.index);
            require(p.operation == op.operation && p.translation.y == op.translation.y &&
                        p.pose.translation.x == op.pose.translation.x,
                    "Mixed progress describes the wrong operation");
        });
    drain(session);
    require(report.published == 3 && report.plannedOperations.placements == 2 &&
                report.plannedOperations.convexTranslations == 1 && report.publishedOperations.placements == 2 &&
                report.publishedOperations.convexTranslations == 1 && control->observed.size() == 3,
            "Mixed publication/counts failed");
    require(control->observed[2].operation == GASpatialMotionOperation::Placement &&
                control->observed[2].translation.y == 0,
            "Disconnected placement inherited a sweep");
    control->gateAt = control->prepared + 2;
    control->gate = control->release.get_future().share();
    progress = 0;
    session.start(
        plan,
        [&](const auto& r)
        {
            report = r;
        },
        [&](const auto&)
        {
            ++progress;
        });
    while (progress == 0)
    {
        session.poll();
        session.wait();
    }
    session.poll();
    require(control->entered.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready,
            "Mixed cancellation gate missing");
    session.cancel();
    control->release.set_value();
    drain(session);
    require(report.status == GASpatialPoseStatus::Cancelled && report.published == 1 &&
                report.publishedOperations.placements == 1 && report.publishedOperations.convexTranslations == 0,
            "Cancelled sweep was counted as published");
}
void cancellation()
{
    auto control = std::make_shared<Control>();
    control->expectedSource = std::make_shared<Shape>();
    control->gateAt = 2;
    control->gate = control->release.get_future().share();
    GASpatialPoseSession session(std::make_shared<Geometry>(control), std::make_shared<Motion>(control));
    const auto id = session.insert(std::make_shared<Shape>());
    const auto plan = sequence(control->expectedSource);
    GASpatialPoseReport report;
    unsigned progress = 0, completed = 0;
    session.start(
        plan,
        [&](const auto& r)
        {
            report = r;
            ++completed;
        },
        [&](const auto&)
        {
            ++progress;
        });
    while (progress == 0)
    {
        session.poll();
        session.wait();
    }
    session.poll();
    require(control->entered.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready,
            "No active second sample");
    session.cancel();
    control->release.set_value();
    drain(session);
    require(completed == 1 && report.status == GASpatialPoseStatus::Cancelled && report.published == 1 &&
                std::dynamic_pointer_cast<const Shape>(session.scene().get(id)->geometry)->generation == 1,
            "Cancellation published in-flight sample or lost completed prefix");
    const auto calls = control->prepared.load();
    session.start(plan,
                  [&](const auto& r)
                  {
                      report = r;
                      ++completed;
                  });
    session.cancel();
    drain(session);
    require(report.status == GASpatialPoseStatus::Cancelled && report.published == 0 && control->prepared == calls &&
                completed == 2,
            "Cancel before poll still ran geometry");
    bool wrongThreadRejected = std::async(std::launch::async,
                                          [&]
                                          {
                                              try
                                              {
                                                  session.pending();
                                              }
                                              catch (const std::logic_error&)
                                              {
                                                  return true;
                                              }
                                              return false;
                                          })
                                   .get();
    require(wrongThreadRejected, "Owner enforcement missing");
}
} // namespace
int main()
{
    try
    {
        nonCutSteps();
        construction();
        independentPlacements();
        orderedReplayAndFailure();
        budgetsAndPreparationFailure();
        explicitOperations();
        cancellation();
        std::cout << "Pose sequence sessions passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
