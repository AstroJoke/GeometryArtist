#pragma once
#include "IGASpatialMotionBackend.h"

// Original native source and its absolute endpoint in scene coordinates.
class GASpatialOperandSnapshot
{
public:
    GASpatialOperandSnapshot(GASpatialGeometry source, ga::coordinates::FrameTransformSnapshot placement = {},
                             ga::coordinates::Vector3 displacement = {});
    [[nodiscard]] GASpatialGeometryResult prepare(const IGASpatialMotionBackend& backend) const;
    [[nodiscard]] GASpatialMotionRequest request() const
    {
        return endpoint_;
    }

private:
    GASpatialMotionRequest endpoint_;
};
