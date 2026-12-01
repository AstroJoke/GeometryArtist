#pragma once

#include "GAViewTypes.h"

#include <array>
#include <optional>

struct GAOrbitCameraPolicy
{
    double fitPadding = 1.1;
    double radiansPerViewport = 3.14159265358979323846;
    double zoomPerStep = 0.15;
    double minimumZoom = 1e-4;
    double maximumZoom = 1e4;
    double maximumPitch = 1.5533430342749532; // 89 degrees
};

// Presentation-only camera. Orbit/Pan x/y use drag pixels divided by the shorter viewport side;
// Zoom.value uses wheel steps. Column-major matrix, column vectors, OpenGL [-1,1] depth; backend corrects clipping.
class GAOrbitCamera
{
public:
    explicit GAOrbitCamera(GAOrbitCameraPolicy policy = {});
    // A bounds update preserves the view unless fit=true or this is the first valid bounds.
    [[nodiscard]] bool setBounds(const std::array<double, 3>& min, const std::array<double, 3>& max, bool fit = false);
    [[nodiscard]] GAViewStatus execute(const GAViewCommand& command);
    [[nodiscard]] std::optional<std::array<double, 16>> viewProjection(const GAViewportExtent& extent) const;
    [[nodiscard]] bool hasBounds() const noexcept;

private:
    using Vector = std::array<double, 3>;
    GAOrbitCameraPolicy policy_;
    Vector sceneCenter_{}, pivot_{};
    double sceneRadius_ = 1, fitRadius_ = 1, zoom_ = 1;
    double yaw_ = 0.7853981633974483, pitch_ = 0.6154797086703874; // Isometric
    bool ready_ = false;
    [[nodiscard]] std::array<Vector, 3> basis() const;
    void fit();
};
