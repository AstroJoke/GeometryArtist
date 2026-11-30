#include "GACgalGeometryTestMeshes.h"
#include "GACgalSpatialGeometryAdapter.h"
#include "GASpatialBooleanSession.h"

#include <iostream>
using namespace ga::cgal_test;
using namespace ga::spatial_scene;
namespace
{
GASpatialGeometry box(const GACgalSpatialGeometryAdapter& backend, double lo, double hi)
{
    const auto result = backend.importGeometry(*cube(lo, hi));
    require(result.status == GAGeometryStatus::Success, "Box import failed");
    return result.geometry;
}
GASpatialGeometry tetra(const GACgalSpatialGeometryAdapter& backend)
{
    const auto result =
        backend.importGeometry(*mesh({0, 0, 0, 3, 0, 0, 0, 3, 0, 0, 0, 3}, {0, 2, 1, 0, 1, 3, 0, 3, 2, 1, 2, 3}));
    require(result.status == GAGeometryStatus::Success, "Tetrahedron import failed");
    return result.geometry;
}
void drain(GASpatialBooleanSession& session)
{
    while (session.pending())
    {
        session.poll();
        session.wait();
    }
}
void equal(const GACgalSpatialGeometryAdapter& backend, const GASpatialGeometry& a, const GASpatialGeometry& b)
{
    auto one = backend.createWorker(a)->difference(b), two = backend.createWorker(b)->difference(a);
    require(one.status == GAGeometryStatus::Success && two.status == GAGeometryStatus::Success &&
                !one.geometry->bounds() && !two.geometry->bounds(),
            "Filtering changed exact Boolean result");
}
std::vector<GASpatialGeometry> run(bool enabled)
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    const auto operand = tetra(*backend);
    GASpatialSessionPolicy policy;
    policy.maxWorkers = 2;
    policy.candidateFilter.enabled = enabled;
    GASpatialBooleanSession session(backend, policy);
    const auto a = session.insert(box(*backend, 1.5, 2));  // Inside AABB, strictly outside x+y+z<=3.
    const auto b = session.insert(box(*backend, 1, 1.25)); // Exact point contact: retain conservatively.
    const auto c = session.insert(box(*backend, 0, .25));
    const auto d = session.insert(box(*backend, .5, 1.25));
    const auto held = session.get(a)->geometry;
    GASpatialStepReport report;
    session.submitDifference(operand,
                             [&](const auto& r)
                             {
                                 report = r;
                             });
    drain(session);
    require(report.status == GASpatialStepStatus::Published && report.statistics.candidates == 4 &&
                report.statistics.halfspaceRejected == (enabled ? 1u : 0u) &&
                report.statistics.booleans == (enabled ? 3u : 4u) &&
                report.statistics.halfspacePlanes == (enabled ? 4u : 0u) && !session.get(c),
            "Unexpected native filter result");
    require(session.get(b) && session.get(d), "Touching/intersecting candidate was incorrectly discarded");
    if (enabled)
        require(session.get(a)->geometry == held, "Rejected leaf was copied/replaced");
    std::cout << "filter=" << enabled << " candidates=" << report.statistics.candidates
              << " rejected=" << report.statistics.halfspaceRejected << " booleans=" << report.statistics.booleans
              << '\n';
    return {session.get(a)->geometry, session.get(b)->geometry, session.get(d)->geometry};
}
void fallbackAndEmptyWork()
{
    auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
    const auto operand = tetra(*backend);
    GASpatialCandidateFilterPolicy policy;
    const auto planes = backend->candidateHalfspaces(operand, policy);
    require(planes.size() == 4 && outsideConvexHalfspaces({{1.5, 1.5, 1.5}, {2, 2, 2}}, planes) &&
                !outsideConvexHalfspaces({{1, 1, 1}, {1.25, 1.25, 1.25}}, planes),
            "Supporting-plane certificate incorrect");
    policy.maximumFaces = 1;
    require(backend->candidateHalfspaces(operand, policy).empty(), "Face budget ignored");
    policy = {};
    policy.maximumVertices = 1;
    require(backend->candidateHalfspaces(operand, policy).empty(), "Vertex budget ignored");
    const auto hollow = backend->createWorker(box(*backend, 1, 2))->difference(box(*backend, 0, 3));
    require(hollow.status == GAGeometryStatus::Success && backend->candidateHalfspaces(hollow.geometry, {}).empty(),
            "Cavity planes falsely certified as convex");
    GASpatialBooleanSession session(backend);
    const auto id = session.insert(box(*backend, 1.5, 2)), revision = session.revision();
    const auto held = session.get(id)->geometry;
    GASpatialStepReport report;
    session.submitDifference(operand,
                             [&](const auto& r)
                             {
                                 report = r;
                             });
    drain(session);
    require(report.status == GASpatialStepStatus::Published && report.statistics.halfspaceRejected == 1 &&
                report.statistics.preparedWorkers == 0 && report.statistics.booleans == 0 &&
                session.revision() == revision && session.get(id)->geometry == held,
            "All-rejected batch performed work");
    GASpatialBooleanSession cavitySession(backend);
    const auto cavityId = cavitySession.insert(box(*backend, 1.25, 1.5));
    const auto original = cavitySession.get(cavityId)->geometry;
    cavitySession.submitDifference(hollow.geometry,
                                   [&](const auto& r)
                                   {
                                       report = r;
                                   });
    drain(cavitySession);
    require(report.status == GASpatialStepStatus::Published && report.statistics.halfspacePlanes == 0 &&
                report.statistics.booleans == 1,
            "Uncertified cavity did not fall back");
    equal(*backend, original, cavitySession.get(cavityId)->geometry);
}
} // namespace
int main()
{
    try
    {
        const auto baseline = run(false), filtered = run(true);
        GACgalSpatialGeometryAdapter backend;
        for (std::size_t i = 0; i < baseline.size(); ++i)
            equal(backend, baseline[i], filtered[i]);
        fallbackAndEmptyWork();
        std::cout << "Certified candidate filtering passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
