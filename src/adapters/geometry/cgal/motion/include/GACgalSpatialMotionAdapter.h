#pragma once
#include "IGASpatialMotionBackend.h"
class GACgalSpatialMotionAdapter : public IGASpatialMotionBackend
{
public:
    bool supportsOutputFrame() const noexcept override { return true; }
    std::optional<ga::spatial_scene::Bounds> enclose(const GASpatialMotionRequest& request) const override;
    GASpatialGeometryResult prepare(const GASpatialMotionRequest& request) const override;
};
