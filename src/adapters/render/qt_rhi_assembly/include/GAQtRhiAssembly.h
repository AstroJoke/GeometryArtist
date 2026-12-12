#pragma once
#include "GARenderBackendBase.h"

#include <QImage>
#include <QString>
#include <memory>

class QWindow;

struct GAQtRhiRenderPolicy
{
    std::size_t maximumVertices = 1u << 20;
    std::size_t maximumDraws = 4096;
    std::uint32_t maximumDimension = 4096;
};
// Shared resource/pass implementation; adapters choose offscreen or a borrowed QWindow.
class GAQtRhiAssembly : public GARenderBackendBase
{
public:
    ~GAQtRhiAssembly() override;
    [[nodiscard]] QImage lastImage() const;
    [[nodiscard]] QString errorString() const;

protected:
    GAQtRhiAssembly(GARenderBackend backend, GAQtRhiRenderPolicy policy, QWindow* window, bool captureFrames);
    bool probeBackend() const noexcept override;
    GARenderResult initializeBackend() override;
    void shutdownBackend() noexcept override;
    GARenderResult attachSurfaceBackend(const GANativeRenderSurface&) override;
    void detachSurfaceBackend() noexcept override;
    GARenderResult resizeSurfaceBackend(std::uint32_t, std::uint32_t, float) override;
    GARenderHandle createMeshBackend(const GAMeshBufferView&) override;
    GARenderResult updateMeshBackend(GARenderHandle, const GAMeshBufferView&) override;
    void destroyMeshBackend(GARenderHandle) noexcept override;
    void releaseUnusedResourcesBackend() override;
    GARenderResult beginFrameBackend(const GARenderFrameInfo&) override;
    GARenderResult drawBackend(const GARenderItem*, std::size_t) override;
    GARenderResult endFrameBackend() override;
    GARenderResult waitIdleBackend(std::uint64_t) override;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
