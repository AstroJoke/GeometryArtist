#include "GARandomDemoRecipe.h"

#include "GAMeshDataObject.h"
#include "GADemoReplayInput.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <numbers>
#include <random>
#include <sstream>
#include <stdexcept>

namespace
{
using namespace ga::coordinates;
constexpr unsigned CylinderSegments = 16;
constexpr double ToolRadius = .35, ToolHalfHeight = 1.5, DegreesPerHalfTurn = 180;
constexpr std::size_t MaximumVertices = 4096, MaximumIndices = 65536;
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
void validPose(const RigidPose& p)
{
    require(std::isfinite(p.translation.x) && std::isfinite(p.translation.y) && std::isfinite(p.translation.z),
            "Nonfinite pose");
    (void)normalized(p.rotation);
}
void writeMesh(std::ostream& out, const std::shared_ptr<const GADataObject>& data)
{
    const auto* value = dynamic_cast<const GAMeshDataObject*>(data.get());
    require(value && !value->empty(), "Replay requires mesh values");
    const auto v = value->view();
    require(v.vertexCount <= MaximumVertices && v.indexCount > 0 && v.indexCount <= MaximumIndices &&
                v.indexCount % 3 == 0,
            "Replay mesh budget exceeded");
    for (std::size_t i = 0; i < v.vertexCount * 3; ++i)
        require(std::isfinite(v.positions[i]), "Nonfinite replay vertex");
    out << v.vertexCount << ' ' << v.indexCount << '\n';
    for (std::size_t i = 0; i < v.vertexCount * 3; ++i)
        out << v.positions[i] << (i % 3 == 2 ? '\n' : ' ');
    for (std::size_t i = 0; i < v.indexCount; ++i)
        out << v.indices[i] << (i % 3 == 2 ? '\n' : ' ');
}
template <class T> T unsignedValue(std::istream& in)
{
    std::string token;
    require(bool(in >> std::setw(64) >> token) && token.size() < 64, "Missing replay integer");
    T result{};
    const auto parsed = std::from_chars(token.data(), token.data() + token.size(), result);
    require(parsed.ec == std::errc{} && parsed.ptr == token.data() + token.size(), "Invalid replay integer");
    return result;
}
std::shared_ptr<const GADataObject> readMesh(std::istream& in, std::stop_token token)
{
    const auto vertices = unsignedValue<std::size_t>(in), indices = unsignedValue<std::size_t>(in);
    require(vertices > 0 && vertices <= MaximumVertices && indices > 0 && indices <= MaximumIndices && indices % 3 == 0,
            "Invalid replay mesh size");
    std::vector<double> points(vertices * 3);
    std::vector<std::uint32_t> faces(indices);
    for (auto& v : points)
    {
        ga::demo::checkReplayCancelled(token);
        require(bool(in >> v) && std::isfinite(v), "Invalid replay vertex");
    }
    for (auto& v : faces)
    {
        ga::demo::checkReplayCancelled(token);
        v = unsignedValue<std::uint32_t>(in);
        require(v < vertices, "Invalid replay index");
    }
    return mesh("Random replay mesh", points, faces);
}
void expect(std::istream& in, const char* word)
{
    std::string value;
    require(bool(in >> std::setw(64) >> value) && value == word, "Invalid replay structure");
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

std::string gaRandomDemoReplay(const GARandomDemoRecipe& recipe)
{
    validate(recipe.settings);
    const auto& motion = recipe.motion;
    require(motion.policy.mode == GASpatialPoseSequenceMode::IndependentPlacements && motion.operations.empty() &&
                motion.parentToScene.steps.empty() && motion.parentToScene.from == ga::coordinates::kWorldFrame &&
                motion.parentToScene.to == ga::coordinates::kWorldFrame && motion.sourceFrame == ga::coordinates::kWorldFrame &&
                motion.policy.maximumSamples == recipe.settings.poses &&
                motion.waypoints.size() == recipe.settings.poses,
            "Unsupported random replay recipe");
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<double>::max_digits10);
    const auto& p = recipe.settings;
    out << "GA_RANDOM_DEMO 1\n"
        << p.seed << ' ' << p.poses << ' ' << p.partitionDepth << ' ' << p.translationStep << ' ' << p.translationLimit
        << ' ' << p.rotationDegrees << '\n';
    out << "STOCK\n";
    writeMesh(out, recipe.stock);
    out << "TOOL\n";
    writeMesh(out, recipe.operand);
    out << "POSES\n";
    for (const auto& pose : motion.waypoints)
    {
        validPose(pose);
        const auto t = pose.translation;
        const auto q = pose.rotation;
        out << t.x << ' ' << t.y << ' ' << t.z << ' ' << q.x << ' ' << q.y << ' ' << q.z << ' ' << q.w << '\n';
    }
    out << "END\n";
    auto text = out.str();
    require(text.size() <= GAMaximumRandomReplayBytes, "Replay too large");
    return text;
}
GARandomDemoRecipe gaReadRandomDemoReplay(std::string_view text, std::stop_token token)
{
    ga::demo::checkReplayCancelled(token);
    require(text.size() <= GAMaximumRandomReplayBytes, "Replay too large");
    std::istringstream in{std::string(text)};
    in.imbue(std::locale::classic());
    expect(in, "GA_RANDOM_DEMO");
    require(unsignedValue<unsigned>(in) == 1, "Unsupported random replay version");
    GARandomDemoRecipe result;
    auto& p = result.settings;
    p.seed = unsignedValue<std::uint32_t>(in);
    p.poses = unsignedValue<std::size_t>(in);
    p.partitionDepth = unsignedValue<unsigned>(in);
    require(bool(in >> p.translationStep >> p.translationLimit >> p.rotationDegrees), "Invalid replay settings");
    validate(p);
    expect(in, "STOCK");
    result.stock = readMesh(in, token);
    expect(in, "TOOL");
    result.operand = readMesh(in, token);
    expect(in, "POSES");
    result.motion.policy.mode = GASpatialPoseSequenceMode::IndependentPlacements;
    result.motion.policy.maximumSamples = p.poses;
    result.motion.waypoints.reserve(p.poses);
    for (std::size_t i = 0; i < p.poses; ++i)
    {
        ga::demo::checkReplayCancelled(token);
        ga::coordinates::RigidPose pose;
        auto& t = pose.translation;
        auto& q = pose.rotation;
        require(bool(in >> t.x >> t.y >> t.z >> q.x >> q.y >> q.z >> q.w), "Invalid replay pose");
        validPose(pose);
        result.motion.waypoints.push_back(pose);
    }
    expect(in, "END");
    in >> std::ws;
    require(in.eof(), "Unexpected replay trailing data");
    return result;
}

GARandomDemoRecipe gaReadRandomDemoReplayFile(const std::filesystem::path& path, std::stop_token token)
{
    return gaReadRandomDemoReplay(ga::demo::readReplayText(path, GAMaximumRandomReplayBytes, token), token);
}
