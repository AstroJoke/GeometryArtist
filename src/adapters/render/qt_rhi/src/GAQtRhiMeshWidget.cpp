#include "GAQtRhiMeshWidget.h"

#include "GAMeshBatchCache.h"
#include "GAQtMeshFrameAdapter.h"

#include <QFile>
#include <algorithm>
#include <chrono>
#include <map>
#include <rhi/qrhi.h>
#include <set>
#include <stdexcept>

static void initializeMeshShaders()
{
    Q_INIT_RESOURCE(ga_mesh_shaders);
}

namespace ga::render
{
namespace
{
constexpr int kUniformBytes = sizeof(MeshShaderUniforms);

QShader shader(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QShader::fromSerialized(file.readAll());
}

void check(bool success, const char* message)
{
    if (!success)
        throw std::runtime_error(message);
}
} // namespace

struct RhiMeshWidget::Impl
{
    struct MeshResources
    {
        std::shared_ptr<const MeshGeometry> geometry;
        std::unique_ptr<QRhiBuffer> vertices;
        std::unique_ptr<QRhiBuffer> indices;
        std::unique_ptr<QRhiBuffer> uniforms;
        std::unique_ptr<QRhiShaderResourceBindings> bindings;
        int triangleCount = 0;
        int lineCount = 0;
        int edgeCount = 0;
        int normalCount = 0;
        bool wireframe = false;
        bool showNormals = false;
    };
    QRhi* device = nullptr;
    MeshFrame frame;
    MeshUploadStatistics uploads;
    MeshBatchPolicy batchPolicy;
    MeshRenderStatistics statistics;
    detail::MeshBatchCache batchCache;
    std::map<std::uint64_t, MeshResources> pages;
    std::map<std::uint64_t, MeshResources> meshes;
    std::unique_ptr<QRhiGraphicsPipeline> triangles;
    std::unique_ptr<QRhiGraphicsPipeline> lines;
    std::unique_ptr<QRhiShaderResourceBindings> layout;
    QString error;
    QString backend;

