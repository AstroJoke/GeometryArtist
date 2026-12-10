#include "GAMeshCarvingRecipe.h"

#include "GACgalGeometryAdapter.h"
#include "GACgalInputPrecision.h"
#include "GAMeshDataObject.h"

#include <CGAL/AABB_face_graph_triangle_primitive.h>
#include <CGAL/AABB_traits_3.h>
#include <CGAL/AABB_tree.h>
#include <CGAL/Exact_predicates_exact_constructions_kernel.h>
#include <CGAL/IO/OFF.h>
#include <CGAL/Polygon_2_algorithms.h>
#include <CGAL/Polygon_mesh_processing/self_intersections.h>
#include <CGAL/Side_of_triangle_mesh.h>
#include <CGAL/Surface_mesh.h>
#include <GAPoseSampling.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <locale>
#include <numbers>
#include <stdexcept>

namespace
{
using namespace ga::coordinates;
using K = CGAL::Exact_predicates_exact_constructions_kernel;
using Mesh = CGAL::Surface_mesh<K::Point_3>;
using Primitive = CGAL::AABB_face_graph_triangle_primitive<Mesh>;
using Tree = CGAL::AABB_tree<CGAL::AABB_traits_3<K, Primitive>>;
constexpr double StockHalfExtent = 1, MinimumSize = .01, MaximumSize = .5, DegreesPerHalfTurn = 180;
constexpr unsigned MinimumSegments = 8, MaximumSegments = 32, MaximumRefinements = 8;
constexpr std::size_t MaximumBudget = 1000000;
constexpr std::array<Quaternion, 3> PassRotations{{{0, 0, 0, 1}, {0, 1, 0, 1}, {-1, 0, 0, 1}}};
void require(bool condition, const char* message)
{
    if (!condition)
        throw std::invalid_argument(message);
}
void validate(const GAMeshCarvingPolicy& p)
{
    require(p.orientation == GACarvingOrientation::FixedZ || p.orientation == GACarvingOrientation::ThreeAxes,
            "Invalid carving orientation");
    require(std::isfinite(p.maximumRotationStepDegrees) && p.maximumRotationStepDegrees > 0 &&
                p.maximumRotationStepDegrees <= DegreesPerHalfTurn / 2,
            "Invalid rotation step");
    for (double value : {p.toolRadius, p.toolHeight, p.lateralPitch, p.layerPitch})
        require(std::isfinite(value) && value >= MinimumSize && value <= MaximumSize,
                "Invalid tool size or grid pitch");
    require(p.toolSegments >= MinimumSegments && p.toolSegments <= MaximumSegments, "Invalid cylinder segments");
    require(p.lateralPitch < std::sqrt(2.) * p.toolRadius * std::cos(std::numbers::pi / p.toolSegments) &&
                p.layerPitch < p.toolHeight,
            "Carving grid must overlap neighboring tools");
    require(p.maximumGridPoints > 0 && p.maximumGridPoints <= MaximumBudget && p.maximumOperations > 0 &&
                p.maximumOperations <= MaximumBudget,
            "Invalid carving budget");
    require(p.maximumSweepRefinements <= MaximumRefinements, "Invalid sweep refinement budget");
}
K::Point_3 exact(Vector3 p, std::uint32_t denominator)
{
    using ga::cgal_precision::inputNumber;
    return {inputNumber<K::FT>(p.x, denominator), inputNumber<K::FT>(p.y, denominator),
            inputNumber<K::FT>(p.z, denominator)};
}
Vector3 passCenter(Vector3 p, unsigned axis)
{
    if (axis == 1)
        return {p.z, p.y, -p.x};
    if (axis == 2)
        return {p.x, p.z, -p.y};
    return p;
}
std::shared_ptr<const GADataObject> makeMesh(const char* name, const std::vector<double>& positions,
                                             const std::vector<std::uint32_t>& indices)
{
    auto value = std::make_shared<GAMeshDataObject>(name);
    if (!value->setData({positions.data(), positions.size() / 3, indices.data(), indices.size()}))
        throw std::runtime_error("Invalid carving mesh");
    return value;
}
// Distance can decrease by at most half the segment length from its midpoint.
// Subdivide when that bound cannot establish clearance for the whole tool.
bool clearTranslation(const Tree& tree, const K::Point_3& a, const K::Point_3& b, const K::FT& radiusSquared,
                      unsigned refinements, std::stop_token cancellation)
{
    if (cancellation.stop_requested())
        return false;
    const auto mid = CGAL::midpoint(a, b);
    const K::FT distanceSquared = tree.squared_distance(mid);
    if (distanceSquared <= radiusSquared)
        return false;
    const K::FT halfLengthSquared = (b - a).squared_length() / 4;
    const K::FT gap = distanceSquared - radiusSquared - halfLengthSquared;
    if (gap > 0 && gap * gap > 4 * radiusSquared * halfLengthSquared)
        return true;
    return refinements > 0 && clearTranslation(tree, a, mid, radiusSquared, refinements - 1, cancellation) &&
           clearTranslation(tree, mid, b, radiusSquared, refinements - 1, cancellation);
}

} // namespace
GAMeshCarvingPolicy gaBunnyDetailPolicy(unsigned detail)
{
    require(detail <= 1, "Bunny detail must be 0 (coarse) or 1 (fine)");
    GAMeshCarvingPolicy policy;
    if (detail == 1)
    {
        policy.toolRadius = .055;
        policy.toolHeight = .08;
        policy.lateralPitch = .07;
        policy.layerPitch = .07;
    }
    return policy;
}
GAMeshCarvingRecipe gaMeshCarvingRecipe(const std::filesystem::path& target, GAMeshCarvingPolicy p,
                                        std::stop_token cancellation)
{
    validate(p);
    const auto started = std::chrono::steady_clock::now();
    GAMeshCarvingRecipe result;
    result.stockPrecision = p.stockPrecision;
    result.motion.sourcePrecision = p.sourcePrecision;
    result.motion.posePrecision = p.posePrecision;
    const auto translationDenominator = p.posePrecision.translationDenominator;
    const auto cancelled = [&]
    {
        if (!cancellation.stop_requested())
            return false;
        result.cancelled = true;
        result.motion.operations.clear();
        result.stock.reset();
        result.operand.reset();
        return true;
    };
    if (cancelled())
        return result;
    const int xy = static_cast<int>(std::ceil(2 * StockHalfExtent / p.lateralPitch)) + 1;
    const int zCount = static_cast<int>(std::ceil(2 * StockHalfExtent / p.layerPitch)) + 1;
    const unsigned axes = p.orientation == GACarvingOrientation::ThreeAxes ? PassRotations.size() : 1;
    require(std::size_t(xy) * xy * zCount * axes <= p.maximumGridPoints, "Carving grid exceeds point budget");
    Mesh targetMesh;
    std::ifstream input(target);
    input.imbue(std::locale::classic());
    require(CGAL::IO::read_OFF(input, targetMesh) && targetMesh.number_of_faces() != 0 && CGAL::is_closed(targetMesh) &&
                CGAL::is_triangle_mesh(targetMesh),
            "Target must be a closed triangle OFF mesh");
    if (cancelled())
        return result;
    for (auto f : targetMesh.faces())
    {
        const auto h = targetMesh.halfedge(f);
        require(!CGAL::collinear(targetMesh.point(targetMesh.source(h)), targetMesh.point(targetMesh.target(h)),
                                 targetMesh.point(targetMesh.target(targetMesh.next(h)))),
                "Degenerate target triangle");
    }
    require(!CGAL::Polygon_mesh_processing::does_self_intersect(targetMesh), "Target self-intersects");
    if (cancelled())
        return result;
    result.statistics.targetFaces = targetMesh.number_of_faces();
    Tree tree(targetMesh.faces().begin(), targetMesh.faces().end(), targetMesh);
    tree.build();
    tree.accelerate_distance_queries();
    CGAL::Side_of_triangle_mesh<Mesh, K> side(tree);
    std::vector<double> positions;
    std::vector<std::uint32_t> indices;
    std::vector<K::Point_2> toolRing;
    K::FT radiusSquared = 0;
    const auto vertex = [&](double x, double y, double z)
    {
        positions.insert(positions.end(), {x, y, z});
        const auto actual = exact({x, y, z}, p.sourcePrecision.coordinateDenominator);
        if (toolRing.size() < p.toolSegments)
            toolRing.emplace_back(actual.x(), actual.y());
        radiusSquared =
            std::max(radiusSquared, K::FT(actual.x() * actual.x() + actual.y() * actual.y() + actual.z() * actual.z()));
    };
    constexpr unsigned QuarterTurns = 4;
    const double radius = p.toolRadius;
    const std::array<std::array<double, 2>, QuarterTurns> axisPoints{{
        {radius, 0}, {0, radius}, {-radius, 0}, {0, -radius}
    }};
    for (unsigned ring = 0; ring < 2; ++ring)
    {
        const double z = (ring == 0 ? -.5 : .5) * p.toolHeight;
        for (unsigned i = 0; i < p.toolSegments; ++i)
        {
            // Only an integral quarter turn lands on an axis.
            const auto quarters = QuarterTurns * i;
            if (quarters % p.toolSegments == 0)
            {
                const auto& xy = axisPoints[quarters / p.toolSegments];
                vertex(xy[0], xy[1], z);
            }
            else
            {
                const double angle = 2 * std::numbers::pi * i / p.toolSegments;
                vertex(radius * std::cos(angle), radius * std::sin(angle), z);
            }
        }
    }
    const auto n = p.toolSegments, bottom = 2 * n, top = bottom + 1;
    vertex(0, 0, -.5 * p.toolHeight);
    vertex(0, 0, .5 * p.toolHeight);
    for (unsigned i = 0; i < n; ++i)
    {
        const auto j = (i + 1) % n;
        indices.insert(indices.end(), {bottom, j, i, top, i + n, j + n, i, j, j + n, i, j + n, i + n});
    }
    // Exact quaternion rotations preserve the enclosing radius of the submitted vertices.
    result.operand = makeMesh("Bunny centered cylinder", positions, indices);
    require(CGAL::is_convex_2(toolRing.begin(), toolRing.end()), "Input precision produced a nonconvex tool");
    GACgalGeometryAdapter validator(p.sourcePrecision);
    require(validator.importGeometry(*result.operand) != GAInvalidGeometryHandle, "Invalid tool at the selected precision");
    result.stock = makeMesh(
        "Bunny cube", {-1, -1, -1, 1, -1, -1, 1, 1, -1, -1, 1, -1, -1, -1, 1, 1, -1, 1, 1, 1, 1, -1, 1, 1},
        {0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7, 0, 1, 5, 0, 5, 4, 1, 2, 6, 1, 6, 5, 2, 3, 7, 2, 7, 6, 3, 0, 4, 3, 4, 7});
    result.statistics.protectionRadius = std::sqrt(CGAL::to_double(radiusSquared));
    result.motion.policy.mode = GASpatialPoseSequenceMode::ExplicitOperations;
    result.motion.policy.maximumSamples = p.maximumOperations;
    auto& operations = result.motion.operations;
    const auto append = [&](GASpatialPoseOperation operation)
    {
        require(operations.size() < p.maximumOperations, "Carving operations exceed budget");
        operations.push_back(operation);
    };
    bool previousAccepted = false;
    std::array<int, 3> previousGrid{};
    RigidPose lastSafe;
    for (int z = zCount - 1; z >= 0; --z)
        for (unsigned axis = 0; axis < axes; ++axis)
        {
            if (axes > 1)
                previousAccepted = false;
            bool firstInStage = true;
            for (int row = 0; row < xy; ++row)
                for (int column = 0; column < xy; ++column)
                {
                    if (cancelled())
                        return result;
                    const int layer = zCount - 1 - z;
                    const int y = layer % 2 ? xy - 1 - row : row;
                    const int x = (layer * xy + row) % 2 ? xy - 1 - column : column;
                    const auto center = passCenter({-StockHalfExtent + 2 * StockHalfExtent * x / (xy - 1),
                                                    -StockHalfExtent + 2 * StockHalfExtent * y / (xy - 1),
                                                    -StockHalfExtent + 2 * StockHalfExtent * z / (zCount - 1)},
                                                   axis);
                    const auto exactCenter = exact(center, translationDenominator);
                    ++result.statistics.testedPositions;
                    if (tree.squared_distance(exactCenter) <= radiusSquared ||
                        side(exactCenter) != CGAL::ON_UNBOUNDED_SIDE)
                    {
                        previousAccepted = false;
                        continue;
                    }
                    if (firstInStage && axes > 1 && !operations.empty() &&
                        !sameOrientation(lastSafe.rotation, PassRotations[axis]))
                    {
                        auto turn = lastSafe;
                        turn.rotation = PassRotations[axis];
                        if (p.cutDuringReorientation)
                        {
                            PoseSamplingPolicy sampling;
                            sampling.maximumRotationStepRadians =
                                p.maximumRotationStepDegrees * std::numbers::pi / DegreesPerHalfTurn;
                            sampling.maximumSegments = std::min(p.maximumOperations - operations.size(), MaximumBudget);
                            require(sampling.maximumSegments > 0, "Carving operations exceed budget");
                            const auto samples = samplePoseMotion(lastSafe, turn, sampling);
                            for (std::size_t i = 1; i < samples.size(); ++i)
                            {
                                if (cancelled())
                                    return result;
                                append({samples[i], GASpatialMotionOperation::Placement, {}});
                                ++result.statistics.rotationCuts;
                            }
                        }
                        else
                            ++result.statistics.nonCuttingTurns;
                    }
                    firstInStage = false;
                    const bool adjacent =
                        previousAccepted &&
                        std::abs(x - previousGrid[0]) + std::abs(y - previousGrid[1]) + std::abs(z - previousGrid[2]) ==
                            1;
                    GASpatialPoseOperation operation{
                        {center, PassRotations[axis]}, GASpatialMotionOperation::Placement, {}};
                    if (adjacent)
                    {
                        const auto start = exact(lastSafe.translation, translationDenominator);
                        // Certify the same independently converted scene positions that the motion backend receives.
                        if (start != exactCenter && clearTranslation(tree, start, exactCenter, radiusSquared,
                                                                     p.maximumSweepRefinements, cancellation))
                        {
                            operation = {lastSafe, GASpatialMotionOperation::ConvexTranslation, {}, true,
                                         GASpatialTranslationEndpoints{lastSafe.translation, center}};
                            ++result.statistics.translationSweeps;
                        }
                        else
                            ++result.statistics.rejectedSweeps;
                    }
                    append(operation);
                    // Turns start at the independently checked grid center.
                    lastSafe = {center, PassRotations[axis]};
                    previousGrid = {x, y, z};
                    previousAccepted = true;
                }
        }
    if (cancelled())
        return result;
    require(!operations.empty(), "No safe carving positions found");
    result.statistics.planningMilliseconds =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    return result;
}
