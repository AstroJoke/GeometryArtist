#pragma once

#include "GARenderTypes.h"

#include <cstddef>
#include <cstdint>

/**
 * @brief Explicit frame-submission lifecycle shared by graphics backends.
 *
 * A valid frame follows beginFrame(), zero or more draw() calls, then endFrame().
 */
class GARenderFramePolicy
{
public:
    virtual ~GARenderFramePolicy() = default;

    virtual GARenderResult beginFrame(const GARenderFrameInfo& frame) = 0;
    virtual GARenderResult draw(const GARenderItem* items, std::size_t count) = 0;
    virtual GARenderResult endFrame() = 0;
    virtual GARenderResult waitIdle(std::uint64_t timeoutMilliseconds) = 0;
};
