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

std::unique_ptr<GAMeshDataObject> GASpatialOperandSnapshot::buildExportMesh(const IGASpatialMotionBackend& motion,
                                                                           const IGASpatialGeometryBackend& validator,
                                                                           GASpatialMeshSnapshotPolicy policy) const
{
    auto placed = prepare(motion);
    if (placed.status != GAGeometryStatus::Success || !placed.geometry)
        throw std::runtime_error(placed.message.empty() ? "Operand placement failed" : placed.message);
    auto mesh = GASpatialMeshSnapshot::fromGeometry(std::move(placed.geometry)).build(policy);
    // Conversion to OFF coordinates can collapse an otherwise valid exact solid.
    auto checked = validator.importGeometry(*mesh);
    if (checked.status != GAGeometryStatus::Success || !checked.geometry || !checked.geometry->bounds())
        throw std::runtime_error("Operand is not a valid solid at export precision. " + checked.message);
    return mesh;
}
