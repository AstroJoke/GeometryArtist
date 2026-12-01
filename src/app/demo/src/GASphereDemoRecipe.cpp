#include "GASphereDemoRecipe.h"

#include "GAMeshDataObject.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace
{
using namespace ga::coordinates;
constexpr double SphereRadius = 0.65, ToolRadius = 2.0, ToolHeight = 3.0;
constexpr unsigned CylinderSegments = 16;
constexpr std::array<Vector3, 6> AxisNormals{{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}};
std::shared_ptr<const GADataObject> mesh(const char* name, const std::vector<double>& positions,
                                         const std::vector<std::uint32_t>& indices)
{
    auto result = std::make_shared<GAMeshDataObject>(name);
    if (!result->setData({positions.data(), positions.size() / 3, indices.data(), indices.size()}))
        throw std::runtime_error("Invalid sphere demo mesh");
    return result;
}
std::shared_ptr<const GADataObject> stock()
{
    return mesh(
        "Sphere demo cube", {-1, -1, -1, 1, -1, -1, 1, 1, -1, -1, 1, -1, -1, -1, 1, 1, -1, 1, 1, 1, 1, -1, 1, 1},
        {0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7, 0, 1, 5, 0, 5, 4, 1, 2, 6, 1, 6, 5, 2, 3, 7, 2, 7, 6, 3, 0, 4, 3, 4, 7});
}
std::shared_ptr<const GADataObject> operand()
{
    std::vector<double> positions;
    std::vector<std::uint32_t> indices;
    for (unsigned ring = 0; ring < 2; ++ring)
        for (unsigned i = 0; i < CylinderSegments; ++i)
        {
            const double a = 2 * std::numbers::pi * i / CylinderSegments;
            positions.insert(positions.end(), {ToolRadius * std::cos(a), ToolRadius * std::sin(a), ring * ToolHeight});
        }
    constexpr unsigned Bottom = 2 * CylinderSegments, Top = Bottom + 1;
    positions.insert(positions.end(), {0, 0, 0, 0, 0, ToolHeight});
    for (unsigned i = 0; i < CylinderSegments; ++i)
    {
        const unsigned j = (i + 1) % CylinderSegments;
        indices.insert(indices.end(), {Bottom, j, i, Top, i + CylinderSegments, j + CylinderSegments, i, j,
                                       j + CylinderSegments, i, j + CylinderSegments, i + CylinderSegments});
    }
    // Origin at the base, +Z toward removal. The inradius exceeds the cube's bounding-sphere radius.
    return mesh("Sphere demo flat cylinder", positions, indices);
}
} // namespace
std::size_t gaSphereLevelCuts(unsigned level)
{
    if (level < 1 || level > GASphereDemoSettings::LevelCount)
        throw std::invalid_argument("Sphere level must be 1 to 10");
    return std::size_t(GASphereDemoSettings::FirstLevelCuts) << (level - 1);
}
GASphereDemoRecipe gaSphereDemoRecipe(GASphereDemoSettings settings)
{
    using namespace ga::coordinates;
    const auto count = gaSphereLevelCuts(settings.level);
    if (settings.partitionDepth > GASphereDemoSettings::MaximumPartitionDepth)
        throw std::invalid_argument("Unsupported sphere demo partition depth");
    GASphereDemoRecipe result;
    result.partitionDepth = settings.partitionDepth;
    result.metadata = {"sphere",
                       {{"level", std::uint64_t(settings.level)},
                        {"partition_depth", std::uint64_t(settings.partitionDepth)},
                        {"cutting_planes", std::uint64_t(count)},
                        {"sphere_radius", SphereRadius},
                        {"tool_radius", ToolRadius},
                        {"tool_height", ToolHeight},
                        {"tool_segments", std::uint64_t(CylinderSegments)}}};
    result.stock = stock();
    result.operand = operand();
    result.motion.policy.mode = GASpatialPoseSequenceMode::IndependentPlacements;
    result.motion.policy.maximumSamples = count;
    result.motion.waypoints.reserve(count);
    const auto distributed = count - AxisNormals.size();
    const double goldenAngle = std::numbers::pi * (3 - std::sqrt(5.0));
    for (std::size_t i = 0; i < count; ++i)
    {
        Vector3 n;
        if (i < AxisNormals.size())
            n = AxisNormals[i];
        else
        {
            const auto j = i - AxisNormals.size();
            n.z = 1 - 2 * (double(j) + 0.5) / double(distributed);
            const double radial = std::sqrt(std::max(0.0, 1 - n.z * n.z));
            n.x = radial * std::cos(goldenAngle * j);
            n.y = radial * std::sin(goldenAngle * j);
        }
        const auto q = n.z == -1 ? Quaternion{1, 0, 0, 0} : normalized(Quaternion{-n.y, n.x, 0, 1 + n.z});
        result.motion.waypoints.push_back({{SphereRadius * n.x, SphereRadius * n.y, SphereRadius * n.z}, q});
    }
    return result;
}
