#pragma once
#include "IGASpatialMotionBackend.h"
#include "GASpatialMeshSnapshot.h"

// Original native source and its absolute endpoint in scene coordinates.
class GASpatialOperandSnapshot
{
public:
    GASpatialOperandSnapshot(GASpatialGeometry source, ga::coordinates::FrameTransformSnapshot placement = {},
                             ga::coordinates::Vector3 displacement = {}, std::uint32_t translationDenominator = 0);
    [[nodiscard]] GASpatialGeometryResult prepare(const IGASpatialMotionBackend& backend) const;
    [[nodiscard]] std::unique_ptr<GAMeshDataObject> buildExportMesh(const IGASpatialMotionBackend& motion,
                                                                    const IGASpatialGeometryBackend& validator,
                                                                    GASpatialMeshSnapshotPolicy policy = {}) const;
    [[nodiscard]] GASpatialMotionRequest request() const
    {
        return endpoint_;
    }

private:
    GASpatialMotionRequest endpoint_;
};
