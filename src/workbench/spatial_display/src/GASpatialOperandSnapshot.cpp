#include "GASpatialOperandSnapshot.h"

#include <cmath>
#include <stdexcept>
#include <utility>

GASpatialOperandSnapshot::GASpatialOperandSnapshot(GASpatialGeometry source,
                                                   ga::coordinates::FrameTransformSnapshot placement,
                                                   ga::coordinates::Vector3 displacement)
{
    if (!source || !std::isfinite(displacement.x) || !std::isfinite(displacement.y) || !std::isfinite(displacement.z))
        throw std::invalid_argument("Invalid operand snapshot");
    // Sweep displacement is expressed in scene coordinates and follows the placement.
    if (displacement.x != 0 || displacement.y != 0 || displacement.z != 0)
        placement.steps.push_back({{displacement, {}}, false});
    endpoint_.source = std::move(source);
    endpoint_.localToScene = std::move(placement);
    endpoint_.operation = GASpatialMotionOperation::Placement;
}
GASpatialGeometryResult GASpatialOperandSnapshot::prepare(const IGASpatialMotionBackend& backend) const
{
    return backend.prepare(endpoint_);
}
