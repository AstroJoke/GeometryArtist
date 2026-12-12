#include "GASpatialMotionPreparation.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

GASpatialMotionPreparation::GASpatialMotionPreparation(std::shared_ptr<const IGASpatialMotionBackend> backend,
                                                       GASpatialMotionRequest request)
    : backend_(std::move(backend))
    , request_(std::move(request))
{
    if (!backend_ || !request_.source)
        throw std::invalid_argument("Missing motion backend or geometry");
    if (!request_.outputFromScene.steps.empty() && !backend_->supportsOutputFrame())
        throw std::invalid_argument("Motion backend does not support an output coordinate frame");
    const auto usesPrecision = [](const ga::coordinates::FrameTransformSnapshot& path)
    {
        return std::any_of(path.steps.begin(), path.steps.end(), [](const auto& step)
        {
            return step.precision != ga::coordinates::PoseInputPrecision{};
        });
    };
    if (!backend_->supportsInputPrecision() &&
        (request_.translationDenominator || usesPrecision(request_.localToScene) || usesPrecision(request_.outputFromScene)))
        throw std::invalid_argument("Motion backend cannot honor input precision");
    const auto& t = request_.translation;
    if (!std::isfinite(t.x) || !std::isfinite(t.y) || !std::isfinite(t.z))
        throw std::invalid_argument("Motion displacement must be finite");
    if (request_.operation != GASpatialMotionOperation::Placement &&
        request_.operation != GASpatialMotionOperation::ConvexTranslation)
        throw std::invalid_argument("Unknown motion operation");
    if (request_.operation == GASpatialMotionOperation::Placement && (t.x != 0 || t.y != 0 || t.z != 0))
        throw std::invalid_argument("Placement cannot silently ignore displacement");
    if (request_.translationEndpoints)
    {
        if (!backend_->supportsTranslationEndpoints())
            throw std::invalid_argument("Motion backend cannot preserve translation endpoints");
        if (request_.operation != GASpatialMotionOperation::ConvexTranslation || t.x != 0 || t.y != 0 || t.z != 0)
            throw std::invalid_argument("Endpoint sweep requires ConvexTranslation and zero displacement");
        for (const auto& endpoint : {request_.translationEndpoints->from, request_.translationEndpoints->to})
            if (!std::isfinite(endpoint.x) || !std::isfinite(endpoint.y) || !std::isfinite(endpoint.z))
                throw std::invalid_argument("Non-finite translation endpoint");
    }
    bounds_ = backend_->enclose(request_);
    if (bounds_ && !bounds_->valid())
        throw std::invalid_argument("Invalid motion enclosure");
}
std::optional<ga::spatial_scene::Bounds> GASpatialMotionPreparation::bounds() const noexcept
{
    return bounds_;
}
GASpatialGeometryResult GASpatialMotionPreparation::prepare() const
{
    return backend_->prepare(request_);
}
