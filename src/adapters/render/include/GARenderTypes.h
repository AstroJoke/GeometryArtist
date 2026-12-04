#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

/**
 * @brief Opaque identifier for a resource owned by one render backend.
 *
 * It is not a GADataHandle and cannot be shared between backend instances.
 */
using GARenderHandle = std::uint64_t;
inline constexpr GARenderHandle GAInvalidRenderHandle = 0;

enum class GARenderBackend : std::uint8_t
{
    OpenGL,
    Vulkan,
    Metal
};

enum class GARenderResult : std::uint8_t
{
    Success,
    InvalidArgument,
    InvalidState,
    Unsupported,
    DeviceLost,
    OutOfMemory,
    BackendError
};

enum class GARenderCapability : std::uint64_t
{
    None = 0,
    TriangleMesh = 1ULL << 0,
    Lines = 1ULL << 1,
    Points = 1ULL << 2,
    Offscreen = 1ULL << 3,
    ObjectPicking = 1ULL << 4,
    Compute = 1ULL << 5,
    RayTracing = 1ULL << 6,
    WorldNormalColor = 1ULL << 7,
    DirectionalLambert = 1ULL << 8
};

[[nodiscard]] constexpr GARenderCapability operator|(GARenderCapability lhs, GARenderCapability rhs) noexcept
{
    return static_cast<GARenderCapability>(static_cast<std::uint64_t>(lhs) | static_cast<std::uint64_t>(rhs));
}

enum class GAIndexType : std::uint8_t
{
    UInt16,
    UInt32
};

enum class GAVertexScalarType : std::uint8_t
{
    Float32,
    Float64
};

enum class GAPrimitiveType : std::uint8_t
{
    Triangles,
    Lines,
    Points
};

// Normal coloring uses normalized world-space directions: RGB = n * 0.5 + 0.5.
enum class GARenderShading : std::uint8_t
{
    Unlit,
    WorldNormalColor,
    DirectionalLambert
};

/**
 * @brief Non-owning platform handles required to present rendered images.
 *
 * An Offscreen-capable backend may accept all-null native handles with a pixel size.
 * Other backends still require a native window/layer; actual support is reported by attachSurface().
 *
 * Which fields are required depends on the backend and operating system. The UI
 * owns all native objects and must keep them alive while the surface is attached.
 *
 */
struct GANativeRenderSurface
{
    void* window = nullptr;
    void* display = nullptr;
    void* layer = nullptr;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    float devicePixelRatio = 1.0F;
};

// Column-major storage with column-vector multiplication.
struct GARenderMatrix4
{
    double values[16] = {1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0};
};

/**
 * @brief Non-owning CPU-side mesh buffers uploaded by a render backend.
 *
 * Positions are the first three Float32/Float64 components at each vertexStride.
 * Optional normals use three components of the same scalar type at normalOffset within each stride.
 * They are object-space directions; backends normalize before interpolation and use inverse-transpose
 * model transformation for normal-based shading. UV attributes are not defined. indexCount == 0 denotes a
 * non-indexed list; triangles use triples and lines use pairs of vertices/indices.
 *
 * The backend must copy or finish consuming the memory before createMesh() or
 * updateMesh() returns; it must not retain these pointers.
 *
 */
struct GAMeshBufferView
{
    const void* vertices = nullptr;
    std::size_t vertexCount = 0;
    std::size_t vertexStride = 0;
    GAVertexScalarType vertexScalarType = GAVertexScalarType::Float32;
    const void* indices = nullptr;
    std::size_t indexCount = 0;
    GAIndexType indexType = GAIndexType::UInt32;
    GAPrimitiveType primitiveType = GAPrimitiveType::Triangles;
    bool hasNormals = false;
    std::size_t normalOffset = 0;
};

/// One draw submission referencing a backend-owned mesh resource.
struct GARenderItem
{
    GARenderHandle mesh = GAInvalidRenderHandle;
    GARenderMatrix4 model;
    float color[4] = {0.8F, 0.8F, 0.8F, 1.0F};
    std::uint64_t objectId = 0;
    bool visible = true;
    // Normal-based shading requires normal data and an invertible affine model; alpha uses color[3].
    GARenderShading shading = GARenderShading::Unlit;
};

// One white world-space light, direction points toward its source. Strengths are [0,1].
// RGB = clamp(baseRGB * (ambient + diffuse * max(dot(n,L),0)),0,1); alpha is unchanged.
struct GADirectionalLight
{
    float direction[3] = {0, 0, 1};
    float ambient = 1;
    float diffuse = 0;
};

[[nodiscard]] inline bool gaIsValidDirectionalLight(const GADirectionalLight& light) noexcept
{
    bool nonzero = false;
    for (float component : light.direction)
    {
        if (!std::isfinite(component))
            return false;
        nonzero = nonzero || component != 0;
    }
    return std::isfinite(light.ambient) && light.ambient >= 0 && light.ambient <= 1 && std::isfinite(light.diffuse) &&
           light.diffuse >= 0 && light.diffuse <= 1 && (light.diffuse == 0 || nonzero);
}

/// Camera and target information shared by every item in one frame.
struct GARenderFrameInfo
{
    GARenderMatrix4 view;
    GARenderMatrix4 projection;
    float clearColor[4] = {0.08F, 0.08F, 0.1F, 1.0F};
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    GADirectionalLight light;
};

enum class GARenderEventType : std::uint8_t
{
    Initialized,
    SurfaceAttached,
    FrameCompleted,
    Warning,
    Error,
    DeviceLost
};

struct GARenderEvent
{
    GARenderEventType type = GARenderEventType::Warning;
    GARenderResult result = GARenderResult::Success;
    const char* message = nullptr;
};

/// C-compatible, non-owning observer callback.
using GARenderObserver = void (*)(const GARenderEvent& event, void* userData) noexcept;
