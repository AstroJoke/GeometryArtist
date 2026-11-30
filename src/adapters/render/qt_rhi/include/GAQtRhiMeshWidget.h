#pragma once

#include "GAMeshFrame.h"

#include <QRhiWidget>

namespace ga::render
{
// Qt Widgets/RHI boundary with no BooleanDemo, CGAL, or spatial-index dependency.
class RhiMeshWidget : public QRhiWidget, public MeshFrameConsumer
{
public:
    explicit RhiMeshWidget(QWidget* parent = nullptr);
    ~RhiMeshWidget() override;
    bool setBackend(const QString& name);    // Call before showing: auto, metal, vulkan, opengl, d3d11, null.
    void setFrame(MeshFrame frame) override; // GUI thread only; geometry can be shared across frames.
    QString renderingError() const;
    QString activeBackend() const;
    std::size_t uploadedMeshCount() const;
    MeshUploadStatistics uploadStatistics() const;
    void setBatchPolicy(MeshBatchPolicy policy); // GUI thread; built-in shaders only.
    bool batchingAvailable() const;
    MeshRenderStatistics renderStatistics() const; // Last CPU frame; not GPU/presentation time.

protected:
    void initialize(QRhiCommandBuffer* cb) override;
    void render(QRhiCommandBuffer* cb) override;
    void releaseResources() override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace ga::render
