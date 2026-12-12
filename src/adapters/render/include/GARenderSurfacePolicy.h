#pragma once

#include "GARenderTypes.h"

/**
 * @brief Binds a backend to a native presentation surface owned by the UI.
 *
 */
class GARenderSurfacePolicy
{
public:
    virtual ~GARenderSurfacePolicy() = default;

    virtual GARenderResult attachSurface(const GANativeRenderSurface& surface) = 0;
    virtual void detachSurface() noexcept = 0;
    [[nodiscard]] virtual bool hasSurface() const noexcept = 0;
    virtual GARenderResult resizeSurface(std::uint32_t width, std::uint32_t height, float devicePixelRatio) = 0;
};