    void fail(const QString& message)
    {
        if (error.isEmpty())
            qWarning().noquote() << "GA mesh renderer:" << message;
        error = message;
    }
};

RhiMeshWidget::RhiMeshWidget(QWidget* parent)
    : QRhiWidget(parent)
    , impl_(std::make_unique<Impl>())
{
    initializeMeshShaders();
    connect(this, &QRhiWidget::renderFailed, this,
            [this]
            {
                if (impl_->error.isEmpty())
                    impl_->fail(QStringLiteral("Qt could not initialize the requested graphics backend."));
            });
}

RhiMeshWidget::~RhiMeshWidget()
{
    releaseResources();
}

bool RhiMeshWidget::setBackend(const QString& name)
{
    if (isVisible() || impl_->device)
        return false;
    const QString value = name.trimmed().toLower();
    if (value.isEmpty() || value == "auto")
        return true;
    if (value == "metal")
        setApi(Api::Metal);
    else if (value == "vulkan")
        setApi(Api::Vulkan);
    else if (value == "opengl")
        setApi(Api::OpenGL);
    else if (value == "d3d11")
        setApi(Api::Direct3D11);
    else if (value == "null")
        setApi(Api::Null);
    else
        return false;
    return true;
}

void RhiMeshWidget::setFrame(MeshFrame frame)
{
    validateMeshFrame(frame);
    impl_->frame = std::move(frame);
    update();
}

QString RhiMeshWidget::renderingError() const
{
    return impl_->error;
}
QString RhiMeshWidget::activeBackend() const
{
    return impl_->backend;
}
std::size_t RhiMeshWidget::uploadedMeshCount() const
{
    if (impl_->pages.empty())
        return impl_->meshes.size();
    return impl_->frame.meshes.size();
}
MeshUploadStatistics RhiMeshWidget::uploadStatistics() const
{
    return impl_->uploads;
}

bool RhiMeshWidget::batchingAvailable() const
{
#ifdef GA_MESH_BUILTIN_SHADERS
    return true;
#else
    return false;
#endif
}
void RhiMeshWidget::setBatchPolicy(MeshBatchPolicy policy)
{
    constexpr std::size_t kMaximumPageVertices = 1u << 20;
    constexpr std::size_t kMaximumPageMembers = 4096;
    if (!policy.maximumPageMembers || policy.maximumPageMembers > kMaximumPageMembers ||
        policy.maximumPageVertices < kTriangleVertices || policy.maximumPageVertices > kMaximumPageVertices)
        throw std::invalid_argument("Invalid mesh batch page budget");
    if (policy.enabled && !batchingAvailable())
        throw std::invalid_argument("Batching requires the built-in shader pair");
    impl_->batchPolicy = policy;
    impl_->batchCache.clear();
    impl_->pages.clear();
    update();
}
MeshRenderStatistics RhiMeshWidget::renderStatistics() const
{
    return impl_->statistics;
}

void RhiMeshWidget::releaseResources()
{
    // Release every GPU resource before QRhi destruction; retain CPU snapshots for reparenting.
    impl_->triangles.reset();
    impl_->lines.reset();
    impl_->layout.reset();
    impl_->meshes.clear();
    impl_->pages.clear();
    impl_->batchCache.clear();
    impl_->device = nullptr;
    impl_->backend.clear();
}

void RhiMeshWidget::initialize(QRhiCommandBuffer*)
{
    if (impl_->device != rhi())
        releaseResources();
    impl_->device = rhi();
    impl_->backend = QString::fromLatin1(rhi()->backendName());
    impl_->error.clear();
    // A resize, new sample count, or render target may invalidate pipeline compatibility.
    impl_->triangles.reset();
    impl_->lines.reset();
}

void RhiMeshWidget::render(QRhiCommandBuffer* cb)
{
    auto* device = impl_->device;
    if (!device || !impl_->error.isEmpty())
        return;
    using Clock = std::chrono::steady_clock;
    const auto started = Clock::now();
    auto milliseconds = [](auto begin)
    {
        return std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
    };
    const auto number = impl_->statistics.frameNumber + 1;
    impl_->statistics = {};
    impl_->statistics.frameNumber = number;
    auto& stats = impl_->statistics;
    QRhiResourceUpdateBatch* updates = device->nextResourceUpdateBatch();
    try
    {
        auto draws = impl_->batchCache.prepare(impl_->frame, impl_->batchPolicy);
        std::set<std::uint64_t> live, livePages;
        for (const auto& item : draws)
        {
            if (item.page)
                livePages.insert(item.draw->batchGroup);
            else
                live.insert(item.draw->id);
        }
        std::erase_if(impl_->meshes,
                      [&](const auto& entry)
                      {
                          return !live.contains(entry.first);
                      });
        std::erase_if(impl_->pages,
                      [&](const auto& entry)
                      {
                          return !livePages.contains(entry.first);
                      });
        stats.batchPages = livePages.size();
        for (const auto& item : draws)
        {
            const auto& draw = *item.draw;
            auto& gpu = item.page ? impl_->pages[draw.batchGroup] : impl_->meshes[draw.id];
            if (item.page)
            {
                const auto& page = *item.page;
                const auto bytes = static_cast<int>(page.vertices.size() * sizeof(MeshVertex));
                const bool allocate = !gpu.vertices || gpu.vertices->size() != bytes;
                if (allocate)
                {
                    gpu.vertices.reset(device->newBuffer(QRhiBuffer::Static, QRhiBuffer::VertexBuffer, bytes));
                    check(gpu.vertices->create(), "Cannot allocate batch vertex buffer");
                    gpu.indices.reset(
                        device->newBuffer(QRhiBuffer::Static, QRhiBuffer::IndexBuffer,
                                          static_cast<int>(page.vertices.size() * sizeof(std::uint32_t))));
                    check(gpu.indices->create(), "Cannot allocate batch index buffer");
                    stats.bufferCreates += 2;
                }
                for (auto range : allocate ? page.active : page.dirty)
                {
                    const auto size = range.count * sizeof(MeshVertex);
                    updates->uploadStaticBuffer(gpu.vertices.get(),
                                                static_cast<quint32>(range.offset * sizeof(MeshVertex)),
                                                static_cast<quint32>(size), page.vertices.data() + range.offset);
                    ++impl_->uploads.geometryUpdates;
                    impl_->uploads.vertexBytes += size;
                    stats.vertexBytes += size;
                }
                if ((allocate || page.indicesChanged) && !page.indices.empty())
                {
                    const auto size = page.indices.size() * sizeof(std::uint32_t);
                    updates->uploadStaticBuffer(gpu.indices.get(), 0, static_cast<quint32>(size), page.indices.data());
                    stats.indexBytes += size;
                }
                gpu.triangleCount = static_cast<int>(page.indices.size());
            }
            else if (gpu.geometry != draw.geometry || gpu.wireframe != draw.wireframe ||
                     gpu.showNormals != draw.showNormals)
            {
                // Keep uniform/binding objects across geometry changes.
                gpu.vertices.reset();
                gpu.geometry.reset();
                gpu.wireframe = draw.wireframe;
                gpu.showNormals = draw.showNormals;
                const auto& triangles = draw.geometry->triangles;
                gpu.triangleCount = static_cast<int>(triangles.size());
                gpu.edgeCount = draw.wireframe ? 2 * gpu.triangleCount : 0;
                gpu.normalCount = draw.showNormals ? 2 * gpu.triangleCount : 0;
                gpu.lineCount = static_cast<int>(draw.geometry->lines.size());
                if (triangles.empty() && !gpu.lineCount)
                {
                    gpu.geometry = draw.geometry;
                    continue;
                }
                std::vector<MeshVertex> vertices = gpu.lineCount ? draw.geometry->lines : triangles;
                vertices.reserve(gpu.triangleCount + gpu.edgeCount + gpu.normalCount);
                if (draw.wireframe)
                    for (std::size_t i = 0; i < triangles.size(); i += kTriangleVertices)
                        for (int edge = 0; edge < kTriangleVertices; ++edge)
                        {
                            vertices.push_back(triangles[i + edge]);
                            vertices.push_back(triangles[i + (edge + 1) % kTriangleVertices]);
                        }
                if (draw.showNormals)
                    for (const auto& vertex : triangles)
                    {
                        auto end = vertex;
                        const QVector3D normal(vertex.normal[0], vertex.normal[1], vertex.normal[2]);
                        const auto offset = normal.normalized() * kNormalLength;
                        for (int axis = 0; axis < 3; ++axis)
                            end.position[axis] += offset[axis];
                        vertices.push_back(vertex);
                        vertices.push_back(end);
                    }
                gpu.vertices.reset(device->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer,
                                                     static_cast<int>(vertices.size() * sizeof(MeshVertex))));
                check(gpu.vertices->create(), "Cannot allocate mesh vertex buffer");
                ++stats.bufferCreates;
                updates->uploadStaticBuffer(gpu.vertices.get(), vertices.data());
                ++impl_->uploads.geometryUpdates;
                impl_->uploads.vertexBytes += vertices.size() * sizeof(MeshVertex);
                stats.vertexBytes += vertices.size() * sizeof(MeshVertex);
                gpu.geometry = draw.geometry;
            }
            if (!gpu.triangleCount && !gpu.lineCount)
                continue;
            if (!gpu.uniforms)
            {
                gpu.uniforms.reset(device->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, kUniformBytes));
                check(gpu.uniforms->create(), "Cannot allocate mesh uniform buffer");
                gpu.bindings.reset(device->newShaderResourceBindings());
                gpu.bindings->setBindings({QRhiShaderResourceBinding::uniformBuffer(
                    0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage,
                    gpu.uniforms.get())});
                check(gpu.bindings->create(), "Cannot create mesh shader bindings");
                ++stats.bufferCreates;
                ++stats.bindingCreates;
            }
            if (!impl_->triangles)
            {
                if (!impl_->layout)
                {
                    // Keep pipeline layout alive independently of any removable scene object.
                    impl_->layout.reset(device->newShaderResourceBindings());
                    impl_->layout->setBindings({QRhiShaderResourceBinding::uniformBuffer(
                        0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, nullptr,
                        0, kUniformBytes)});
                    check(impl_->layout->create(), "Cannot create mesh binding layout");
                }
                const auto vert = shader(":/ga/render/ga_mesh.vert.qsb");
                const auto frag = shader(":/ga/render/ga_mesh.frag.qsb");
                check(vert.isValid() && frag.isValid(), "Cannot load portable mesh shaders");
                auto pipeline = [&](QRhiGraphicsPipeline::Topology topology)
                {
                    std::unique_ptr<QRhiGraphicsPipeline> result(device->newGraphicsPipeline());
                    result->setTopology(topology);
                    result->setShaderStages({{QRhiShaderStage::Vertex, vert}, {QRhiShaderStage::Fragment, frag}});
                    QRhiVertexInputLayout layout;
                    layout.setBindings({{sizeof(MeshVertex)}});
                    layout.setAttributes({{0, 0, QRhiVertexInputAttribute::Float3, 0},
                                          {0, 1, QRhiVertexInputAttribute::Float3, 3 * sizeof(float)}});
                    result->setVertexInputLayout(layout);
                    result->setShaderResourceBindings(impl_->layout.get());
                    result->setRenderPassDescriptor(renderTarget()->renderPassDescriptor());
                    result->setSampleCount(renderTarget()->sampleCount());
                    result->setDepthTest(true);
                    result->setDepthWrite(topology == QRhiGraphicsPipeline::Triangles);
                    result->setDepthOp(QRhiGraphicsPipeline::LessOrEqual);
                    result->setCullMode(QRhiGraphicsPipeline::None);
                    check(result->create(), "Cannot create mesh graphics pipeline");
                    return result;
                };
                impl_->triangles = pipeline(QRhiGraphicsPipeline::Triangles);
                impl_->lines = pipeline(QRhiGraphicsPipeline::Lines);
            }
            MeshShaderUniforms uniforms;
            // Qt matrix arithmetic and clip correction stay inside the backend.
            const auto model = qt::toQt(draw.model);
            uniforms.mvp = qt::fromQt(device->clipSpaceCorrMatrix() * qt::toQt(impl_->frame.viewProjection) * model);
            QMatrix4x4 normals;
            const auto normalMatrix = model.normalMatrix();
            for (int row = 0; row < 3; ++row)
                for (int col = 0; col < 3; ++col)
                    normals(row, col) = normalMatrix(row, col);
            uniforms.normalTransform = qt::fromQt(normals);
            uniforms.color = draw.color;
            uniforms.options[0] = draw.normalColors ? 1.0f : 0.0f;
            updates->updateDynamicBuffer(gpu.uniforms.get(), 0, kUniformBytes, &uniforms);
        }
        stats.preparationMs = milliseconds(started);
        const auto recording = Clock::now();
        cb->beginPass(renderTarget(), qt::toQt(impl_->frame.background), {1.0f, 0}, updates);
        updates = nullptr;
        const auto size = renderTarget()->pixelSize();
        cb->setViewport(QRhiViewport(0, 0, size.width(), size.height()));
        for (const auto& item : draws)
        {
            const auto& draw = *item.draw;
            auto& gpu = item.page ? impl_->pages.at(draw.batchGroup) : impl_->meshes.at(draw.id);
            if (!gpu.triangleCount && !gpu.lineCount)
                continue;
            cb->setGraphicsPipeline((draw.wireframe || gpu.lineCount) ? impl_->lines.get() : impl_->triangles.get());
            cb->setShaderResources(gpu.bindings.get());
            const QRhiCommandBuffer::VertexInput input(gpu.vertices.get(), 0);
            if (item.page)
            {
                cb->setVertexInput(0, 1, &input, gpu.indices.get(), 0, QRhiCommandBuffer::IndexUInt32);
                cb->drawIndexed(gpu.triangleCount);
            }
            else
            {
                cb->setVertexInput(0, 1, &input);
                if (gpu.lineCount)
                    cb->draw(gpu.lineCount);
                else
                    cb->draw(draw.wireframe ? gpu.edgeCount : gpu.triangleCount, 1, draw.wireframe ? gpu.triangleCount : 0);
            }
            ++stats.drawCalls;
            if (gpu.normalCount && !item.page)
            {
                cb->setGraphicsPipeline(impl_->lines.get());
                cb->setShaderResources(gpu.bindings.get());
                cb->setVertexInput(0, 1, &input);
                cb->draw(gpu.normalCount, 1, gpu.triangleCount + gpu.edgeCount);
                ++stats.drawCalls;
            }
        }
        cb->endPass();
        stats.commandMs = milliseconds(recording);
        stats.renderCpuMs = milliseconds(started);
    }
    catch (const std::exception& error)
    {
        if (updates)
            updates->release();
        impl_->fail(QString::fromUtf8(error.what()));
        emit renderFailed();
    }
}
} // namespace ga::render
