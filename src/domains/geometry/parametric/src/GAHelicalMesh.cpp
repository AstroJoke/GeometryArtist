#include <GAHelicalMesh.h>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>
#include <stdexcept>

namespace ga::parametric
{
namespace
{
constexpr std::size_t kMinimumProfileVertices = 3;
constexpr std::size_t kMinimumSegmentsPerTurn = 8;
constexpr double kTau = 2 * std::numbers::pi;
constexpr double kHalf = 0.5;
long double cross(ProfilePoint a, ProfilePoint b, ProfilePoint c)
{
    const long double x1 = static_cast<long double>(b.radial) - a.radial;
    const long double y1 = static_cast<long double>(b.axial) - a.axial;
    const long double x2 = static_cast<long double>(c.radial) - a.radial;
    const long double y2 = static_cast<long double>(c.axial) - a.axial;
    const auto result = x1 * y2 - y1 * x2;
    if (!std::isfinite(result))
        throw std::invalid_argument("profile arithmetic overflow");
    return result;
}
bool onSegment(ProfilePoint a, ProfilePoint b, ProfilePoint p)
{
    return cross(a, b, p) == 0 && p.radial >= std::min(a.radial, b.radial) &&
           p.radial <= std::max(a.radial, b.radial) && p.axial >= std::min(a.axial, b.axial) &&
           p.axial <= std::max(a.axial, b.axial);
}
bool intersects(ProfilePoint a, ProfilePoint b, ProfilePoint c, ProfilePoint d)
{
    const auto abC = cross(a, b, c), abD = cross(a, b, d), cdA = cross(c, d, a), cdB = cross(c, d, b);
    if (onSegment(a, b, c) || onSegment(a, b, d) || onSegment(c, d, a) || onSegment(c, d, b))
        return true;
    return ((abC > 0 && abD < 0) || (abC < 0 && abD > 0)) && ((cdA > 0 && cdB < 0) || (cdA < 0 && cdB > 0));
}
std::vector<ProfilePoint> prepare(std::span<const ProfilePoint> input, std::size_t limit)
{
    if (input.size() > limit)
        throw std::invalid_argument("profile vertex budget exceeded");
    std::vector<ProfilePoint> p(input.begin(), input.end());
    for (const auto v : p)
        if (!std::isfinite(v.radial) || !std::isfinite(v.axial))
            throw std::invalid_argument("profile coordinates must be finite");
    if (p.size() > 1 && p.front() == p.back())
        p.pop_back();
    if (p.size() < kMinimumProfileVertices)
        throw std::invalid_argument("profile needs at least three vertices");
    for (std::size_t i = 0; i < p.size(); ++i)
        for (std::size_t j = i + 1; j < p.size(); ++j)
            if (p[i] == p[j])
                throw std::invalid_argument("duplicate profile vertex");
    // Remove only redundant straight-edge vertices; a backtracking edge is invalid.
    bool changed = true;
    while (changed && p.size() >= kMinimumProfileVertices)
    {
        changed = false;
        for (std::size_t i = 0; i < p.size(); ++i)
        {
            const auto a = p[(i + p.size() - 1) % p.size()], b = p[i], c = p[(i + 1) % p.size()];
            if (cross(a, b, c) != 0)
                continue;
            if (!onSegment(a, c, b))
                throw std::invalid_argument("profile backtracks along an edge");
            p.erase(p.begin() + static_cast<std::ptrdiff_t>(i));
            changed = true;
            break;
        }
    }
    if (p.size() < kMinimumProfileVertices)
        throw std::invalid_argument("degenerate profile");
    for (std::size_t i = 0; i < p.size(); ++i)
        for (std::size_t j = i + 1; j < p.size(); ++j)
        {
            if ((i + 1) % p.size() == j || (j + 1) % p.size() == i)
                continue;
            if (intersects(p[i], p[(i + 1) % p.size()], p[j], p[(j + 1) % p.size()]))
                throw std::invalid_argument("profile must be simple (no crossings or holes)");
        }
    long double area = 0;
    for (std::size_t i = 1; i + 1 < p.size(); ++i)
        area += cross(p[0], p[i], p[i + 1]);
    if (!std::isfinite(area) || area == 0)
        throw std::invalid_argument("profile has zero or invalid area");
    if (area < 0)
        std::reverse(p.begin(), p.end());
    return p;
}
std::vector<Triangle> triangulate(const std::vector<ProfilePoint>& p)
{
    std::vector<std::size_t> polygon(p.size());
    std::iota(polygon.begin(), polygon.end(), 0);
    std::vector<Triangle> triangles;
    while (polygon.size() > kTriangleCorners)
    {
        bool clipped = false;
        for (std::size_t i = 0; i < polygon.size(); ++i)
        {
            const auto a = polygon[(i + polygon.size() - 1) % polygon.size()];
            const auto b = polygon[i], c = polygon[(i + 1) % polygon.size()];
            if (cross(p[a], p[b], p[c]) <= 0)
                continue;
            bool occupied = false;
            for (const auto v : polygon)
            {
                if (v == a || v == b || v == c)
                    continue;
                if (cross(p[a], p[b], p[v]) >= 0 && cross(p[b], p[c], p[v]) >= 0 && cross(p[c], p[a], p[v]) >= 0)
                {
                    occupied = true;
                    break;
                }
            }
            if (occupied)
                continue;
            triangles.push_back({a, b, c});
            polygon.erase(polygon.begin() + static_cast<std::ptrdiff_t>(i));
            clipped = true;
            break;
        }
        if (!clipped)
            throw std::invalid_argument("profile cannot be triangulated reliably");
    }
    if (cross(p[polygon[0]], p[polygon[1]], p[polygon[2]]) <= 0)
        throw std::invalid_argument("degenerate profile cap");
    triangles.push_back({polygon[0], polygon[1], polygon[2]});
    return triangles;
}
} // namespace

HelicalMesh generateHelicalMesh(std::span<const ProfilePoint> input, const HelicalParameters& config)
{
    if (!std::isfinite(config.radius) || config.radius <= 0 || !std::isfinite(config.lead) || config.lead <= 0 ||
        !std::isfinite(config.turns) || config.turns <= 0 || !std::isfinite(config.startAngleRadians) ||
        !std::isfinite(config.maxRailChordError) || config.maxRailChordError < 0 ||
        config.segmentsPerTurn < kMinimumSegmentsPerTurn)
        throw std::invalid_argument("invalid radius, lead, turns, angle, or sampling policy");
    if (config.hand != HelixHand::Right && config.hand != HelixHand::Left)
        throw std::invalid_argument("invalid helix handedness");
    const auto profile = prepare(input, config.maxProfileVertices);
    double maxRadius = 0, minAxial = profile.front().axial, maxAxial = minAxial;
    for (const auto p : profile)
    {
        const auto radius = config.radius + p.radial;
        if (!std::isfinite(radius) || radius <= 0)
            throw std::invalid_argument("profile touches or crosses the rotation axis");
        maxRadius = std::max(maxRadius, radius);
        minAxial = std::min(minAxial, p.axial);
        maxAxial = std::max(maxAxial, p.axial);
    }
    // Conservative first-version contract: no overlap between adjacent turns.
    if (!(maxAxial - minAxial < config.lead))
        throw std::invalid_argument("profile axial width must be smaller than lead");
    double angleStep = kTau / static_cast<double>(config.segmentsPerTurn);
    if (config.maxRailChordError > 0)
    {
        // 1-cos(a/2)=2*sin(a/4)^2 avoids cancellation for small errors.
        const double ratio = kHalf * (config.maxRailChordError / maxRadius);
        const double chordStep = 4 * std::asin(std::sqrt(std::min(1.0, ratio)));
        angleStep = std::min(angleStep, chordStep);
    }
    const double required = std::ceil(config.turns * (kTau / angleStep));
    const auto maxRings = config.maxVertices / profile.size();
    if (maxRings < 2 || !std::isfinite(required) || required < 1 || required >= static_cast<double>(maxRings))
        throw std::length_error("helical mesh exceeds the vertex budget");
    const auto segments = static_cast<std::size_t>(required);
    const auto caps = triangulate(profile);
    HelicalMesh mesh;
    mesh.profileVertexCount = profile.size();
    mesh.segmentCount = segments;
    const auto vertexCount = (segments + 1) * profile.size();
    if (vertexCount > mesh.vertices.max_size() || vertexCount > mesh.triangles.max_size() / 2)
        throw std::length_error("mesh allocation exceeds container limits");
    mesh.vertices.reserve(vertexCount);
    mesh.triangles.reserve(2 * segments * profile.size() + 2 * caps.size());
    const double actualStep = kTau * config.turns / static_cast<double>(segments);
    const double sine = std::sin(actualStep / 4);
    mesh.railChordErrorBound = 2 * maxRadius * sine * sine;
    const double hand = config.hand == HelixHand::Right ? 1 : -1;
    const double start = std::remainder(config.startAngleRadians, kTau);
    for (std::size_t ring = 0; ring <= segments; ++ring)
    {
        const double t = config.turns * (static_cast<double>(ring) / static_cast<double>(segments));
        const double angle = std::remainder(start + hand * kTau * t, kTau);
        const double cosine = std::cos(angle), sineAngle = std::sin(angle);
        for (const auto p : profile)
        {
            const double radius = config.radius + p.radial;
            const MeshPoint point{radius * cosine, p.axial + config.lead * t, -radius * sineAngle};
            for (double value : point)
                if (!std::isfinite(value))
                    throw std::overflow_error("helical coordinate overflow");
            mesh.vertices.push_back(point);
        }
    }
    auto add = [&](Triangle face)
    {
        if (config.hand == HelixHand::Left)
            std::swap(face[1], face[2]);
        mesh.triangles.push_back(face);
    };
    const auto count = profile.size();
    for (std::size_t ring = 0; ring < segments; ++ring)
        for (std::size_t j = 0; j < count; ++j)
        {
            const auto next = (j + 1) % count;
            const auto a = ring * count + j, b = ring * count + next;
            const auto c = (ring + 1) * count + next, d = (ring + 1) * count + j;
            add({a, c, b});
            add({a, d, c});
        }
    const auto end = segments * count;
    for (const auto cap : caps)
    {
        add(cap);
        add({end + cap[0], end + cap[2], end + cap[1]});
    }
    return mesh;
}
} // namespace ga::parametric
