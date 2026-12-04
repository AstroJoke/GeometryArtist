#include "GAQtRhiAssembly.h"

#include <QFile>
#include <QGuiApplication>
#include <QMatrix4x4>
#include <QOffscreenSurface>
#include <QThread>
#include <QWindow>
#include <rhi/qrhi.h>
#include <rhi/qrhi_platform.h>
#if QT_CONFIG(vulkan) && __has_include(<vulkan/vulkan.h>)
#include <QVulkanInstance>
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <vector>

static void initializeShaders()
{
    static const bool initialized = []
    {
        Q_INIT_RESOURCE(ga_contract_shaders);
        return true;
    }();
    (void)initialized;
}

namespace
{
constexpr std::size_t kPositionComponents = 3;
constexpr std::size_t kMatrixComponents = 16;
constexpr std::size_t kVertexComponents = kPositionComponents * 2;
constexpr int kVertexBytes = kVertexComponents * sizeof(float);
struct alignas(16) Uniforms
{
    float mvp[kMatrixComponents];
    float normalTransform[kMatrixComponents];
    float color[4];
    float options[4];
    float lightDirectionAmbient[4];
    float lightParameters[4];
};
constexpr int kUniformBytes = sizeof(Uniforms);
static_assert(kUniformBytes == 192);
static_assert(offsetof(Uniforms, normalTransform) == 64);
static_assert(offsetof(Uniforms, color) == 128);
static_assert(offsetof(Uniforms, options) == 144);
static_assert(offsetof(Uniforms, lightDirectionAmbient) == 160);
static_assert(offsetof(Uniforms, lightParameters) == 176);

void require(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}
bool guiThread()
{
    return qobject_cast<QGuiApplication*>(QCoreApplication::instance()) &&
           QThread::currentThread() == QCoreApplication::instance()->thread();
}
bool finiteFloat(double value)
{
    return std::isfinite(value) && std::abs(value) <= std::numeric_limits<float>::max();
}
QMatrix4x4 matrix(const GARenderMatrix4& source)
{
    QMatrix4x4 result;
    for (std::size_t i = 0; i < kMatrixComponents; ++i)
    {
        require(finiteFloat(source.values[i]), "Matrix cannot be represented by Float32");
        result.data()[i] = static_cast<float>(source.values[i]);
    }
    return result;
}
QShader shader(const char* path)
{
    QFile file(QString::fromUtf8(path));
    require(file.open(QIODevice::ReadOnly), "Cannot open compiled shader");
    auto result = QShader::fromSerialized(file.readAll());
    require(result.isValid(), "Invalid compiled shader");
    return result;
}
} // namespace

class GAQtRhiAssembly::Impl
{
public:
    explicit Impl(GARenderBackend selected, GAQtRhiRenderPolicy limits, QWindow* surface = nullptr, bool capture = true)
        : backend(selected)
        , policy(limits)
        , window(surface)
        , captureFrames(capture)
    {
    }
    GARenderBackend backend;
    GAQtRhiRenderPolicy policy;
    QWindow* window = nullptr; // Borrowed; must outlive the backend.
    bool captureFrames = false;
    QString error;
    QImage image;
    std::unique_ptr<QOffscreenSurface> fallback;
#if QT_CONFIG(vulkan) && __has_include(<vulkan/vulkan.h>)
    std::unique_ptr<QVulkanInstance> vulkan;
#endif
    std::unique_ptr<QRhi> device;
    std::unique_ptr<QRhiShaderResourceBindings> layout;
    struct Target
    {
        std::unique_ptr<QRhiTexture> color;
        std::unique_ptr<QRhiRenderBuffer> depth;
        std::unique_ptr<QRhiRenderPassDescriptor> pass;
        std::unique_ptr<QRhiTextureRenderTarget> target;
        std::unique_ptr<QRhiSwapChain> swapchain;
        std::unique_ptr<QRhiGraphicsPipeline> triangles, lines;
    };
    std::unique_ptr<Target> target;
    struct Mesh
    {
        GAPrimitiveType primitive;
        bool hasNormals = false;
        std::vector<float> vertices;
        std::unique_ptr<QRhiBuffer> buffer;
        bool dirty = true;
    };
    std::unordered_map<GARenderHandle, std::shared_ptr<Mesh>> meshes;
    GARenderHandle nextHandle = 1;
    struct Draw
    {
        std::shared_ptr<Mesh> mesh;
        Uniforms uniforms;
    };
    struct Binding
    {
        std::unique_ptr<QRhiBuffer> uniform;
        std::unique_ptr<QRhiShaderResourceBindings> bindings;
    };
    struct Submission
    {
        std::vector<Binding> bindings;
        std::vector<Draw> draws;
    };
    std::vector<std::unique_ptr<Submission>> flights;
    std::vector<Draw> draws;
    QSize pixelSize() const
    {
        return target->swapchain ? target->swapchain->currentPixelSize() : target->color->pixelSize();
    }
    void drain() noexcept
    {
        if (device)
            (void)device->finish();
        flights.clear();
    }

