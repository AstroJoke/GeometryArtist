#include "GARandomDemoRecipe.h"

#include "GAMeshDataObject.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <stdexcept>

namespace
{
using namespace ga::coordinates;
constexpr unsigned CylinderSegments = 16;
constexpr double ToolRadius = .35, ToolHalfHeight = 1.5, DegreesPerHalfTurn = 180;
void require(bool valid, const char* message)
{
    if (!valid)
        throw std::invalid_argument(message);
}
void validate(const GARandomDemoSettings& p)
{
    require(p.poses > 0 && p.poses <= GARandomDemoSettings::MaximumPoses, "Random pose budget exceeded");
    require(p.partitionDepth <= GARandomDemoSettings::MaximumPartitionDepth, "Invalid random partition depth");
    require(std::isfinite(p.translationStep) && p.translationStep >= 0 && p.translationStep <= 1 &&
                std::isfinite(p.translationLimit) && p.translationLimit > 0 && p.translationLimit <= 1 &&
                std::isfinite(p.rotationDegrees) && p.rotationDegrees >= 0 && p.rotationDegrees <= DegreesPerHalfTurn,
            "Invalid random motion settings");
}
std::shared_ptr<const GADataObject> mesh(const char* name, const std::vector<double>& points,
                                         const std::vector<std::uint32_t>& faces)
{
    auto result = std::make_shared<GAMeshDataObject>(name);
    require(result->setData({points.data(), points.size() / 3, faces.data(), faces.size()}), "Invalid random demo mesh");
    return result;
}
} // namespace
GARandomDemoRecipe gaRandomDemoRecipe(GARandomDemoSettings settings)
{
    validate(settings);
    GARandomDemoRecipe result;
    result.settings = settings;
    result.stock = mesh(
        "Random cube", {-1, -1, -1, 1, -1, -1, 1, 1, -1, -1, 1, -1, -1, -1, 1, 1, -1, 1, 1, 1, 1, -1, 1, 1},
        {0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7, 0, 1, 5, 0, 5, 4, 1, 2, 6, 1, 6, 5, 2, 3, 7, 2, 7, 6, 3, 0, 4, 3, 4, 7});
    std::vector<double> points;
    std::vector<std::uint32_t> indices;
    for (unsigned ring = 0; ring < 2; ++ring)
        for (unsigned i = 0; i < CylinderSegments; ++i)
        {
            const double angle = 2 * std::numbers::pi * i / CylinderSegments;
            points.insert(points.end(), {ToolRadius * std::cos(angle), ToolRadius * std::sin(angle),
                                         ring ? ToolHalfHeight : -ToolHalfHeight});
        }
    constexpr unsigned Bottom = 2 * CylinderSegments, Top = Bottom + 1;
    points.insert(points.end(), {0, 0, -ToolHalfHeight, 0, 0, ToolHalfHeight});
    for (unsigned i = 0; i < CylinderSegments; ++i)
    {
        const auto j = (i + 1) % CylinderSegments;
        indices.insert(indices.end(), {Bottom, j, i, Top, i + CylinderSegments, j + CylinderSegments, i, j,
                                       j + CylinderSegments, i, j + CylinderSegments, i + CylinderSegments});
    }
    result.operand = mesh("Random cylinder", points, indices);
    result.motion.policy.mode = GASpatialPoseSequenceMode::IndependentPlacements;
    result.motion.policy.maximumSamples = settings.poses;
    result.motion.waypoints.reserve(settings.poses);
    std::mt19937 random(settings.seed);
    const auto unit = [&]
    {
        return 2.0 * random() / std::mt19937::max() - 1;
    };
    RigidPose pose;
    for (std::size_t i = 0; i < settings.poses; ++i)
    {
        const auto move = [&](double& v)
        {
            v = std::clamp(v + unit() * settings.translationStep, -settings.translationLimit,
                           settings.translationLimit);
        };
        move(pose.translation.x);
        move(pose.translation.y);
        move(pose.translation.z);
        Vector3 axis{unit(), unit(), unit()};
        const double radians = unit() * settings.rotationDegrees * std::numbers::pi / DegreesPerHalfTurn;
        if (axis.x == 0 && axis.y == 0 && axis.z == 0)
            axis = {1, 0, 0};
        // Apply each increment in the local frame and store the resulting absolute pose.
        pose = compose(pose, {{}, axisAngle(axis, radians)});
        result.motion.waypoints.push_back(pose);
    }
    return result;
}
