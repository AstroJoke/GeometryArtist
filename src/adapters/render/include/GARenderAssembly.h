#pragma once

#include "GARenderFramePolicy.h"
#include "GARenderObservationPolicy.h"
#include "GARenderPropertyPolicy.h"
#include "GARenderResourcePolicy.h"
#include "GARenderSurfacePolicy.h"
#include "IGAAssembly.h"

/**
 * @brief Complete replaceable contract implemented by a rendering backend.
 *
 * Policies divide discovery, surface management, resource management, frame
 * submission, and observation into focused interfaces. A viewer may depend on
 * only the policies it needs.
 *
 */
class GARenderAssembly : public IGAAssembly<GARenderPropertyPolicy, GARenderSurfacePolicy, GARenderResourcePolicy,
                                            GARenderFramePolicy, GARenderObservationPolicy>
{
public:
    ~GARenderAssembly() override = default;

protected:
    GARenderAssembly() = default;
};
