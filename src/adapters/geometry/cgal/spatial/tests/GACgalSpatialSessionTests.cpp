#include "GACgalGeometryTestMeshes.h"
#include "GACgalSpatialGeometryAdapter.h"
#include "GADataStore.h"
#include "GASpatialBooleanSession.h"

#include <array>
#include <iostream>
using namespace ga::cgal_test;
namespace
{
GASpatialGeometry shape(const GACgalSpatialGeometryAdapter& backend, double low, double high)
{
    auto result = backend.importGeometry(*cube(low, high));
    require(result.status == GAGeometryStatus::Success && result.geometry, "Spatial import failed");
    return result.geometry;
}
double volume(const GASpatialGeometry& snapshot)
{
    GADataStore data;
    auto handle = snapshot->exportGeometry("snapshot", data);
    auto mesh = std::dynamic_pointer_cast<const GAMeshDataObject>(data.access(handle));
    require(mesh != nullptr, "Snapshot export failed");
    return signedVolume(*mesh);
}
void drain(GASpatialBooleanSession& session)
{
    while (session.pending())
    {
        session.poll();
        session.wait();
    }
}
std::array<GASpatialGeometry, 2> run(std::size_t workerLimit)
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    auto a = shape(*backend, 0, 2), b = shape(*backend, 3, 5), far = shape(*backend, 10, 12);
    GASpatialBooleanSession session(backend, {{8}, workerLimit});
    const auto aid = session.insert(a), bid = session.insert(b), fid = session.insert(far);
    GASpatialStepReport report;
    session.submitDifference(shape(*backend, 1, 4),
                             [&](const auto& r)
                             {
                                 report = r;
                             });
    drain(session);
    require(report.status == GASpatialStepStatus::Published && report.statistics.candidates == 2 &&
                report.statistics.updated == 2 && report.statistics.erased == 0 && report.statistics.usedWorkers >= 1,
            "Real spatial difference failed");
    require(std::abs(volume(session.get(aid)->geometry) - 7) < VolumeTolerance &&
                std::abs(volume(session.get(bid)->geometry) - 7) < VolumeTolerance && session.get(fid)->geometry == far,
            "Candidate selection or geometry incorrect");
    require(volume(a) == 8 && volume(b) == 8, "Published inputs mutated");
    const auto expectedWorkers = GASpatialBooleanSession::openMpEnabled() ? workerLimit : 1;
    require(report.statistics.preparedWorkers == expectedWorkers && report.statistics.usedWorkers == expectedWorkers,
            "Requested serial/OpenMP test mode was not exercised");
    require(report.timeline.computed && report.completed >= *report.timeline.computed &&
                report.sceneRevision == session.revision(),
            "Completion time/version was not recorded");
    std::array held{session.get(aid)->geometry, session.get(bid)->geometry};
    std::cout << "Worker limit=" << workerLimit << " prepared=" << report.statistics.preparedWorkers
              << " used=" << report.statistics.usedWorkers << '\n';
    session.submitDifference(shape(*backend, -1, 6),
                             [&](const auto& r)
                             {
                                 report = r;
                             });
    drain(session);
    require(report.status == GASpatialStepStatus::Published && report.statistics.erased == 2 &&
                session.ids().size() == 1 && session.get(fid).has_value(),
            "Empty leaves were not deleted");
    require(std::abs(volume(held.front()) - 7) < VolumeTolerance, "Retained snapshot changed");
    return held;
}
} // namespace
int main()
{
    try
    {
        auto serial = run(1), parallel = run(2);
        GACgalSpatialGeometryAdapter backend;
        for (std::size_t i = 0; i < serial.size(); ++i)
        {
            const auto forward = backend.createWorker(serial[i])->difference(parallel[i]);
            const auto reverse = backend.createWorker(parallel[i])->difference(serial[i]);
            require(forward.status == GAGeometryStatus::Success && forward.geometry && !forward.geometry->bounds() &&
                        reverse.status == GAGeometryStatus::Success && reverse.geometry && !reverse.geometry->bounds(),
                    "Serial and parallel leaves differ");
            require(std::abs(volume(serial[i]) - 7) < VolumeTolerance,
                    "Snapshot did not survive session and backend destruction");
        }
        std::cout << "Real CGAL spatial sessions passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
