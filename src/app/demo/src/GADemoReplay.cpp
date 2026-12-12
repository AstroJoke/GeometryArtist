#include "GADemoReplay.h"
#include "GADemoReplayInput.h"

#include "GAMeshDataObject.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <type_traits>

namespace
{
using namespace ga::coordinates;
using ga::demo::checkReplayCancelled;
constexpr std::size_t MaximumVertices = 4096, MaximumIndices = 65536, MaximumFields = 128, MaximumString = 4096;
constexpr std::size_t Dimensions = 3, TriangleSize = 3, MaximumSamples = 1'000'000;
constexpr unsigned BaseVersion = 1, CutFlagVersion = 2, EndpointFlagVersion = 3;
constexpr unsigned PrecisionVersion = 4, InheritedPrecisionVersion = 5;
void require(bool ok, const char* message)
{
    if (!ok)
        throw std::invalid_argument(message);
}
template <class T> T integer(std::istream& in)
{
    std::string token;
    require(bool(in >> std::setw(64) >> token) && token.size() < 64, "Missing replay integer");
    T result{};
    const auto parsed = std::from_chars(token.data(), token.data() + token.size(), result);
    require(parsed.ec == std::errc{} && parsed.ptr == token.data() + token.size(), "Invalid replay integer");
    return result;
}
void expect(std::istream& in, const char* expected)
{
    std::string token;
    require(bool(in >> std::setw(64) >> token) && token == expected, "Invalid demo replay structure");
}
// A missing mesh override inherits the backend policy. Numeric zero preserves the input coordinates.
std::optional<GAGeometryInputPrecision> readMeshPrecision(std::istream& in, unsigned version)
{
    if (version >= InheritedPrecisionVersion && (in >> std::ws).peek() == 'i')
    {
        expect(in, "inherit");
        return std::nullopt;
    }
    return GAGeometryInputPrecision{integer<std::uint32_t>(in)};
}
void writeMeshPrecision(std::ostream& out, const std::optional<GAGeometryInputPrecision>& precision)
{
    if (precision)
        out << precision->coordinateDenominator;
    else
        out << "inherit";
}
unsigned replayVersion(const GACuttingDemoRecipe& recipe)
{
    if (recipe.stockPrecision && recipe.motion.sourcePrecision)
        return PrecisionVersion;
    if (recipe.stockPrecision || recipe.motion.sourcePrecision || recipe.motion.posePrecision != PoseInputPrecision{})
        return InheritedPrecisionVersion;
    if (std::any_of(recipe.motion.operations.begin(), recipe.motion.operations.end(),
                    [](const auto& op) { return op.translationEndpoints.has_value(); }))
        return EndpointFlagVersion;
    if (std::any_of(recipe.motion.operations.begin(), recipe.motion.operations.end(),
                    [](const auto& op) { return !op.cut; }))
        return CutFlagVersion;
    return BaseVersion;
}
double number(std::istream& in)
{
    double value = 0;
    require(bool(in >> value) && std::isfinite(value), "Invalid replay number");
    const auto next = in.peek();
    require(next == std::char_traits<char>::eof() || std::isspace(static_cast<char>(next), std::locale::classic()),
            "Invalid replay number delimiter");
    return value;
}
std::string quoted(std::istream& in)
{
    in >> std::ws;
    require(in.get() == '"', "Expected quoted replay string");
    std::string result;
    char c;
    while (in.get(c))
    {
        if (c == '"')
            return result;
        if (c == '\\')
            require(bool(in.get(c)), "Truncated replay string escape");
        require(result.size() < MaximumString, "Replay string too long");
        result.push_back(c);
    }
    throw std::invalid_argument("Unterminated replay string");
}
void validVector(Vector3 v)
{
    require(std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z), "Nonfinite replay vector");
}
void validPose(const RigidPose& p)
{
    validVector(p.translation);
    (void)normalized(p.rotation);
}
void writePose(std::ostream& out, const RigidPose& p)
{
    validPose(p);
    out << p.translation.x << ' ' << p.translation.y << ' ' << p.translation.z << ' ' << p.rotation.x << ' '
        << p.rotation.y << ' ' << p.rotation.z << ' ' << p.rotation.w;
}
RigidPose readPose(std::istream& in)
{
    RigidPose p{{number(in), number(in), number(in)}, {number(in), number(in), number(in), number(in)}};
    validPose(p);
    return p; // Preserve the stored quaternion coefficients.
}
void writeMesh(std::ostream& out, const std::shared_ptr<const GADataObject>& data)
{
    const auto* mesh = dynamic_cast<const GAMeshDataObject*>(data.get());
    require(mesh && !mesh->empty(), "Replay requires neutral meshes");
    const auto v = mesh->view();
    require(v.vertexCount <= MaximumVertices && v.indexCount > 0 && v.indexCount <= MaximumIndices &&
                v.indexCount % TriangleSize == 0,
            "Replay mesh budget exceeded");
    out << v.vertexCount << ' ' << v.indexCount << '\n';
    for (std::size_t i = 0; i < v.vertexCount * Dimensions; ++i)
    {
        require(std::isfinite(v.positions[i]), "Nonfinite replay vertex");
        out << v.positions[i] << (i % Dimensions == Dimensions - 1 ? '\n' : ' ');
    }
    for (std::size_t i = 0; i < v.indexCount; ++i)
    {
        require(v.indices[i] < v.vertexCount, "Invalid replay index");
        out << v.indices[i] << (i % TriangleSize == TriangleSize - 1 ? '\n' : ' ');
    }
}
std::shared_ptr<const GADataObject> readMesh(std::istream& in, std::stop_token token)
{
    const auto vertices = integer<std::size_t>(in), indices = integer<std::size_t>(in);
    require(vertices > 0 && vertices <= MaximumVertices && indices > 0 && indices <= MaximumIndices &&
                indices % TriangleSize == 0,
            "Invalid replay mesh size");
    std::vector<double> points(vertices * Dimensions);
    std::vector<std::uint32_t> faces(indices);
    for (auto& p : points)
    {
        checkReplayCancelled(token);
        p = number(in);
    }
    for (auto& f : faces)
    {
        checkReplayCancelled(token);
        f = integer<std::uint32_t>(in);
        require(f < vertices, "Invalid replay index");
    }
    auto mesh = std::make_shared<GAMeshDataObject>("Demo replay mesh");
    require(mesh->setData({points.data(), vertices, faces.data(), indices}), "Invalid replay mesh");
    return mesh;
}
void validMotion(const GASpatialPreviewMotion& motion)
{
    const PoseSamplingPolicy defaults;
    const auto& sampling = motion.policy.sampling;
    require(sampling.maximumTranslationStep == defaults.maximumTranslationStep &&
                sampling.maximumRotationStepRadians == defaults.maximumRotationStepRadians &&
                sampling.maximumSegments == defaults.maximumSegments,
            "Replay does not encode sampling policies");
    const auto& parent = motion.parentToScene;
    require(motion.sourceFrame == kWorldFrame && parent.from == kWorldFrame && parent.to == kWorldFrame &&
                parent.revision == 0 && parent.unit == LengthUnit::Unspecified && parent.steps.empty(),
            "Demo replay requires default world coordinates");
    const bool independent = motion.policy.mode == GASpatialPoseSequenceMode::IndependentPlacements;
    require(independent || motion.policy.mode == GASpatialPoseSequenceMode::ExplicitOperations,
            "Unsupported replay mode");
    require(independent ? motion.operations.empty() : motion.waypoints.empty(), "Ambiguous replay operations");
    const auto count = independent ? motion.waypoints.size() : motion.operations.size();
    require(count > 0 && count <= GAMaximumDemoReplayOperations && count <= motion.policy.maximumSamples &&
                motion.policy.maximumSamples <= MaximumSamples,
            "Replay operation budget exceeded");
}
void validOperation(const GASpatialPoseOperation& op)
{
    require(op.cut || op.operation == GASpatialMotionOperation::Placement, "Non-cut operations must be placements");
    validPose(op.pose);
    validVector(op.translation);
    require(op.operation == GASpatialMotionOperation::Placement ||
                op.operation == GASpatialMotionOperation::ConvexTranslation,
            "Invalid replay operation");
    if (op.operation == GASpatialMotionOperation::Placement)
        require(op.translation.x == 0 && op.translation.y == 0 && op.translation.z == 0, "Placement has displacement");
    if (op.translationEndpoints)
    {
        require(op.operation == GASpatialMotionOperation::ConvexTranslation && op.translation.x == 0 &&
                    op.translation.y == 0 && op.translation.z == 0,
                "Invalid endpoint operation");
        validVector(op.translationEndpoints->from);
        validVector(op.translationEndpoints->to);
    }
}
} // namespace
std::string gaDemoReplay(const GACuttingDemoRecipe& recipe)
{
    validMotion(recipe.motion);
    require(recipe.partitionDepth <= GACuttingDemoController::MaximumPartitionDepth, "Invalid replay partition depth");
    require(!recipe.metadata.scenario.empty() && recipe.metadata.scenario.size() <= MaximumString &&
                recipe.metadata.parameters.size() <= MaximumFields,
            "Invalid replay metadata");
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<double>::max_digits10);
    const auto version = replayVersion(recipe);
    out << "GA_CUTTING_DEMO " << version << '\n' << recipe.partitionDepth << '\n';
    if (version >= PrecisionVersion)
    {
        out << "PRECISION ";
        writeMeshPrecision(out, recipe.stockPrecision);
        out << ' ';
        writeMeshPrecision(out, recipe.motion.sourcePrecision);
        out << ' ' << recipe.motion.posePrecision.translationDenominator << ' '
            << recipe.motion.posePrecision.quaternionDenominator << '\n';
    }
    out << "METADATA " << std::quoted(recipe.metadata.scenario) << ' ' << recipe.metadata.parameters.size() << '\n';
    for (const auto& [key, value] : recipe.metadata.parameters)
    {
        require(!key.empty() && key.size() <= MaximumString, "Invalid metadata key");
        out << std::quoted(key) << ' ';
        std::visit(
            [&](const auto& v)
            {
                using T = std::decay_t<decltype(v)>;
                if constexpr (std::is_same_v<T, std::string>)
                {
                    require(v.size() <= MaximumString, "Metadata string too long");
                    out << "s " << std::quoted(v);
                }
                else if constexpr (std::is_same_v<T, bool>)
                    out << "b " << (v ? 1 : 0);
                else if constexpr (std::is_same_v<T, double>)
                {
                    require(std::isfinite(v), "Nonfinite metadata");
                    out << "d " << v;
                }
                else
                    out << "u " << v;
            },
            value);
        out << '\n';
    }
    out << "STOCK\n";
    writeMesh(out, recipe.stock);
    out << "TOOL\n";
    writeMesh(out, recipe.operand);
    const auto& m = recipe.motion;
    const bool independent = m.policy.mode == GASpatialPoseSequenceMode::IndependentPlacements;
    out << (independent ? "PLACEMENTS " : "OPERATIONS ") << (independent ? m.waypoints.size() : m.operations.size())
        << ' ' << m.policy.maximumSamples << '\n';
    if (independent)
        for (const auto& p : m.waypoints)
        {
            writePose(out, p);
            out << '\n';
        }
    else
        for (const auto& op : m.operations)
        {
            validOperation(op);
            out << (op.operation == GASpatialMotionOperation::Placement ? "P " : "T ");
            writePose(out, op.pose);
            // Store the submitted scene displacement independently of adjacent poses.
            out << ' ' << op.translation.x << ' ' << op.translation.y << ' ' << op.translation.z;
            if (version >= CutFlagVersion)
                out << ' ' << (op.cut ? 1 : 0);
            if (version >= EndpointFlagVersion)
            {
                out << ' ' << (op.translationEndpoints ? 1 : 0);
                if (op.translationEndpoints)
                    for (const auto& endpoint : {op.translationEndpoints->from, op.translationEndpoints->to})
                        out << ' ' << endpoint.x << ' ' << endpoint.y << ' ' << endpoint.z;
            }
            out << '\n';
        }
    out << "END\n";
    auto result = out.str();
    require(result.size() <= GAMaximumDemoReplayBytes, "Demo replay exceeds byte budget");
    return result;
}
GACuttingDemoRecipe gaReadDemoReplay(std::string_view text, std::stop_token token)
{
    checkReplayCancelled(token);
    require(!text.empty() && text.size() <= GAMaximumDemoReplayBytes, "Demo replay exceeds byte budget");
    std::istringstream in{std::string(text)};
    in.imbue(std::locale::classic());
    expect(in, "GA_CUTTING_DEMO");
    const auto version = integer<unsigned>(in);
    require(version >= BaseVersion && version <= InheritedPrecisionVersion, "Unsupported demo replay version");
    GACuttingDemoRecipe recipe;
    recipe.partitionDepth = integer<unsigned>(in);
    require(recipe.partitionDepth <= GACuttingDemoController::MaximumPartitionDepth, "Invalid replay partition depth");
    if (version >= PrecisionVersion)
    {
        expect(in, "PRECISION");
        recipe.stockPrecision = readMeshPrecision(in, version);
        recipe.motion.sourcePrecision = readMeshPrecision(in, version);
        recipe.motion.posePrecision.translationDenominator = integer<std::uint32_t>(in);
        recipe.motion.posePrecision.quaternionDenominator = integer<std::uint32_t>(in);
    }
    expect(in, "METADATA");
    recipe.metadata.scenario = quoted(in);
    require(!recipe.metadata.scenario.empty(), "Missing replay scenario");
    const auto fields = integer<std::size_t>(in);
    require(fields <= MaximumFields, "Too many metadata fields");
    for (std::size_t i = 0; i < fields; ++i)
    {
        checkReplayCancelled(token);
        auto key = quoted(in);
        require(!key.empty(), "Empty metadata key");
        std::string tag;
        require(bool(in >> std::setw(2) >> tag), "Missing metadata type");
        GADemoReportValue value;
        if (tag == "s")
            value = quoted(in);
        else if (tag == "u")
            value = integer<std::uint64_t>(in);
        else if (tag == "d")
            value = number(in);
        else if (tag == "b")
        {
            auto b = integer<unsigned>(in);
            require(b <= 1, "Invalid replay bool");
            value = bool(b);
        }
        else
            throw std::invalid_argument("Unsupported metadata type");
        require(recipe.metadata.parameters.emplace(std::move(key), std::move(value)).second, "Duplicate metadata key");
    }
    expect(in, "STOCK");
    recipe.stock = readMesh(in, token);
    expect(in, "TOOL");
    recipe.operand = readMesh(in, token);
    std::string mode;
    require(bool(in >> std::setw(16) >> mode) && (mode == "PLACEMENTS" || mode == "OPERATIONS"), "Invalid replay mode");
    const auto count = integer<std::size_t>(in);
    auto& m = recipe.motion;
    m.policy.maximumSamples = integer<std::size_t>(in);
    require(count > 0 && count <= GAMaximumDemoReplayOperations && count <= m.policy.maximumSamples &&
                m.policy.maximumSamples <= MaximumSamples,
            "Invalid replay operation count");
    if (mode == "PLACEMENTS")
    {
        m.policy.mode = GASpatialPoseSequenceMode::IndependentPlacements;
        m.waypoints.reserve(count);
        for (std::size_t i = 0; i < count; ++i)
        {
            checkReplayCancelled(token);
            m.waypoints.push_back(readPose(in));
        }
    }
    else
    {
        m.policy.mode = GASpatialPoseSequenceMode::ExplicitOperations;
        m.operations.reserve(count);
        for (std::size_t i = 0; i < count; ++i)
        {
            checkReplayCancelled(token);
            std::string tag;
            require(bool(in >> std::setw(2) >> tag) && (tag == "P" || tag == "T"), "Invalid operation tag");
            GASpatialPoseOperation op;
            op.operation =
                tag == "P" ? GASpatialMotionOperation::Placement : GASpatialMotionOperation::ConvexTranslation;
            op.pose = readPose(in);
            op.translation = {number(in), number(in), number(in)};
            if (version >= CutFlagVersion)
            {
                const auto cut = integer<unsigned>(in);
                require(cut <= 1, "Invalid replay cut flag");
                op.cut = cut != 0;
            }
            if (version >= EndpointFlagVersion)
            {
                const auto hasEndpoints = integer<unsigned>(in);
                require(hasEndpoints <= 1, "Invalid replay endpoint flag");
                if (hasEndpoints)
                    op.translationEndpoints = GASpatialTranslationEndpoints{{number(in), number(in), number(in)},
                                                                            {number(in), number(in), number(in)}};
            }
            validOperation(op);
            m.operations.push_back(op);
        }
    }
    expect(in, "END");
    in >> std::ws;
    require(in.eof(), "Trailing replay data");
    return recipe;
}
