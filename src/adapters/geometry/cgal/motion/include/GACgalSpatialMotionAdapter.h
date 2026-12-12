#pragma once
#include "IGASpatialMotionBackend.h"
class GACgalSpatialMotionAdapter : public IGASpatialMotionBackend
{
public:
    bool supportsInputPrecision() const noexcept override { return true; }
    bool supportsOutputFrame() const noexcept override { return true; }
    bool supportsTranslationEndpoints() const noexcept override { return true; }
    std::optional<ga::spatial_scene::Bounds> enclose(const GASpatialMotionRequest& request) const override;
    GASpatialGeometryResult prepare(const GASpatialMotionRequest& request) const override;
};
