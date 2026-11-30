#pragma once
#include "IGASpatialMotionBackend.h"

// Captures a value request, never a live FrameGraph. The domain cancels/replaces commands after frame changes.
class GASpatialMotionPreparation : public IGASpatialOperandPreparation
{
public:
    GASpatialMotionPreparation(std::shared_ptr<const IGASpatialMotionBackend> backend, GASpatialMotionRequest request);
    std::optional<ga::spatial_scene::Bounds> bounds() const noexcept override;
    GASpatialGeometryResult prepare() const override;

private:
    std::shared_ptr<const IGASpatialMotionBackend> backend_;
    GASpatialMotionRequest request_;
    std::optional<ga::spatial_scene::Bounds> bounds_;
};
