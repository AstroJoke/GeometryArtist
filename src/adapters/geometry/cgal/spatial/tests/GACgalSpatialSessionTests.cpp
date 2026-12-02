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
        GACgalSpatialGeometryAdapter unions;
        auto a = shape(unions, 0, 2), b = shape(unions, 1, 3), c = shape(unions, 4, 5);
        const std::vector<GASpatialGeometry> inputs{a, b, c};
        auto united = unions.unite(inputs);
        require(united.status == GAGeometryStatus::Success && std::abs(volume(united.geometry) - 16) < VolumeTolerance,
                "Overlapping/disconnected odd-sized union failed");
        require(volume(a) == 8 && volume(b) == 8 && volume(c) == 1, "Union mutated inputs");
        require(unions.unite({}).status == GAGeometryStatus::InvalidArgument, "Empty union accepted");
        const std::vector<GASpatialGeometry> bad{a, {}};
        require(unions.unite(bad).status == GAGeometryStatus::InvalidArgument, "Null union accepted");
        const std::vector<GASpatialGeometry> single{a};
        auto copy = unions.unite(single);
        require(copy.status == GAGeometryStatus::Success && copy.geometry != a && volume(copy.geometry) == 8,
                "Single union did not return independent geometry");
        auto empty = unions.createWorker(a)->difference(a);
        const std::vector<GASpatialGeometry> withEmpty{empty.geometry, a};
        require(volume(unions.unite(withEmpty).geometry) == 8, "Empty solid union failed");
        const std::vector<GASpatialGeometry> touching{shape(unions, 0, 1), shape(unions, 1, 2)};
        require(unions.unite(touching).status == GAGeometryStatus::InvalidGeometry,
                "Final non-manifold union accepted");
        auto bridged = touching;
        bridged.push_back(shape(unions, .5, 1.5));
        auto connected = unions.unite(bridged);
        require(connected.status == GAGeometryStatus::Success &&
                    std::abs(volume(connected.geometry) - 2.75) < VolumeTolerance,
                "Transient non-manifold union rejected before bridging");
        auto shell = unions.createWorker(shape(unions, 1, 2))->difference(shape(unions, 0, 3));
        const std::vector<GASpatialGeometry> cavity{shell.geometry, c};
        require(std::abs(volume(unions.unite(cavity).geometry) - 27) < VolumeTolerance, "Union filled a cavity");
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
