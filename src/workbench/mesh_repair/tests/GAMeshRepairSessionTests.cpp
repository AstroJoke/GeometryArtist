#include "GAMeshRepairSession.h"

#include <future>
#include <iostream>
#include <thread>
void check(bool v, const char* m)
{
    if (!v)
        throw std::runtime_error(m);
}
class Backend : public IGAMeshInputRepairer
{
public:
    bool fail = false;
    std::shared_future<void> gate;
    std::promise<void>* entered = nullptr;
    std::thread::id owner = std::this_thread::get_id();
    GAMeshInputRepairResult repair(const GADataObject&, const GAMeshInputRepairOptions&) const override
    {
        check(owner != std::this_thread::get_id(), "Repair executed on owner");
        if (entered)
            entered->set_value();
        if (gate.valid())
            check(gate.wait_for(std::chrono::seconds(5)) == std::future_status::ready, "Gate timeout");
        GAMeshInputRepairResult r;
        if (fail)
        {
            r.status = GAGeometryStatus::InvalidGeometry;
            r.message = "fixture failed";
            return r;
        }
        r.status = GAGeometryStatus::Success;
        r.mesh = std::make_unique<GAMeshDataObject>();
        r.report.inputTriangles = 12;
        return r;
    }
};
int main()
{
    try
    {
        auto backend = std::make_shared<Backend>();
        GAMeshRepairSession session(backend);
        auto data = std::make_shared<GAMeshDataObject>();
        auto drain = [&]
        {
            while (session.pending())
            {
                session.poll();
                session.wait();
            }
        };
        check(!session.start({}), "Missing source accepted");
        check(session.start(data) && !session.start(data), "Busy source accepted");
        session.cancel();
        drain();
        check(!session.takeMesh() && session.status() == GAGeometryStatus::Cancelled, "Cancelled result leaked");
        check(session.start(data), "Restart failed");
        drain();
        check(session.takeMesh() != nullptr && session.report().inputTriangles == 12, "Publication failed");
        backend->fail = true;
        check(session.start(data), "Failure start");
        drain();
        check(!session.takeMesh() && !session.error().empty(), "Failed result leaked");
        backend->fail = false;
        std::promise<void> entered, release;
        backend->entered = &entered;
        backend->gate = release.get_future().share();
        check(session.start(data), "Blocked request failed");
        session.poll();
        check(entered.get_future().wait_for(std::chrono::seconds(5)) == std::future_status::ready, "No worker");
        session.cancel();
        release.set_value();
        drain();
        check(!session.takeMesh(), "Late cancellation published");
        std::cout << "Repair session tests passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
