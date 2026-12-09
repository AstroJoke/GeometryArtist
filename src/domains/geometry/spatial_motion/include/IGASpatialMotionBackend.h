#pragma once
#include "GACoordinateFrames.h"
#include "IGASpatialGeometryBackend.h"

#include <optional>

struct GASpatialTranslationEndpoints
{
    ga::coordinates::Vector3 from;
    ga::coordinates::Vector3 to;
};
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
    // Scene-space grid for translation or each endpoint. Each placement edge carries its own precision.
    std::uint32_t translationDenominator = 0;
    // For ConvexTranslation only. Use either a displacement or two scene-space positions.
    // Preserve each input until the backend computes the exact difference to - from.
    std::optional<GASpatialTranslationEndpoints> translationEndpoints;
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
    virtual bool supportsTranslationEndpoints() const noexcept { return false; }
};
