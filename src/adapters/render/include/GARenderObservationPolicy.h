#pragma once

#include "GARenderTypes.h"

class GARenderObservationPolicy
{
public:
    virtual ~GARenderObservationPolicy() = default;

    virtual void setObserver(GARenderObserver observer, void* userData) noexcept = 0;
    virtual void clearObserver() noexcept = 0;
};
