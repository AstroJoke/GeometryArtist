#include "GASpatialJogSession.h"

#include <cmath>

GASpatialJogSession::GASpatialJogSession(GASpatialPreviewSession& preview)
    : preview_(preview)
{
}
bool GASpatialJogSession::bind(std::shared_ptr<const GADataObject> operand, GASpatialJogMode mode)
{
    if ((mode != GASpatialJogMode::ConvexSweep && mode != GASpatialJogMode::EndpointCut) || !operand || pending() ||
        preview_.pending() || !preview_.bounds())
        return false;
    operand_ = std::move(operand);
    nativeOperand_.reset();
    mode_ = mode;
    committed_ = {};
    revision_ = preview_.requestRevision();
    error_.clear();
    return true;
}
bool GASpatialJogSession::translate(ga::coordinates::Vector3 offset)
{
    poll();
    if (!available() || pending() || preview_.pending())
        return false;
    if (!std::isfinite(offset.x) || !std::isfinite(offset.y) || !std::isfinite(offset.z) ||
        (offset.x == 0 && offset.y == 0 && offset.z == 0))
        return false;
    auto end = committed_;
    end.translation.x += offset.x;
    end.translation.y += offset.y;
    end.translation.z += offset.z;
    if (!std::isfinite(end.translation.x) || !std::isfinite(end.translation.y) || !std::isfinite(end.translation.z))
        return false;
    GASpatialPreviewMotion request;
    request.policy.mode = GASpatialPoseSequenceMode::ExplicitOperations;
    if (mode_ == GASpatialJogMode::EndpointCut)
        request.operations.push_back({end, GASpatialMotionOperation::Placement, {}});
    else
        request.operations.push_back({committed_, GASpatialMotionOperation::ConvexTranslation, offset});
    const bool accepted = nativeOperand_ ? preview_.runNativePoses(nativeOperand_, std::move(request))
                                         : preview_.runPoses(operand_, std::move(request));
    if (!accepted)
        return false;
    revision_ = preview_.requestRevision();
    proposed_ = end;
    return true;
}
void GASpatialJogSession::poll()
{
    if (!operand_)
        return;
    if (revision_ != preview_.requestRevision())
    {
        operand_.reset();
        nativeOperand_.reset();
        proposed_.reset();
        error_ = "Preview changed outside incremental motion; bind an operand again.";
        return;
    }
    if (!proposed_ || preview_.pending())
        return;
    const auto state = preview_.poseState();
    // A cut published before cancellation still advances the pose.
    if (state.published == 1)
    {
        committed_ = *proposed_;
        if (const auto snapshot = preview_.captureOperand())
            nativeOperand_ = snapshot->request().source;
    }
    else if (state.status != GASpatialPreviewPoseStatus::Cancelled)
    {
        error_ = state.message.empty() ? preview_.error() : state.message;
        if (error_.empty())
            error_ = "Incremental translation was not published.";
        operand_.reset();
        nativeOperand_.reset();
    }
    if (!state.displayError.empty())
    {
        error_ = state.displayError;
        operand_.reset();
        nativeOperand_.reset();
    }
    proposed_.reset();
}
bool GASpatialJogSession::available() const noexcept
{
    return bool(operand_);
}
bool GASpatialJogSession::pending() const noexcept
{
    return proposed_.has_value();
}
ga::coordinates::RigidPose GASpatialJogSession::pose() const noexcept
{
    return committed_;
}
const std::string& GASpatialJogSession::error() const noexcept
{
    return error_;
}
