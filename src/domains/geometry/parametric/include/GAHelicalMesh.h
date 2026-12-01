#pragma once
#include <array>
#include <cstddef>
#include <span>
#include <vector>

namespace ga::parametric
{
inline constexpr std::size_t kTriangleCorners = 3;
inline constexpr std::size_t kDefaultSegmentsPerTurn = 64;
inline constexpr std::size_t kDefaultMaxVertices = 1'000'000;
inline constexpr std::size_t kDefaultMaxProfileVertices = 1024;
inline constexpr double kDefaultRailChordError = 0.01;
struct ProfilePoint
{
    double radial = 0; // Offset from the reference radius
    double axial = 0;
    friend bool operator==(ProfilePoint, ProfilePoint) = default;
};
enum class HelixHand
{
    Right,
    Left
};
struct HelicalParameters
{
    double radius = 1;
    double lead = 1; // Axial advance per revolution, NOT feed speed
    double turns = 1;
    double startAngleRadians = 0;
    HelixHand hand = HelixHand::Right;
    std::size_t segmentsPerTurn = kDefaultSegmentsPerTurn;
    double maxRailChordError = kDefaultRailChordError; // 0 disables automatic refinement
    std::size_t maxVertices = kDefaultMaxVertices;
    std::size_t maxProfileVertices = kDefaultMaxProfileVertices;
};
using MeshPoint = std::array<double, kTriangleCorners>;
using Triangle = std::array<std::size_t, kTriangleCorners>;
struct HelicalMesh
{
    std::vector<MeshPoint> vertices;
    std::vector<Triangle> triangles;
    std::size_t profileVertexCount = 0;
    std::size_t segmentCount = 0;
    double railChordErrorBound = 0;
};

// Y-axis frame: theta=start+hand*2*pi*t; x=r*cos(theta), y=v+lead*t, z=-r*sin(theta).
// Closed manifold topology is generated directly; a host adapter validates geometric validity.
HelicalMesh generateHelicalMesh(std::span<const ProfilePoint> profile, const HelicalParameters& parameters);
} // namespace ga::parametric
