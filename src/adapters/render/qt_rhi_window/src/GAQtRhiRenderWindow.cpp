#include "GAQtRhiRenderWindow.h"

#include "GAQtRhiWindowAssembly.h"
#include "GARenderFrameSession.h"

#include <QPlatformSurfaceEvent>
#include <QResizeEvent>
#include <rhi/qrhi_platform.h>
#if QT_CONFIG(vulkan) && __has_include(<vulkan/vulkan.h>)
#include <QVulkanInstance>
#endif
#include <cmath>
#include <stdexcept>

class GAQtRhiRenderWindow::Impl
{
public:
#if QT_CONFIG(vulkan) && __has_include(<vulkan/vulkan.h>)
    std::unique_ptr<QVulkanInstance> vulkan;
#endif
    std::unique_ptr<GAQtRhiWindowAssembly> backend;
    std::unique_ptr<GARenderFrameSession> session;
    ga::render::MeshFrame frame;
    GARenderShading shading = GARenderShading::Unlit;
    GADirectionalLight light;
    ga::render::MeshBatchPolicy batching;
    QSize pixels;
    float sourceAspect = 0;
    float ratio = 1;
    QString error;
    std::function<void(const QString&)> errorHandler;
    std::uint64_t submissions = 0;
};
GAQtRhiRenderWindow::GAQtRhiRenderWindow(GARenderBackend backend, bool captureFrames)
    : impl_(std::make_unique<Impl>())
{
    switch (backend)
    {
    case GARenderBackend::Metal:
        setSurfaceType(QSurface::MetalSurface);
        break;
    case GARenderBackend::OpenGL:
        setSurfaceType(QSurface::OpenGLSurface);
        break;
    case GARenderBackend::Vulkan:
        setSurfaceType(QSurface::VulkanSurface);
#if QT_CONFIG(vulkan) && __has_include(<vulkan/vulkan.h>)
        impl_->vulkan = std::make_unique<QVulkanInstance>();
        impl_->vulkan->setExtensions(QRhiVulkanInitParams::preferredInstanceExtensions());
        if (impl_->vulkan->create())
            setVulkanInstance(impl_->vulkan.get());
        else
            impl_->error = QStringLiteral("Cannot initialize Vulkan instance");
#else
        impl_->error = QStringLiteral("This Qt SDK does not support Vulkan");
#endif
        break;
    default:
        throw std::invalid_argument("Unsupported render backend");
    }
    impl_->backend = std::make_unique<GAQtRhiWindowAssembly>(*this, backend, GAQtRhiRenderPolicy{}, captureFrames);
    impl_->session = std::make_unique<GARenderFrameSession>(*impl_->backend);
}
GAQtRhiRenderWindow::~GAQtRhiRenderWindow()
{
    // Destroy the swapchain before Qt destroys the native surface or Vulkan instance.
    impl_->session.reset();
    impl_->backend.reset();
    destroy();
}
void GAQtRhiRenderWindow::setFrame(ga::render::MeshFrame frame)
{
    setFrame(std::move(frame), 0);
}
void GAQtRhiRenderWindow::setFrame(ga::render::MeshFrame frame, float sourceAspectRatio)
{
    ga::render::validateMeshFrame(frame);
    if (!std::isfinite(sourceAspectRatio) || sourceAspectRatio < 0)
        throw std::invalid_argument("Invalid source viewport aspect ratio");
    impl_->frame = std::move(frame);
    impl_->sourceAspect = sourceAspectRatio;
    requestUpdate();
}
void GAQtRhiRenderWindow::setShading(GARenderShading shading, const GADirectionalLight& light)
{
    if ((shading != GARenderShading::Unlit && shading != GARenderShading::WorldNormalColor &&
         shading != GARenderShading::DirectionalLambert) ||
        !gaIsValidDirectionalLight(light))
        throw std::invalid_argument("Invalid shading or directional light");
    impl_->shading = shading;
    impl_->light = light;
    requestUpdate();
}
void GAQtRhiRenderWindow::setBatchPolicy(const ga::render::MeshBatchPolicy& policy)
{
    if (policy.enabled && (!policy.maximumPageMembers || !policy.maximumPageVertices))
        throw std::invalid_argument("Batch page budgets must be positive");
    impl_->batching = policy;
    requestUpdate();
}
GARenderBatchStatistics GAQtRhiRenderWindow::batchStatistics() const noexcept
{
    return impl_->session->batchStatistics();
}
QString GAQtRhiRenderWindow::renderingError() const
{
    return impl_->error;
}
std::uint64_t GAQtRhiRenderWindow::submittedFrames() const
{
    return impl_->submissions;
}
QImage GAQtRhiRenderWindow::lastImage() const
{
    return impl_->backend->lastImage();
}
void GAQtRhiRenderWindow::setErrorHandler(std::function<void(const QString&)> handler)
{
    impl_->errorHandler = std::move(handler);
}
void GAQtRhiRenderWindow::retry()
{
    (void)impl_->session->stop();
    impl_->error.clear();
    requestUpdate();
}
bool GAQtRhiRenderWindow::event(QEvent* event)
{
    if (event->type() == QEvent::UpdateRequest)
    {
        present();
        return true;
    }
    if (impl_->session && event->type() == QEvent::PlatformSurface &&
        static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType() ==
            QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed)
        (void)impl_->session->stop();
    if (event->type() == QEvent::DevicePixelRatioChange)
        requestUpdate();
    return QWindow::event(event);
}
void GAQtRhiRenderWindow::exposeEvent(QExposeEvent* event)
{
    QWindow::exposeEvent(event);
    if (isExposed())
        requestUpdate();
}
void GAQtRhiRenderWindow::resizeEvent(QResizeEvent* event)
{
    QWindow::resizeEvent(event);
    requestUpdate();
}
void GAQtRhiRenderWindow::present()
{
    if (!isExposed() || !impl_->error.isEmpty())
        return;
    const auto pixels = QSize(qRound(width() * devicePixelRatio()), qRound(height() * devicePixelRatio()));
    if (pixels.isEmpty())
        return;
    const float ratio = static_cast<float>(devicePixelRatio());
    GARenderResult result = GARenderResult::Success;
    if (!impl_->session->isStarted())
    {
        GANativeRenderSurface surface;
        surface.window = reinterpret_cast<void*>(winId());
        surface.width = pixels.width();
        surface.height = pixels.height();
        surface.devicePixelRatio = ratio;
        result = impl_->session->start(surface);
    }
    else if (pixels != impl_->pixels || ratio != impl_->ratio)
        result = impl_->session->resize(pixels.width(), pixels.height(), ratio);
    if (result == GARenderResult::Success)
    {
        impl_->pixels = pixels;
        impl_->ratio = ratio;
        GARenderFrameInfo camera;
        camera.width = pixels.width();
        camera.height = pixels.height();
        for (std::size_t i = 0; i < std::size(camera.projection.values); ++i)
            camera.projection.values[i] = impl_->frame.viewProjection.elements[i];
        // Reframe the x clip coordinate for the destination aspect, without touching geometry.
        if (impl_->sourceAspect > 0)
            for (std::size_t i = 0; i < std::size(camera.projection.values); i += 4)
                camera.projection.values[i] *= impl_->sourceAspect * pixels.height() / pixels.width();
        const auto& color = impl_->frame.background;
        camera.clearColor[0] = color.r;
        camera.clearColor[1] = color.g;
        camera.clearColor[2] = color.b;
        camera.clearColor[3] = color.a;
        camera.light = impl_->light;
        result = impl_->session->present(impl_->frame, camera, impl_->shading, impl_->batching);
        if (result == GARenderResult::Success)
            ++impl_->submissions;
    }
    if (result != GARenderResult::Success)
    {
        impl_->error = QStringLiteral("GA rendering failed (%1): %2")
                           .arg(static_cast<int>(result))
                           .arg(impl_->backend->errorString());
        if (impl_->errorHandler)
            impl_->errorHandler(impl_->error);
    }
}
