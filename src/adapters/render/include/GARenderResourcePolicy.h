#pragma once

#include "GARenderTypes.h"

/**
 * @brief Manages backend-owned GPU resources independently of scene data.
 *
 * createMesh() uploads borrowed CPU buffers and returns a backend-local handle.
 * destroyMesh() releases only the render resource; it never removes GA data.
 *
 */
class GARenderResourcePolicy
{
public:
    virtual ~GARenderResourcePolicy() = default;

    [[nodiscard]] virtual GARenderHandle createMesh(const GAMeshBufferView& mesh) = 0;
    virtual GARenderResult updateMesh(GARenderHandle mesh, const GAMeshBufferView& data) = 0;
    virtual void destroyMesh(GARenderHandle mesh) noexcept = 0;
    [[nodiscard]] virtual bool isMeshValid(GARenderHandle mesh) const noexcept = 0;

    virtual void releaseUnusedResources() = 0;
};