    GARenderFrameInfo frame;
    QMatrix4x4 viewProjection;
    bool active = false;

    GARenderResult fail(const std::exception& exception)
    {
        error = QString::fromUtf8(exception.what());
        return dynamic_cast<const std::bad_alloc*>(&exception) ? GARenderResult::OutOfMemory
                                                               : GARenderResult::BackendError;
    }
    std::unique_ptr<QRhi> makeDevice()
    {
        switch (backend)
        {
#if QT_CONFIG(metal)
        case GARenderBackend::Metal:
        {
            QRhiMetalInitParams params;
            return std::unique_ptr<QRhi>(QRhi::create(QRhi::Metal, &params));
        }
#endif
#if QT_CONFIG(opengl)
        case GARenderBackend::OpenGL:
        {
            fallback.reset(QRhiGles2InitParams::newFallbackSurface());
            QRhiGles2InitParams params;
            params.fallbackSurface = fallback.get();
            params.window = window;
            return std::unique_ptr<QRhi>(QRhi::create(QRhi::OpenGLES2, &params));
        }
#endif
#if QT_CONFIG(vulkan) && __has_include(<vulkan/vulkan.h>)
        case GARenderBackend::Vulkan:
        {
            QRhiVulkanInitParams params;
            if (window)
            {
                params.inst = window->vulkanInstance();
                if (!params.inst || !params.inst->isValid())
                    return {};
            }
            else
            {
                vulkan = std::make_unique<QVulkanInstance>();
                vulkan->setExtensions(QRhiVulkanInitParams::preferredInstanceExtensions());
                if (!vulkan->create())
                    return {};
                params.inst = vulkan.get();
            }
            return std::unique_ptr<QRhi>(QRhi::create(QRhi::Vulkan, &params));
        }
#endif
        default:
            return {};
        }
    }
    GARenderResult resize(std::uint32_t width, std::uint32_t height, float ratio)
    {
        if (active)
            return GARenderResult::InvalidState;
        const auto limit =
            std::min<std::uint32_t>(policy.maximumDimension, device->resourceLimit(QRhi::TextureSizeMax));
        if (!width || !height || width > limit || height > limit || !std::isfinite(ratio) || ratio <= 0)
            return GARenderResult::InvalidArgument;
        try
        {
            auto fresh = std::make_unique<Target>();
            const QSize size(static_cast<int>(width), static_cast<int>(height));
            if (window)
            {
                if (!window->isExposed() || QSize(qRound(window->width() * window->devicePixelRatio()),
                                                  qRound(window->height() * window->devicePixelRatio())) != size)
                    return GARenderResult::InvalidArgument;
                if (target)
                {
                    drain();
                    require(target->swapchain->createOrResize(), "Cannot resize swapchain");
                    image = {};
                    return pixelSize() == size ? GARenderResult::Success : GARenderResult::InvalidArgument;
                }
                fresh->depth.reset(device->newRenderBuffer(QRhiRenderBuffer::DepthStencil, {}, 1,
                                                           QRhiRenderBuffer::UsedWithSwapChainOnly));
                fresh->swapchain.reset(device->newSwapChain());
                fresh->swapchain->setWindow(window);
                fresh->swapchain->setDepthStencil(fresh->depth.get());
                if (captureFrames)
                    fresh->swapchain->setFlags(QRhiSwapChain::UsedAsTransferSource);
                fresh->pass.reset(fresh->swapchain->newCompatibleRenderPassDescriptor());
                fresh->swapchain->setRenderPassDescriptor(fresh->pass.get());
                require(fresh->swapchain->createOrResize(), "Cannot create swapchain");
                require(fresh->swapchain->currentPixelSize() == size, "Swapchain pixel size mismatch");
            }
            else
            {
                fresh->color.reset(device->newTexture(QRhiTexture::RGBA8, size, 1,
                                                      QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
                require(fresh->color->create(), "Cannot allocate offscreen color texture");
                fresh->depth.reset(device->newRenderBuffer(QRhiRenderBuffer::DepthStencil, size));
                require(fresh->depth->create(), "Cannot allocate offscreen depth buffer");
                QRhiTextureRenderTargetDescription description(QRhiColorAttachment(fresh->color.get()));
                description.setDepthStencilBuffer(fresh->depth.get());
                fresh->target.reset(device->newTextureRenderTarget(description));
                fresh->pass.reset(fresh->target->newCompatibleRenderPassDescriptor());
                fresh->target->setRenderPassDescriptor(fresh->pass.get());
                require(fresh->target->create(), "Cannot allocate offscreen render target");
            }
            const auto vertex = shader(":/ga/contracts/ga_contract.vert.qsb");
            const auto fragment = shader(":/ga/contracts/ga_contract.frag.qsb");
            auto pipeline = [&](QRhiGraphicsPipeline::Topology topology)
            {
                std::unique_ptr<QRhiGraphicsPipeline> result(device->newGraphicsPipeline());
                result->setTopology(topology);
                result->setShaderStages({{QRhiShaderStage::Vertex, vertex}, {QRhiShaderStage::Fragment, fragment}});
                QRhiVertexInputLayout input;
                input.setBindings({{kVertexBytes}});
                input.setAttributes({{0, 0, QRhiVertexInputAttribute::Float3, 0},
                                     {0, 1, QRhiVertexInputAttribute::Float3, kPositionComponents * sizeof(float)}});
                result->setVertexInputLayout(input);
                result->setShaderResourceBindings(layout.get());
                result->setRenderPassDescriptor(fresh->pass.get());
                result->setDepthTest(true);
                result->setDepthWrite(topology == QRhiGraphicsPipeline::Triangles);
                result->setDepthOp(QRhiGraphicsPipeline::LessOrEqual);
                result->setCullMode(QRhiGraphicsPipeline::None);
                require(result->create(), "Cannot create offscreen graphics pipeline");
                return result;
            };
            fresh->triangles = pipeline(QRhiGraphicsPipeline::Triangles);
            fresh->lines = pipeline(QRhiGraphicsPipeline::Lines);
            target = std::move(fresh);
            image = {};
            return GARenderResult::Success;
        }
        catch (const std::exception& exception)
        {
            return fail(exception);
        }
    }
    std::shared_ptr<Mesh> copyMesh(const GAMeshBufferView& view)
    {
        const auto count = view.indexCount ? view.indexCount : view.vertexCount;
        const auto group = view.primitiveType == GAPrimitiveType::Triangles ? 3u : 2u;
        if ((view.primitiveType != GAPrimitiveType::Triangles && view.primitiveType != GAPrimitiveType::Lines) ||
            !count || count > policy.maximumVertices || view.vertexCount > policy.maximumVertices || count % group ||
            (view.vertexScalarType != GAVertexScalarType::Float32 &&
             view.vertexScalarType != GAVertexScalarType::Float64) ||
            (view.indexCount && view.indexType != GAIndexType::UInt16 && view.indexType != GAIndexType::UInt32))
            return {};
        const auto scalarBytes = view.vertexScalarType == GAVertexScalarType::Float32 ? sizeof(float) : sizeof(double);
        if (view.vertexStride < kPositionComponents * scalarBytes ||
            view.vertexCount > std::numeric_limits<std::size_t>::max() / view.vertexStride ||
            count > static_cast<std::size_t>(std::numeric_limits<int>::max() / kVertexBytes))
            return {};
        auto mesh = std::make_shared<Mesh>();
        if (view.hasNormals && (view.normalOffset > view.vertexStride ||
                                view.vertexStride - view.normalOffset < kPositionComponents * scalarBytes))
            return {};
        mesh->primitive = view.primitiveType;
        mesh->hasNormals = view.hasNormals;
        mesh->vertices.reserve(count * kVertexComponents);
        for (std::size_t n = 0; n < count; ++n)
        {
            std::size_t index = n;
            if (view.indexCount)
            {
                if (view.indexType == GAIndexType::UInt16)
                {
                    std::uint16_t value;
                    std::memcpy(&value, static_cast<const char*>(view.indices) + n * sizeof(value), sizeof(value));
                    index = value;
                }
                else
                {
                    std::uint32_t value;
                    std::memcpy(&value, static_cast<const char*>(view.indices) + n * sizeof(value), sizeof(value));
                    index = value;
                }
            }
            if (index >= view.vertexCount)
                return {};
            for (std::size_t component = 0; component < kPositionComponents; ++component)
            {
                const auto* address =
                    static_cast<const char*>(view.vertices) + index * view.vertexStride + component * scalarBytes;
                double value;
                if (view.vertexScalarType == GAVertexScalarType::Float32)
                {
                    float scalar;
                    std::memcpy(&scalar, address, sizeof(scalar));
                    value = scalar;
                }
                else
                    std::memcpy(&value, address, sizeof(value));
                if (!finiteFloat(value))
                    return {};
                mesh->vertices.push_back(static_cast<float>(value));
            }
            // Normals are directions; normalize in double before the Float32 GPU copy.
            double normal[kPositionComponents]{};
            if (view.hasNormals)
            {
                for (std::size_t component = 0; component < kPositionComponents; ++component)
                {
                    const auto* address = static_cast<const char*>(view.vertices) + index * view.vertexStride +
                                          view.normalOffset + component * scalarBytes;
                    if (view.vertexScalarType == GAVertexScalarType::Float32)
                    {
                        float value;
                        std::memcpy(&value, address, sizeof(value));
                        normal[component] = value;
                    }
                    else
                        std::memcpy(&normal[component], address, sizeof(double));
                    if (!std::isfinite(normal[component]))
                        return {};
                }
                const double scale = std::max({std::abs(normal[0]), std::abs(normal[1]), std::abs(normal[2])});
                if (scale > 0)
                {
                    for (auto& value : normal)
                        value /= scale;
                    const double length = std::hypot(normal[0], normal[1], normal[2]);
                    for (auto& value : normal)
                        value /= length;
                }
            }
            for (double value : normal)
                mesh->vertices.push_back(static_cast<float>(value));
        }
        mesh->buffer.reset(
            device->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, static_cast<int>(count * kVertexBytes)));
        require(mesh->buffer->create(), "Cannot allocate vertex buffer");
        return mesh;
    }
    GARenderResult render()
    {
        // Retain each submission until QRhi reuses its completed frame slot.
        auto submission = std::make_unique<Submission>();
        submission->draws = draws;
        auto& bindings = submission->bindings;
        const bool readPixels = !window || captureFrames;
        int frameSlot = 0;
        QRhiResourceUpdateBatch* updates = nullptr;
        QRhiReadbackResult readback;
        bool complete = false;
        bool started = false;
        try
        {
            bindings.reserve(draws.size());
            for (const auto& draw : draws)
            {
                (void)draw;
                Binding binding;
                binding.uniform.reset(device->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, kUniformBytes));
                require(binding.uniform->create(), "Cannot allocate draw uniforms");
                binding.bindings.reset(device->newShaderResourceBindings());
                binding.bindings->setBindings({QRhiShaderResourceBinding::uniformBuffer(
                    0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage,
                    binding.uniform.get())});
                require(binding.bindings->create(), "Cannot allocate draw bindings");
                bindings.push_back(std::move(binding));
            }
            QRhiCommandBuffer* commands = nullptr;
            if (window)
            {
                require(device->beginFrame(target->swapchain.get()) == QRhi::FrameOpSuccess,
                        "Cannot begin swapchain frame; resize or restart explicitly");
                started = true;
                commands = target->swapchain->currentFrameCommandBuffer();
                frameSlot = device->currentFrameSlot();
                const auto frameCount = device->resourceLimit(QRhi::FramesInFlight);
                require(frameSlot >= 0 && frameSlot < frameCount, "Invalid RHI frame slot");
                flights.resize(static_cast<std::size_t>(frameCount));
                flights[frameSlot].reset();
            }
            else
            {
                require(device->beginOffscreenFrame(&commands) == QRhi::FrameOpSuccess, "Cannot begin GPU frame");
                started = true;
            }
            updates = device->nextResourceUpdateBatch();
            for (std::size_t i = 0; i < draws.size(); ++i)
            {
                auto& draw = draws[i];
                if (draw.mesh->dirty)
                {
                    updates->uploadStaticBuffer(draw.mesh->buffer.get(), draw.mesh->vertices.data());
                }
                updates->updateDynamicBuffer(bindings[i].uniform.get(), 0, kUniformBytes, &draw.uniforms);
            }
            const auto& color = frame.clearColor;
            commands->beginPass(window ? target->swapchain->currentFrameRenderTarget() : target->target.get(),
                                QColor::fromRgbF(color[0], color[1], color[2], color[3]), {1.0f, 0}, updates);
            updates = nullptr;
            commands->setViewport({0, 0, static_cast<float>(frame.width), static_cast<float>(frame.height)});
            for (std::size_t i = 0; i < draws.size(); ++i)
            {
                const auto& mesh = *draws[i].mesh;
                commands->setGraphicsPipeline(mesh.primitive == GAPrimitiveType::Triangles ? target->triangles.get()
                                                                                           : target->lines.get());
                commands->setShaderResources(bindings[i].bindings.get());
                const QRhiCommandBuffer::VertexInput input(mesh.buffer.get(), 0);
                commands->setVertexInput(0, 1, &input);
                commands->draw(static_cast<std::uint32_t>(mesh.vertices.size() / kVertexComponents));
            }
            if (readPixels)
            {
                readback.completed = [&]
                {
                    complete = true;
                };
                updates = device->nextResourceUpdateBatch();
                updates->readBackTexture(
                    window ? QRhiReadbackDescription() : QRhiReadbackDescription(target->color.get()), &readback);
            }
            commands->endPass(updates);
            updates = nullptr;
            const auto result = window ? device->endFrame(target->swapchain.get()) : device->endOffscreenFrame();
            started = false;
            require(result == QRhi::FrameOpSuccess, "Cannot complete GPU frame");
            if (readPixels)
            {
                require(device->finish() == QRhi::FrameOpSuccess && complete, "Cannot complete GPU readback");
                require(readback.pixelSize == pixelSize() &&
                            readback.data.size() >= static_cast<qsizetype>(frame.width) * frame.height * 4,
                        "Incomplete GPU image");
                const auto format = QImage::Format_RGBA8888;
                require(readback.format == QRhiTexture::BGRA8 || readback.format == QRhiTexture::RGBA8,
                        "Unsupported readback format");
                QImage next(reinterpret_cast<const uchar*>(readback.data.constData()), readback.pixelSize.width(),
                            readback.pixelSize.height(), format);
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
                image = device->isYUpInFramebuffer() ? next.flipped(Qt::Vertical) : next.copy();
#else
                image = device->isYUpInFramebuffer() ? next.mirrored(false, true) : next.copy();
#endif
                if (readback.format == QRhiTexture::BGRA8)
                    image = image.rgbSwapped();
                require(!image.isNull(), "Cannot allocate readback image");
            }
            if (window)
                flights[frameSlot] = std::move(submission);
            for (auto& draw : draws)
                draw.mesh->dirty = false;
            error.clear();
            return GARenderResult::Success;
        }
        catch (const std::exception& exception)
        {
            if (updates)
                updates->release();
            if (started)
                (void)(window ? device->endFrame(target->swapchain.get()) : device->endOffscreenFrame());
            (void)device->finish();
            const auto failure = fail(exception);
            return device->isDeviceLost() ? GARenderResult::DeviceLost : failure;
        }
    }
};

