#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <set>
#include <stdexcept>
#include <vector>

namespace ga::render
{
inline constexpr int kTriangleVertices = 3;

// Column-major storage, multiplying column vectors; viewProjection uses
// OpenGL's [-1,1] depth convention. Backend clip correction stays out of host code.
struct Matrix4f
{
    std::array<float, 16> elements{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    bool operator==(const Matrix4f&) const = default;
};

// Floating RGBA, normally [0,1]; no implicit color-space conversion.
struct Color4f
{
    float r = 1, g = 1, b = 1, a = 1;
    bool operator==(const Color4f&) const = default;
};

struct MeshVertex
{
    float position[3];
    float normal[3];
};

// Immutable display snapshots never own or modify the host's exact geometry.
struct MeshGeometry
{
    std::vector<MeshVertex> triangles;
};

struct MeshDraw
{
    std::uint64_t id = 0; // Stable, nonzero, unique within a frame.
    std::shared_ptr<const MeshGeometry> geometry;
    Matrix4f model;
    Color4f color;
    bool wireframe = false;
    bool showNormals = false;
    bool normalColors = false;
    std::uint64_t batchGroup = 0;
};

struct MeshFrame
{
    std::vector<MeshDraw> meshes;
    Matrix4f viewProjection;
    Color4f background{119.0f / 255.0f, 136.0f / 255.0f, 153.0f / 255.0f, 1};
};

inline void validateMeshFrame(const MeshFrame& frame)
{
    std::set<std::uint64_t> ids;
    // At most five vertex streams: triangles + edge endpoints + normal endpoints.
    constexpr auto kMaxVertexCount = (std::numeric_limits<int>::max)() / (5 * sizeof(MeshVertex));
    for (const auto& mesh : frame.meshes)
    {
        if (!mesh.id || !ids.insert(mesh.id).second || !mesh.geometry)
            throw std::invalid_argument("Mesh frame requires unique nonzero IDs and geometry snapshots");
        const auto count = mesh.geometry->triangles.size();
        if (count % kTriangleVertices || count > kMaxVertexCount)
            throw std::invalid_argument("Mesh snapshot is not a supported triangle list");
    }
}

// Minimal host frame submission interface. Implementations define thread/presentation
// rules; this C++ interface does not promise a stable cross-DLL C ABI.
class MeshFrameConsumer
{
public:
    virtual ~MeshFrameConsumer() = default;
    virtual void setFrame(MeshFrame frame) = 0;
};
} // namespace ga::render
