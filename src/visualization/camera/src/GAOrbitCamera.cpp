#include "GAOrbitCamera.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <stdexcept>

namespace
{
constexpr double PointRadius = 1.0;
constexpr double MaximumGesture = 100.0;
constexpr double ClipPadding = 1.1;
double dot(const std::array<double, 3>& a, const std::array<double, 3>& b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
} // namespace
GAOrbitCamera::GAOrbitCamera(GAOrbitCameraPolicy p)
    : policy_(p)
{
    if (!std::isfinite(p.fitPadding) || p.fitPadding < 1 || !std::isfinite(p.radiansPerViewport) || p.radiansPerViewport <= 0 ||
        !std::isfinite(p.zoomPerStep) || p.zoomPerStep <= 0 || !std::isfinite(p.minimumZoom) || p.minimumZoom <= 0 ||
        p.minimumZoom > 1 || !std::isfinite(p.maximumZoom) || p.maximumZoom < 1 || !std::isfinite(p.maximumPitch) ||
        p.maximumPitch <= 0 || p.maximumPitch >= std::numbers::pi / 2)
        throw std::invalid_argument("Invalid orbit camera policy");
    pitch_ = std::min(pitch_, p.maximumPitch);
}
bool GAOrbitCamera::setBounds(const Vector& min, const Vector& max, bool reset)
{
    Vector center{}, half{};
    for (std::size_t axis = 0; axis < center.size(); ++axis)
    {
        if (!std::isfinite(min[axis]) || !std::isfinite(max[axis]) || min[axis] > max[axis])
            return false;
        center[axis] = std::midpoint(min[axis], max[axis]);
        half[axis] = max[axis] / 2 - min[axis] / 2;
    }
    const double length = std::hypot(half[0], half[1], half[2]);
    const double radius = length > 0 ? length : PointRadius;
    // Reject overflow before touching state.
    if (!std::isfinite(radius * policy_.fitPadding * policy_.maximumZoom * ClipPadding))
        return false;
    sceneCenter_ = center;
    sceneRadius_ = radius;
    if (!ready_ || reset)
        fit();
    ready_ = true;
    return true;
}
void GAOrbitCamera::fit()
{
    pivot_ = sceneCenter_;
    fitRadius_ = sceneRadius_ * policy_.fitPadding;
    zoom_ = 1;
}
std::array<GAOrbitCamera::Vector, 3> GAOrbitCamera::basis() const
{
    const double sy = std::sin(yaw_), cy = std::cos(yaw_), sp = std::sin(pitch_), cp = std::cos(pitch_);
    return {Vector{-sy, cy, 0}, Vector{-sp * cy, -sp * sy, cp}, Vector{cp * cy, cp * sy, sp}};
}
GAViewStatus GAOrbitCamera::execute(const GAViewCommand& command)
{
    if (!std::isfinite(command.x) || !std::isfinite(command.y) || !std::isfinite(command.value))
        return GAViewStatus::InvalidArgument;
    if (!ready_)
        return GAViewStatus::NotInitialized;
    const double x = std::clamp(command.x, -MaximumGesture, MaximumGesture);
    const double y = std::clamp(command.y, -MaximumGesture, MaximumGesture);
    switch (command.type)
    {
    case GAViewCommandType::FitAll:
        fit();
        break;
    case GAViewCommandType::Orbit:
    {
        const double yaw = yaw_ - x * policy_.radiansPerViewport;
        const double pitch = pitch_ + y * policy_.radiansPerViewport;
        if (!std::isfinite(yaw) || !std::isfinite(pitch))
            return GAViewStatus::InvalidArgument;
        yaw_ = std::remainder(yaw, 2 * std::numbers::pi);
        pitch_ = std::clamp(pitch, -policy_.maximumPitch, policy_.maximumPitch);
        break;
    }
    case GAViewCommandType::Pan:
    {
        const auto axes = basis();
        Vector next = pivot_;
        const double scale = 2 * fitRadius_ * zoom_;
        for (std::size_t axis = 0; axis < next.size(); ++axis)
        {
            next[axis] += scale * (-x * axes[0][axis] + y * axes[1][axis]);
            if (!std::isfinite(next[axis]))
                return GAViewStatus::InvalidArgument;
        }
        pivot_ = next;
        break;
    }
    case GAViewCommandType::Zoom:
    {
        const double logZoom =
            std::log(zoom_) - std::clamp(command.value, -MaximumGesture, MaximumGesture) * policy_.zoomPerStep;
        zoom_ = std::exp(std::clamp(logZoom, std::log(policy_.minimumZoom), std::log(policy_.maximumZoom)));
        break;
    }
    default:
        return GAViewStatus::Unsupported;
    }
    return GAViewStatus::Success;
}
std::optional<std::array<double, 16>> GAOrbitCamera::viewProjection(const GAViewportExtent& extent) const
{
    if (!ready_ || extent.width == 0 || extent.height == 0 || !std::isfinite(extent.devicePixelRatio) ||
        extent.devicePixelRatio <= 0)
        return {};
    const auto axes = basis();
    const double aspect = double(extent.width) / extent.height;
    const double radius = fitRadius_ * zoom_;
    const double horizontal = radius * std::max(1.0, aspect), vertical = radius / std::min(1.0, aspect);
    Vector offset{};
    for (std::size_t i = 0; i < offset.size(); ++i)
        offset[i] = sceneCenter_[i] - pivot_[i];
    const double depth = (sceneRadius_ + std::abs(dot(axes[2], offset))) * ClipPadding;
    if (!std::isfinite(horizontal) || !std::isfinite(vertical) || !std::isfinite(depth) || horizontal <= 0 || vertical <= 0 || depth <= 0)
        return {};
    std::array<double, 16> matrix{};
    const double divisors[] = {horizontal, vertical, -depth};
    for (std::size_t row = 0; row < axes.size(); ++row)
    {
        for (std::size_t column = 0; column < axes[row].size(); ++column)
            matrix[column * 4 + row] = axes[row][column] / divisors[row];
        matrix[12 + row] = -dot(axes[row], pivot_) / divisors[row];
    }
    matrix[15] = 1;
    if (!std::all_of(matrix.begin(), matrix.end(), [](double value) { return std::isfinite(value); }))
        return {};
    return matrix;
}
bool GAOrbitCamera::hasBounds() const noexcept
{
    return ready_;
}
