#include "GARenderBackendBase.h"

#include <utility>
#include <vector>

GARenderBackendBase::GARenderBackendBase(GARenderBackend backend, const char* name, std::uint32_t version,
                                         GARenderCapability capabilities)
    : backend_(backend)
    , name_(name != nullptr ? name : "Unnamed renderer")
    , version_(version)
    , capabilities_(capabilities)
{
}

GARenderBackendBase::~GARenderBackendBase() = default;

bool GARenderBackendBase::init()
{
    if (initialized_)
    {
        return true;
    }
    if (!probeBackend())
    {
        notify(GARenderEventType::Error, GARenderResult::Unsupported,
               "The render backend is not available on this system");
        return false;
    }
    const GARenderResult result = initializeBackend();
    if (result != GARenderResult::Success)
    {
        notify(GARenderEventType::Error, result, "The render backend could not be initialized");
        return false;
    }
    initialized_ = true;
    notify(GARenderEventType::Initialized, GARenderResult::Success, "Renderer initialized");
    return true;
}

void GARenderBackendBase::shutdown() noexcept
{
    if (!initialized_)
    {
        return;
    }
    if (frameActive_)
    {
        (void)endFrameBackend();
        frameActive_ = false;
    }
    std::vector<GARenderHandle> handles;
    handles.reserve(meshes_.size());
    for (const auto& [handle, valid] : meshes_)
    {
        if (valid)
        {
            handles.push_back(handle);
        }
    }
    for (const GARenderHandle handle : handles)
    {
        destroyMeshBackend(handle);
    }
    meshes_.clear();
    if (surfaceAttached_)
    {
        detachSurfaceBackend();
        surfaceAttached_ = false;
    }
    shutdownBackend();
    initialized_ = false;
}

bool GARenderBackendBase::isInitialized() const noexcept
{
    return initialized_;
}

const char* GARenderBackendBase::rendererName() const noexcept
{
    return name_.c_str();
}

std::uint32_t GARenderBackendBase::rendererVersion() const noexcept
{
    return version_;
}

GARenderBackend GARenderBackendBase::backend() const noexcept
{
    return backend_;
}

GARenderCapability GARenderBackendBase::capabilities() const noexcept
{
    return capabilities_;
}

bool GARenderBackendBase::isBackendAvailable() const noexcept
{
    return probeBackend();
}

bool GARenderBackendBase::setProperty(const char* name, const char* value)
{
    if (name == nullptr || *name == '\0' || value == nullptr)
    {
        return false;
    }
    properties_.insert_or_assign(name, value);
    return true;
}

const char* GARenderBackendBase::property(const char* name) const noexcept
{
    if (name == nullptr)
    {
        return nullptr;
    }
    const auto found = properties_.find(name);
    return found == properties_.end() ? nullptr : found->second.c_str();
}

GARenderResult GARenderBackendBase::attachSurface(const GANativeRenderSurface& surface)
{
    if (!initialized_)
    {
        return GARenderResult::InvalidState;
    }
    if (surface.window == nullptr && surface.layer == nullptr &&
        (static_cast<std::uint64_t>(capabilities_) & static_cast<std::uint64_t>(GARenderCapability::Offscreen)) == 0)
    {
        return GARenderResult::InvalidArgument;
    }
    if (surfaceAttached_)
    {
        detachSurface();
    }
    const GARenderResult result = attachSurfaceBackend(surface);
    if (result == GARenderResult::Success)
    {
        surfaceAttached_ = true;
        notify(GARenderEventType::SurfaceAttached, result, "Surface attached");
    }
    return result;
}

void GARenderBackendBase::detachSurface() noexcept
{
    if (!surfaceAttached_)
    {
        return;
    }
    if (frameActive_)
    {
        (void)endFrameBackend();
        frameActive_ = false;
    }
    detachSurfaceBackend();
    surfaceAttached_ = false;
}

bool GARenderBackendBase::hasSurface() const noexcept
{
    return surfaceAttached_;
}

GARenderResult GARenderBackendBase::resizeSurface(std::uint32_t width, std::uint32_t height, float devicePixelRatio)
{
    if (!initialized_ || !surfaceAttached_)
    {
        return GARenderResult::InvalidState;
    }
    if (width == 0 || height == 0 || devicePixelRatio <= 0.0F)
    {
        return GARenderResult::InvalidArgument;
    }
    return resizeSurfaceBackend(width, height, devicePixelRatio);
}

