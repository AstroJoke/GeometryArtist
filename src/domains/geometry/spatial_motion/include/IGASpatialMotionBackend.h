#pragma once
#include "GACoordinateFrames.h"
#include "IGASpatialGeometryBackend.h"

#include <optional>

enum class GASpatialMotionOperation
{
    Placement,
    ConvexTranslation
};
struct GASpatialMotionRequest
{
    GASpatialGeometry source;
    ga::coordinates::FrameTransformSnapshot localToScene;
    // Displacement in scene coordinates with fixed orientation.
    ga::coordinates::Vector3 translation;
    GASpatialMotionOperation operation = GASpatialMotionOperation::Placement;
    // Apply after scene-space displacement, to both endpoints and their enclosure.
    ga::coordinates::FrameTransformSnapshot outputFromScene;
    // Grid for the scene-space sweep displacement. Each placement edge carries its own precision.
    std::uint32_t translationDenominator = 0;
};
// The domain selects the operation; the backend constructs geometry without path/tool/sampling policy.
class IGASpatialMotionBackend
{
public:
    virtual ~IGASpatialMotionBackend() = default;
    virtual bool supportsInputPrecision() const noexcept { return false; }
    virtual bool supportsOutputFrame() const noexcept { return false; }
    // Use cached bounds and coordinate values only, without mesh/Nef construction.
    virtual std::optional<ga::spatial_scene::Bounds> enclose(const GASpatialMotionRequest& request) const = 0;
    virtual GASpatialGeometryResult prepare(const GASpatialMotionRequest& request) const = 0;
};
