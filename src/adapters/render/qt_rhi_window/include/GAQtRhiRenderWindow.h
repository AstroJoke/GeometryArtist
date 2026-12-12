#pragma once
#include "GAMeshFrame.h"
#include "GARenderBatchStatistics.h"
#include "GARenderTypes.h"

#include <QImage>
#include <QWindow>
#include <functional>
#include <memory>

// A coalescing Qt window host for the GA frame session. No geometry/workbench ownership.
class GAQtRhiRenderWindow final : public QWindow, public ga::render::MeshFrameConsumer
{
public:
    explicit GAQtRhiRenderWindow(GARenderBackend backend, bool captureFrames = false);
    ~GAQtRhiRenderWindow() override;
    void setFrame(ga::render::MeshFrame frame) override;
    void setFrame(ga::render::MeshFrame frame, float sourceAspectRatio);
    [[nodiscard]] QString renderingError() const;
    [[nodiscard]] std::uint64_t submittedFrames() const;
    [[nodiscard]] QImage lastImage() const;
    void setErrorHandler(std::function<void(const QString&)> handler);
    // Explicit host policy; normalColors on an individual draw takes precedence.
    void setShading(GARenderShading shading, const GADirectionalLight& light = {});
    void setBatchPolicy(const ga::render::MeshBatchPolicy& policy);
    [[nodiscard]] GARenderBatchStatistics batchStatistics() const noexcept;
    void retry(); // Explicit restart after failure.

protected:
    bool event(QEvent* event) override;
    void exposeEvent(QExposeEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
    void present();
};
