#pragma once

#include "GARenderTypes.h"

#include <cstdint>

class GARenderPropertyPolicy
{
public:
    virtual ~GARenderPropertyPolicy() = default;

    [[nodiscard]] virtual const char* rendererName() const noexcept = 0;
    [[nodiscard]] virtual std::uint32_t rendererVersion() const noexcept = 0;
    [[nodiscard]] virtual GARenderBackend backend() const noexcept = 0;
    [[nodiscard]] virtual GARenderCapability capabilities() const noexcept = 0;
    [[nodiscard]] virtual bool isBackendAvailable() const noexcept = 0;

    virtual bool setProperty(const char* name, const char* value) = 0;
    [[nodiscard]] virtual const char* property(const char* name) const noexcept = 0;
};
