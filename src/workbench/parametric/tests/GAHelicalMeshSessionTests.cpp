#include "GAHelicalMeshSession.h"

#include <atomic>
#include <future>
#include <iostream>
#include <latch>
#include <thread>

namespace
{
void require(bool value, const char* message)
{
    if (!value)
        throw std::runtime_error(message);
}
class Snapshot final : public IGASpatialGeometrySnapshot
{
public:
    std::optional<ga::spatial_scene::Bounds> bounds() const noexcept override
    {
        return ga::spatial_scene::Bounds{{0, 0, 0}, {1, 1, 1}};
    }
    GADataHandle exportGeometry(const char*, GADataStore&) const override
    {
        return GAInvalidDataHandle;
    }
};
class Backend final : public IGASpatialGeometryBackend
{
public:
    const std::thread::id owner = std::this_thread::get_id();
    mutable std::atomic<unsigned> calls = 0;
    bool fail = false;
    std::latch* entered = nullptr;
    std::latch* release = nullptr;
    GASpatialGeometryResult importGeometry(const GADataObject& object) const override
    {
        require(std::this_thread::get_id() != owner, "Validation ran on owner");
        require(object.type() == GADataObjectType::TriangleMesh, "Wrong generated type");
        ++calls;
        if (entered)
            entered->count_down();
        if (release)
            release->wait();
        if (fail)
            return {GAGeometryStatus::Failed, {}, "Injected validation failure"};
        return {GAGeometryStatus::Success, std::make_shared<Snapshot>(), {}};
    }
    std::unique_ptr<IGASpatialBooleanWorker> createWorker(const GASpatialGeometry&) const override
    {
        return {};
    }
};
GAHelicalMeshRequest request()
{
    GAHelicalMeshRequest r;
    r.profile = {{0, -.03}, {.05, 0}, {0, .03}};
    r.parameters.radius = .35;
    r.parameters.lead = .2;
    r.parameters.turns = .5;
    r.parameters.segmentsPerTurn = 16;
    r.parameters.maxRailChordError = 0;
    r.axialOffset = 2;
    return r;
}
void drain(GAHelicalMeshSession& session)
{
    while (session.pending())
    {
        session.poll();
        session.wait();
    }
}
void test()
{
    auto backend = std::make_shared<Backend>();
    std::atomic<unsigned> wakes = 0;
    GAHelicalMeshSession session(backend,
                                 [&]
                                 {
                                     ++wakes;
                                 });
    require(session.start(request()), "Start rejected");
    require(!session.start(request()), "Busy accepted");
    require(!session.takeMesh() && backend->calls == 0, "Unpublished work leaked");
    drain(session);
    auto mesh = session.takeMesh();
    require(mesh && !session.takeMesh() && session.error().empty() && wakes >= 2, "Result/notification missing");
    require(mesh->vertexCount() == 27 && session.report().segments == 8, "Unexpected segmentation");
    require(mesh->view().positions[1] == 1.97, "Axial offset missing");
    const auto old = mesh->view().positions[0];
    require(session.start(request()), "Cancel fixture start");
    session.cancel();
    drain(session);
    require(!session.takeMesh() && backend->calls == 1, "Queued cancellation validated/published");
    auto invalid = request();
    invalid.profile = {{0, 0}, {1, 1}};
    require(session.start(invalid), "Invalid request not queued");
    drain(session);
    require(!session.error().empty() && !session.takeMesh() && backend->calls == 1,
            "Invalid generator result published");
    backend->fail = true;
    require(session.start(request()), "Failed backend fixture start");
    drain(session);
    require(session.error() == "Injected validation failure" && !session.takeMesh(), "Validation failure published");
    backend->fail = false;
    std::latch entered(1), release(1);
    backend->entered = &entered;
    backend->release = &release;
    require(session.start(request()), "Active cancellation fixture");
    session.poll();
    entered.wait();
    session.cancel();
    require(session.pending(), "Cancelled worker was not drained");
    release.count_down();
    drain(session);
    require(!session.takeMesh() && session.error().empty(), "Cancelled worker published or failed instead");
    backend->entered = nullptr;
    backend->release = nullptr;
    require(session.start(request()), "Restart rejected");
    drain(session);
    require(session.takeMesh() && session.error().empty() && mesh->view().positions[0] == old,
            "Restart damaged old data");
    bool rejected = std::async(std::launch::async,
                               [&]
                               {
                                   try
                                   {
                                       (void)session.pending();
                                       return false;
                                   }
                                   catch (const std::logic_error&)
                                   {
                                       return true;
                                   }
                               })
                        .get();
    require(rejected, "Non-owner access accepted");
}
} // namespace
int main()
{
    try
    {
        test();
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