GARenderHandle GARenderBackendBase::createMesh(const GAMeshBufferView& mesh)
{
    if (!initialized_ || mesh.vertices == nullptr || mesh.vertexCount == 0 || mesh.vertexStride == 0 ||
        (mesh.indexCount != 0 && mesh.indices == nullptr))
    {
        return GAInvalidRenderHandle;
    }
    const GARenderHandle handle = createMeshBackend(mesh);
    if (handle != GAInvalidRenderHandle)
    {
        meshes_.insert_or_assign(handle, true);
    }
    return handle;
}

GARenderResult GARenderBackendBase::updateMesh(GARenderHandle mesh, const GAMeshBufferView& data)
{
    if (!isMeshValid(mesh))
    {
        return GARenderResult::InvalidArgument;
    }
    if (data.vertices == nullptr || data.vertexCount == 0 || data.vertexStride == 0 ||
        (data.indexCount != 0 && data.indices == nullptr))
    {
        return GARenderResult::InvalidArgument;
    }
    return updateMeshBackend(mesh, data);
}

void GARenderBackendBase::destroyMesh(GARenderHandle mesh) noexcept
{
    const auto found = meshes_.find(mesh);
    if (found == meshes_.end())
    {
        return;
    }
    destroyMeshBackend(mesh);
    meshes_.erase(found);
}

bool GARenderBackendBase::isMeshValid(GARenderHandle mesh) const noexcept
{
    return initialized_ && mesh != GAInvalidRenderHandle && meshes_.contains(mesh);
}

void GARenderBackendBase::releaseUnusedResources()
{
    if (initialized_)
    {
        releaseUnusedResourcesBackend();
    }
}

GARenderResult GARenderBackendBase::beginFrame(const GARenderFrameInfo& frame)
{
    if (!initialized_ || !surfaceAttached_ || frameActive_)
    {
        return GARenderResult::InvalidState;
    }
    if (frame.width == 0 || frame.height == 0 || !gaIsValidDirectionalLight(frame.light))
    {
        return GARenderResult::InvalidArgument;
    }
    const GARenderResult result = beginFrameBackend(frame);
    frameActive_ = result == GARenderResult::Success;
    return result;
}

GARenderResult GARenderBackendBase::draw(const GARenderItem* items, std::size_t count)
{
    if (!frameActive_)
    {
        return GARenderResult::InvalidState;
    }
    if (count != 0 && items == nullptr)
    {
        return GARenderResult::InvalidArgument;
    }
    for (std::size_t index = 0; index < count; ++index)
    {
        if (items[index].visible)
        {
            if (items[index].shading != GARenderShading::Unlit &&
                items[index].shading != GARenderShading::WorldNormalColor &&
                items[index].shading != GARenderShading::DirectionalLambert)
                return GARenderResult::InvalidArgument;
            if (items[index].shading == GARenderShading::WorldNormalColor &&
                (static_cast<std::uint64_t>(capabilities_) &
                 static_cast<std::uint64_t>(GARenderCapability::WorldNormalColor)) == 0)
                return GARenderResult::Unsupported;
            if (items[index].shading == GARenderShading::DirectionalLambert &&
                (static_cast<std::uint64_t>(capabilities_) &
                 static_cast<std::uint64_t>(GARenderCapability::DirectionalLambert)) == 0)
                return GARenderResult::Unsupported;
        }
        if (items[index].visible && !isMeshValid(items[index].mesh))
        {
            return GARenderResult::InvalidArgument;
        }
    }
    return drawBackend(items, count);
}

GARenderResult GARenderBackendBase::endFrame()
{
    if (!frameActive_)
    {
        return GARenderResult::InvalidState;
    }
    const GARenderResult result = endFrameBackend();
    frameActive_ = false;
    notify(result == GARenderResult::Success ? GARenderEventType::FrameCompleted : GARenderEventType::Error, result,
           result == GARenderResult::Success ? "Frame completed" : "Frame failed");
    return result;
}

GARenderResult GARenderBackendBase::waitIdle(std::uint64_t timeoutMilliseconds)
{
    return initialized_ ? waitIdleBackend(timeoutMilliseconds) : GARenderResult::InvalidState;
}

void GARenderBackendBase::setObserver(GARenderObserver observer, void* userData) noexcept
{
    observer_ = observer;
    observerUserData_ = userData;
}

void GARenderBackendBase::clearObserver() noexcept
{
    observer_ = nullptr;
    observerUserData_ = nullptr;
}

void GARenderBackendBase::notify(GARenderEventType type, GARenderResult result, const char* message) const noexcept
{
    if (observer_ != nullptr)
    {
        observer_(GARenderEvent{type, result, message}, observerUserData_);
    }
}
