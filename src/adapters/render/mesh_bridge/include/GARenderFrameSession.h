#pragma once

#include "GAMeshFrame.h"
#include "GARenderAssembly.h"
#include "GARenderBatchStatistics.h"

#include <memory>

// Exclusively drives a borrowed, initially uninitialized assembly, without owning
// its native surface, backend object or geometry. Use the owning thread; never destroy from callbacks.
class GARenderFrameSession final
{
public:
    explicit GARenderFrameSession(GARenderAssembly& backend);
    ~GARenderFrameSession();
    GARenderFrameSession(const GARenderFrameSession&) = delete;
    GARenderFrameSession& operator=(const GARenderFrameSession&) = delete;

    [[nodiscard]] GARenderResult start(const GANativeRenderSurface& surface);
    [[nodiscard]] GARenderResult resize(std::uint32_t width, std::uint32_t height, float devicePixelRatio);
    // Camera/background/light come from camera; snapshot supplies only mesh draw data.
    [[nodiscard]] GARenderResult present(const ga::render::MeshFrame& snapshot, const GARenderFrameInfo& camera,
                                         GARenderShading defaultShading = GARenderShading::Unlit,
                                         const ga::render::MeshBatchPolicy& batching = {});
    [[nodiscard]] GARenderResult waitIdle(std::uint64_t timeoutMilliseconds);
    [[nodiscard]] GARenderResult stop() noexcept;
    [[nodiscard]] bool isStarted() const noexcept;
    [[nodiscard]] GARenderBatchStatistics batchStatistics() const noexcept;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