GAQtRhiAssembly::GAQtRhiAssembly(GARenderBackend backend, GAQtRhiRenderPolicy policy, QWindow* window,
                                 bool captureFrames)
    : GARenderBackendBase(backend, window ? "Qt RHI Window" : "Qt RHI Offscreen", 1,
                          GARenderCapability::TriangleMesh | GARenderCapability::Lines |
                              GARenderCapability::WorldNormalColor | GARenderCapability::DirectionalLambert |
                              (window ? GARenderCapability::None : GARenderCapability::Offscreen))
    , impl_(std::make_unique<Impl>(backend, policy, window, captureFrames))
{
}
GAQtRhiAssembly::~GAQtRhiAssembly()
{
    shutdown();
}
QImage GAQtRhiAssembly::lastImage() const
{
    return impl_->image;
}
QString GAQtRhiAssembly::errorString() const
{
    return impl_->error;
}
bool GAQtRhiAssembly::probeBackend() const noexcept
{
    if (!guiThread() || !impl_->policy.maximumVertices || !impl_->policy.maximumDraws ||
        !impl_->policy.maximumDimension)
        return false;
    if (impl_->device)
        return !impl_->device->isDeviceLost();
    try
    {
        Impl probe(impl_->backend, impl_->policy, impl_->window);
        probe.device = probe.makeDevice();
        return bool(probe.device);
    }
    catch (...)
    {
        return false;
    }
}
GARenderResult GAQtRhiAssembly::initializeBackend()
{
    try
    {
        initializeShaders();
        impl_->device = impl_->makeDevice();
        require(bool(impl_->device), "Cannot create RHI device");
        impl_->layout.reset(impl_->device->newShaderResourceBindings());
        impl_->layout->setBindings({QRhiShaderResourceBinding::uniformBuffer(
            0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, nullptr, 0,
            kUniformBytes)});
        require(impl_->layout->create(), "Cannot create pipeline layout");
        return GARenderResult::Success;
    }
    catch (const std::exception& exception)
    {
        auto result = impl_->fail(exception);
        shutdownBackend();
        return result;
    }
}
void GAQtRhiAssembly::shutdownBackend() noexcept
{
    impl_->drain();
    impl_->draws.clear();
    impl_->meshes.clear();
    impl_->target.reset();
    impl_->layout.reset();
    impl_->device.reset();
    impl_->fallback.reset();
#if QT_CONFIG(vulkan) && __has_include(<vulkan/vulkan.h>)
    impl_->vulkan.reset();
#endif
    impl_->image = {};
    impl_->active = false;
}
GARenderResult GAQtRhiAssembly::attachSurfaceBackend(const GANativeRenderSurface& surface)
{
    if (impl_->window)
    {
        if (surface.window != reinterpret_cast<void*>(impl_->window->winId()) || surface.layer || surface.display)
            return GARenderResult::InvalidArgument;
    }
    else if (surface.window || surface.layer || surface.display)
        return GARenderResult::Unsupported;
    return impl_->resize(surface.width, surface.height, surface.devicePixelRatio);
}
void GAQtRhiAssembly::detachSurfaceBackend() noexcept
{
    impl_->drain();
    impl_->target.reset();
    impl_->image = {};
}
GARenderResult GAQtRhiAssembly::resizeSurfaceBackend(std::uint32_t width, std::uint32_t height, float ratio)
{
    return impl_->resize(width, height, ratio);
}
GARenderHandle GAQtRhiAssembly::createMeshBackend(const GAMeshBufferView& view)
{
    if (!impl_->nextHandle)
        return GAInvalidRenderHandle;
    try
    {
        auto mesh = impl_->copyMesh(view);
        if (!mesh)
            return GAInvalidRenderHandle;
        const auto handle = impl_->nextHandle;
        impl_->meshes.emplace(handle, std::move(mesh));
        ++impl_->nextHandle;
        return handle;
    }
    catch (const std::exception& exception)
    {
        (void)impl_->fail(exception);
        return GAInvalidRenderHandle;
    }
}
GARenderResult GAQtRhiAssembly::updateMeshBackend(GARenderHandle handle, const GAMeshBufferView& view)
{
    try
    {
        auto mesh = impl_->copyMesh(view);
        if (!mesh)
            return GARenderResult::InvalidArgument;
        impl_->meshes.at(handle) = std::move(mesh);
        return GARenderResult::Success;
    }
    catch (const std::exception& exception)
    {
        return impl_->fail(exception);
    }
}
void GAQtRhiAssembly::destroyMeshBackend(GARenderHandle handle) noexcept
{
    impl_->meshes.erase(handle);
}
void GAQtRhiAssembly::releaseUnusedResourcesBackend() {}
GARenderResult GAQtRhiAssembly::beginFrameBackend(const GARenderFrameInfo& frame)
{
    if (!guiThread())
        return GARenderResult::InvalidState;
    if (impl_->pixelSize() != QSize(static_cast<int>(frame.width), static_cast<int>(frame.height)))
        return GARenderResult::InvalidArgument;
    try
    {
        for (float value : frame.clearColor)
            require(std::isfinite(value) && value >= 0 && value <= 1, "Invalid clear color");
        impl_->viewProjection = impl_->device->clipSpaceCorrMatrix() * matrix(frame.projection) * matrix(frame.view);
        for (std::size_t i = 0; i < kMatrixComponents; ++i)
            require(std::isfinite(impl_->viewProjection.constData()[i]), "Camera matrix overflow");
        impl_->frame = frame;
        impl_->draws.clear();
        impl_->active = true;
        return GARenderResult::Success;
    }
    catch (const std::exception& exception)
    {
        (void)impl_->fail(exception);
        return GARenderResult::InvalidArgument;
    }
}
GARenderResult GAQtRhiAssembly::drawBackend(const GARenderItem* items, std::size_t count)
{
    if (count > impl_->policy.maximumDraws - impl_->draws.size())
        return GARenderResult::InvalidArgument;
    try
    {
        std::vector<Impl::Draw> pending;
        pending.reserve(count);
        for (std::size_t i = 0; i < count; ++i)
        {
            if (!items[i].visible)
                continue;
            Impl::Draw draw{impl_->meshes.at(items[i].mesh), {}};
            const auto model = matrix(items[i].model);
            if (items[i].shading != GARenderShading::Unlit)
            {
                require(draw.mesh->hasNormals, "Normal-based shading requires normal attributes");
                require(model(3, 0) == 0 && model(3, 1) == 0 && model(3, 2) == 0 && model(3, 3) == 1,
                        "Normal-based shading requires an affine model");
                bool invertible = false;
                const auto inverse = model.inverted(&invertible);
                require(invertible, "Normal-based shading requires an invertible model");
                // Inverse-transpose of the model's linear part; camera must not rotate world colors.
                float scale = 0;
                for (int row = 0; row < 3; ++row)
                    for (int col = 0; col < 3; ++col)
                    {
                        require(std::isfinite(inverse(col, row)), "Normal matrix overflow");
                        scale = std::max(scale, std::abs(inverse(col, row)));
                    }
                require(scale > 0, "Invalid normal matrix");
                for (int row = 0; row < 3; ++row)
                    for (int col = 0; col < 3; ++col)
                        draw.uniforms.normalTransform[col * 4 + row] = inverse(col, row) / scale;
                draw.uniforms.options[0] = items[i].shading == GARenderShading::WorldNormalColor ? 1 : 2;
                const auto& light = impl_->frame.light;
                const double length =
                    std::hypot(static_cast<double>(light.direction[0]), static_cast<double>(light.direction[1]),
                               static_cast<double>(light.direction[2]));
                for (std::size_t axis = 0; axis < kPositionComponents; ++axis)
                    draw.uniforms.lightDirectionAmbient[axis] =
                        length > 0 ? static_cast<float>(light.direction[axis] / length) : 0;
                draw.uniforms.lightDirectionAmbient[3] = light.ambient;
                draw.uniforms.lightParameters[0] = light.diffuse;
            }
            const auto mvp = impl_->viewProjection * model;
            for (std::size_t c = 0; c < kMatrixComponents; ++c)
            {
                require(std::isfinite(mvp.constData()[c]), "MVP overflow");
                draw.uniforms.mvp[c] = mvp.constData()[c];
            }
            for (std::size_t c = 0; c < std::size(items[i].color); ++c)
            {
                const auto value = items[i].color[c];
                require(std::isfinite(value) && value >= 0 && value <= 1, "Invalid draw color");
                draw.uniforms.color[c] = value;
            }
            pending.push_back(std::move(draw));
        }
        impl_->draws.insert(impl_->draws.end(), pending.begin(), pending.end());
        return GARenderResult::Success;
    }
    catch (const std::bad_alloc& exception)
    {
        return impl_->fail(exception);
    }
    catch (const std::exception& exception)
    {
        (void)impl_->fail(exception);
        return GARenderResult::InvalidArgument;
    }
}
GARenderResult GAQtRhiAssembly::endFrameBackend()
{
    auto result = impl_->render();
    impl_->draws.clear();
    impl_->active = false;
    return result;
}
GARenderResult GAQtRhiAssembly::waitIdleBackend(std::uint64_t)
{
    // endFrame already waits for readback; there is no pending GPU work to time out.
    if (impl_->active)
        return GARenderResult::InvalidState;
    if (impl_->device->isDeviceLost())
        return GARenderResult::DeviceLost;
    return impl_->window && !impl_->captureFrames ? GARenderResult::Unsupported : GARenderResult::Success;
}
