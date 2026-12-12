#include "GARenderFrameSession.h"

#include "GARenderMeshBridge.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <new>

namespace
{
struct BusyGuard
{
    bool& busy;
    explicit BusyGuard(bool& value)
        : busy(value)
    {
        busy = true;
    }
    ~BusyGuard()
    {
        busy = false;
    }
};
bool validSize(std::uint32_t width, std::uint32_t height, float ratio)
{
    return width && height && std::isfinite(ratio) && ratio > 0;
}
bool validCamera(const GARenderFrameInfo& camera)
{
    const auto finite = [](double value)
    {
        return std::isfinite(value);
    };
    return camera.width && camera.height && gaIsValidDirectionalLight(camera.light) &&
           std::all_of(std::begin(camera.view.values), std::end(camera.view.values), finite) &&
           std::all_of(std::begin(camera.projection.values), std::end(camera.projection.values), finite) &&
           std::all_of(std::begin(camera.clearColor), std::end(camera.clearColor), finite);
}
} // namespace
class GARenderFrameSession::Impl
{
public:
    explicit Impl(GARenderAssembly& value)
        : backend(value)
        , meshes(value)
    {
    }
    void close() noexcept
    {
        if (!owned)
            return;
        ready = false;
        // Backend resource destruction/shutdown must retire in-flight GPU use safely.
        meshes.clear();
        if (surfaceAttempted)
            backend.detachSurface();
        surfaceAttempted = false;
        backend.shutdown();
        owned = false;
    }
    GARenderAssembly& backend;
    GARenderMeshBridge meshes;
    bool owned = false, ready = false, busy = false, surfaceAttempted = false;
};
GARenderFrameSession::GARenderFrameSession(GARenderAssembly& backend)
    : impl_(std::make_unique<Impl>(backend))
{
}
GARenderFrameSession::~GARenderFrameSession()
{
    impl_->busy = true;
    impl_->close();
}
bool GARenderFrameSession::isStarted() const noexcept
{
    return impl_->ready;
}
GARenderResult GARenderFrameSession::start(const GANativeRenderSurface& surface)
{
    if (impl_->busy || impl_->owned || impl_->backend.isInitialized())
        return GARenderResult::InvalidState;
    const bool offscreen = (static_cast<std::uint64_t>(impl_->backend.capabilities()) &
                            static_cast<std::uint64_t>(GARenderCapability::Offscreen)) != 0;
    if ((!surface.window && !surface.layer && !offscreen) ||
        !validSize(surface.width, surface.height, surface.devicePixelRatio))
        return GARenderResult::InvalidArgument;
    BusyGuard guard(impl_->busy);
    impl_->owned = true;
    try
    {
        if (!impl_->backend.init())
        {
            impl_->close();
            return GARenderResult::BackendError;
        }
        impl_->surfaceAttempted = true;
        const auto result = impl_->backend.attachSurface(surface);
        if (result != GARenderResult::Success)
        {
            impl_->close();
            return result;
        }
        if (!impl_->backend.isInitialized() || !impl_->backend.hasSurface())
        {
            impl_->close();
            return GARenderResult::InvalidState;
        }
        impl_->ready = true;
        return GARenderResult::Success;
    }
    catch (const std::bad_alloc&)
    {
        impl_->close();
        return GARenderResult::OutOfMemory;
    }
    catch (...)
    {
        impl_->close();
        return GARenderResult::BackendError;
    }
}
GARenderResult GARenderFrameSession::resize(std::uint32_t width, std::uint32_t height, float ratio)
{
    if (impl_->busy || !impl_->ready)
        return GARenderResult::InvalidState;
    if (!validSize(width, height, ratio))
        return GARenderResult::InvalidArgument;
    BusyGuard guard(impl_->busy);
    try
    {
        const auto result = impl_->backend.resizeSurface(width, height, ratio);
        // A failed surface operation has no rollback guarantee in the backend contract.
        if (result != GARenderResult::Success)
            impl_->close();
        return result;
    }
    catch (...)
    {
        impl_->close();
        return GARenderResult::BackendError;
    }
}
GARenderResult GARenderFrameSession::present(const ga::render::MeshFrame& snapshot, const GARenderFrameInfo& camera,
                                             GARenderShading defaultShading,
                                             const ga::render::MeshBatchPolicy& batching)
{
    if (impl_->busy || !impl_->ready)
        return GARenderResult::InvalidState;
    if (!validCamera(camera))
        return GARenderResult::InvalidArgument;
    // Reject unsupported shading before resource uploads or opening a frame.
    if (defaultShading != GARenderShading::Unlit && defaultShading != GARenderShading::WorldNormalColor &&
        defaultShading != GARenderShading::DirectionalLambert)
        return GARenderResult::InvalidArgument;
    for (const auto& draw : snapshot.meshes)
    {
        const auto shading = draw.normalColors ? GARenderShading::WorldNormalColor : defaultShading;
        const auto capability = shading == GARenderShading::WorldNormalColor ? GARenderCapability::WorldNormalColor
                                : shading == GARenderShading::DirectionalLambert
                                    ? GARenderCapability::DirectionalLambert
                                    : GARenderCapability::None;
        if (capability != GARenderCapability::None &&
            (static_cast<std::uint64_t>(impl_->backend.capabilities()) & static_cast<std::uint64_t>(capability)) == 0)
            return GARenderResult::Unsupported;
    }
    BusyGuard guard(impl_->busy);
    const auto prepared = impl_->meshes.synchronize(snapshot, defaultShading, batching);
    if (prepared != GARenderResult::Success)
        return prepared;
    bool frameOpen = false;
    try
    {
        const auto begin = impl_->backend.beginFrame(camera);
        if (begin != GARenderResult::Success)
        {
            impl_->close();
            return begin;
        }
        frameOpen = true;
        const auto items = impl_->meshes.items();
        const auto draw = items.empty() ? GARenderResult::Success : impl_->backend.draw(items.data(), items.size());
        // End even after draw failure; the contract has no abortFrame. Image atomicity is not promised.
        frameOpen = false; // endFrame is attempted once, including when it throws.
        const auto end = impl_->backend.endFrame();
        if (draw != GARenderResult::Success || end != GARenderResult::Success)
            impl_->close();
        return draw != GARenderResult::Success ? draw : end;
    }
    catch (...)
    {
        if (frameOpen)
        {
            try
            {
                (void)impl_->backend.endFrame();
            }
            catch (...)
            {
            }
        }
        impl_->close();
        return GARenderResult::BackendError;
    }
}
GARenderResult GARenderFrameSession::waitIdle(std::uint64_t timeout)
{
    if (impl_->busy || !impl_->ready)
        return GARenderResult::InvalidState;
    BusyGuard guard(impl_->busy);
    try
    {
        const auto result = impl_->backend.waitIdle(timeout);
        // Unsupported/budget exhaustion is not silently promoted to success or a forced reset.
        if (result == GARenderResult::DeviceLost)
            impl_->close();
        return result;
    }
    catch (...)
    {
        impl_->close();
        return GARenderResult::BackendError;
    }
}
GARenderResult GARenderFrameSession::stop() noexcept
{
    if (impl_->busy)
        return GARenderResult::InvalidState;
    BusyGuard guard(impl_->busy);
    impl_->close();
    return GARenderResult::Success;
}

GARenderBatchStatistics GARenderFrameSession::batchStatistics() const noexcept
{
    return impl_->meshes.batchStatistics();
}
