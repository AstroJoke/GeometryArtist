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
inline constexpr int kVertexComponents = 6;
inline constexpr int kTriangleVertices = 3;

inline constexpr float kNormalLength = 0.05f;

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

// Version 1 shader contract, matching GLSL std140 at binding 0.
// This is our module's layout, not a Qt shading language; custom shaders must match it.
struct alignas(16) MeshShaderUniforms
{
    Matrix4f mvp;
    Matrix4f normalTransform;
    Color4f color;
    std::array<float, 4> options{}; // x: normal colors; y/z/w reserved, zero.
};
static_assert(sizeof(MeshVertex) == kVertexComponents * sizeof(float));
static_assert(offsetof(MeshShaderUniforms, normalTransform) == 64);
static_assert(offsetof(MeshShaderUniforms, color) == 128);
static_assert(offsetof(MeshShaderUniforms, options) == 144);
static_assert(sizeof(MeshShaderUniforms) == 160);

// Immutable display snapshots never own or modify the host's exact geometry.
struct MeshGeometry
{
    std::vector<MeshVertex> triangles;
    // A line-list snapshot uses one pair of vertices per independent segment.
    std::vector<MeshVertex> lines;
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

// Host-overridable bounded pages; batching is opt-in and requires explicit groups.
struct MeshBatchPolicy
{
    bool enabled = false;
    std::size_t maximumPageMembers = 32;
    std::size_t maximumPageVertices = 4096;
};
struct MeshRenderStatistics
{
    std::uint64_t frameNumber = 0;
    std::uint64_t drawCalls = 0, batchPages = 0, bufferCreates = 0, bindingCreates = 0;
    std::uint64_t vertexBytes = 0, indexBytes = 0;
    double preparationMs = 0, commandMs = 0, renderCpuMs = 0;
};

// Cumulative geometry uploads; redraws/color/camera updates do not count.
struct MeshUploadStatistics
{
    std::uint64_t geometryUpdates = 0;
    std::uint64_t vertexBytes = 0;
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
        const auto lines = mesh.geometry->lines.size();
        if (lines && (count || lines % 2 || lines > (std::numeric_limits<int>::max)() / sizeof(MeshVertex)))
            throw std::invalid_argument("Invalid line-list snapshot");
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
