#pragma once

#include "GARenderAssembly.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>

class GARenderBackendBase : public GARenderAssembly
{
public:
    ~GARenderBackendBase() override;

    bool init() override;
    void shutdown() noexcept override;
    [[nodiscard]] bool isInitialized() const noexcept override;

    [[nodiscard]] const char* rendererName() const noexcept override;
    [[nodiscard]] std::uint32_t rendererVersion() const noexcept override;
    [[nodiscard]] GARenderBackend backend() const noexcept override;
    [[nodiscard]] GARenderCapability capabilities() const noexcept override;
    [[nodiscard]] bool isBackendAvailable() const noexcept override;
    bool setProperty(const char* name, const char* value) override;
    [[nodiscard]] const char* property(const char* name) const noexcept override;

    GARenderResult attachSurface(const GANativeRenderSurface& surface) override;
    void detachSurface() noexcept override;
    [[nodiscard]] bool hasSurface() const noexcept override;
    GARenderResult resizeSurface(std::uint32_t width, std::uint32_t height, float devicePixelRatio) override;

    [[nodiscard]] GARenderHandle createMesh(const GAMeshBufferView& mesh) override;
    GARenderResult updateMesh(GARenderHandle mesh, const GAMeshBufferView& data) override;
    void destroyMesh(GARenderHandle mesh) noexcept override;
    [[nodiscard]] bool isMeshValid(GARenderHandle mesh) const noexcept override;
    void releaseUnusedResources() override;

    GARenderResult beginFrame(const GARenderFrameInfo& frame) override;
    GARenderResult draw(const GARenderItem* items, std::size_t count) override;
    GARenderResult endFrame() override;
    GARenderResult waitIdle(std::uint64_t timeoutMilliseconds) override;

    void setObserver(GARenderObserver observer, void* userData) noexcept override;
    void clearObserver() noexcept override;

protected:
    GARenderBackendBase(GARenderBackend backend, const char* name, std::uint32_t version,
                        GARenderCapability capabilities);

    void notify(GARenderEventType type, GARenderResult result, const char* message) const noexcept;

    [[nodiscard]] virtual bool probeBackend() const noexcept = 0;
    [[nodiscard]] virtual GARenderResult initializeBackend() = 0;
    virtual void shutdownBackend() noexcept = 0;
    [[nodiscard]] virtual GARenderResult attachSurfaceBackend(const GANativeRenderSurface& surface) = 0;
    virtual void detachSurfaceBackend() noexcept = 0;
    [[nodiscard]] virtual GARenderResult resizeSurfaceBackend(std::uint32_t width, std::uint32_t height,
                                                              float devicePixelRatio) = 0;
    [[nodiscard]] virtual GARenderHandle createMeshBackend(const GAMeshBufferView& mesh) = 0;
    [[nodiscard]] virtual GARenderResult updateMeshBackend(GARenderHandle mesh, const GAMeshBufferView& data) = 0;
    virtual void destroyMeshBackend(GARenderHandle mesh) noexcept = 0;
    virtual void releaseUnusedResourcesBackend() = 0;
    [[nodiscard]] virtual GARenderResult beginFrameBackend(const GARenderFrameInfo& frame) = 0;
    [[nodiscard]] virtual GARenderResult drawBackend(const GARenderItem* items, std::size_t count) = 0;
    [[nodiscard]] virtual GARenderResult endFrameBackend() = 0;
    [[nodiscard]] virtual GARenderResult waitIdleBackend(std::uint64_t timeoutMilliseconds) = 0;

private:
    GARenderBackend backend_;
    std::string name_;
    std::uint32_t version_;
    GARenderCapability capabilities_;
    bool initialized_ = false;
    bool surfaceAttached_ = false;
    bool frameActive_ = false;
    std::unordered_map<std::string, std::string> properties_;
    std::unordered_map<GARenderHandle, bool> meshes_;
    GARenderObserver observer_ = nullptr;
    void* observerUserData_ = nullptr;
};
