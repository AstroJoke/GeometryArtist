#pragma once

#include "GAMeshFrame.h"
#include "GARenderBatchStatistics.h"
#include "GARenderResourcePolicy.h"

#include <memory>
#include <span>

// Maps immutable display snapshots to one borrowed backend's resources.
// The backend must outlive the bridge. Synchronize/destruct on its resource-owning thread.
class GARenderMeshBridge final
{
public:
    explicit GARenderMeshBridge(GARenderResourcePolicy& resources);
    ~GARenderMeshBridge();
    GARenderMeshBridge(const GARenderMeshBridge&) = delete;
    GARenderMeshBridge& operator=(const GARenderMeshBridge&) = delete;

    // Only meshes/model/color/IDs; camera, surface and frame submission stay with the caller.
    // Failure retains previous resources/items; success retires obsolete resources. IDs are bridge-local.
    // showNormals adds local-space lines sharing model/color/ID; normalColors selects explicit world-normal
    // shading.
    // defaultShading is host policy; per-draw normalColors overrides it.
    [[nodiscard]] GARenderResult synchronize(const ga::render::MeshFrame& frame,
                                             GARenderShading defaultShading = GARenderShading::Unlit,
                                             const ga::render::MeshBatchPolicy& batching = {});
    [[nodiscard]] std::span<const GARenderItem> items() const noexcept;
    [[nodiscard]] GARenderBatchStatistics batchStatistics() const noexcept;
    // Batched items use objectId=0. Ordered member IDs are bridge-local; no per-triangle picking is provided.
    // The span expires on successful synchronize/clear; failure preserves it.
    [[nodiscard]] std::span<const std::uint64_t> batchMembers(GARenderHandle mesh) const noexcept;
    void clear() noexcept;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
