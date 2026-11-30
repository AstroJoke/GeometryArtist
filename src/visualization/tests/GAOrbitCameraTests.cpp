#include "GAOrbitCamera.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace
{
void check(bool ok, const char* text)
{
    if (!ok)
        throw std::runtime_error(text);
}
using Matrix = std::array<double, 16>;
using Point = std::array<double, 3>;
void contained(const Matrix& m, const Point& min, const Point& max)
{
    for (unsigned corner = 0; corner < 8; ++corner)
        for (unsigned row = 0; row < 3; ++row)
        {
            double projected = m[12 + row];
            for (unsigned axis = 0; axis < 3; ++axis)
                projected += m[axis * 4 + row] * ((corner & (1u << axis)) ? max[axis] : min[axis]);
            check(std::abs(projected) <= 1.0 + 1e-12, "Fit clipped a bounds corner");
        }
}
void run()
{
    GAOrbitCamera camera;
    const GAViewportExtent wide{1200, 500, 1}, tall{500, 1200, 2};
    check(!camera.viewProjection(wide), "Empty camera produced a matrix");
    check(camera.execute({GAViewCommandType::FitAll}) == GAViewStatus::NotInitialized, "Missing bounds accepted");
    const Point min{-3, -2, 1}, max{5, 6, 9};
    check(camera.setBounds(min, max), "Bounds rejected");
    for (unsigned i = 0; i < 20; ++i)
    {
        contained(*camera.viewProjection(wide), min, max);
        contained(*camera.viewProjection(tall), min, max);
        check(camera.execute({GAViewCommandType::Orbit, 0.15, 0.12}) == GAViewStatus::Success, "Orbit failed");
    }
    check(camera.execute({GAViewCommandType::Pan, .1, -.2}) == GAViewStatus::Success, "Pan failed");
    check(camera.execute({GAViewCommandType::Zoom, 0, 0, 2}) == GAViewStatus::Success, "Zoom failed");
    const auto changed = *camera.viewProjection(wide);
    check(camera.setBounds(min, max), "Repeated bounds rejected");
    check(*camera.viewProjection(wide) == changed, "Geometry publication reset view");
    check(camera.setBounds({0, 0, 2}, {2, 2, 3}), "Cut bounds rejected");
    const auto cut = *camera.viewProjection(wide);
    for (unsigned column = 0; column < 4; ++column)
        for (unsigned row = 0; row < 2; ++row)
            check(cut[4 * column + row] == changed[4 * column + row], "Cut changed screen-space camera");
    check(camera.execute({GAViewCommandType::FitAll}) == GAViewStatus::Success, "Fit command failed");
    contained(*camera.viewProjection(wide), {0, 0, 2}, {2, 2, 3});
    const auto beforeInvalid = camera.viewProjection(wide);
    check(!camera.setBounds({1, 0, 0}, {0, 1, 1}), "Inverted bounds accepted");
    check(!camera.setBounds({0, 0, 0}, {std::numeric_limits<double>::infinity(), 1, 1}), "Infinite bounds accepted");
    check(camera.execute({GAViewCommandType::Orbit, std::numeric_limits<double>::quiet_NaN()}) ==
              GAViewStatus::InvalidArgument,
          "NaN accepted");
    check(camera.execute({GAViewCommandType::SetCamera}) == GAViewStatus::Unsupported, "Unsupported command accepted");
    check(camera.viewProjection(wide) == beforeInvalid, "Invalid command changed state");
    check(!camera.viewProjection({0, 1, 1}), "Zero viewport accepted");
    check(!camera.viewProjection({1, 1, -1}), "Invalid pixel ratio accepted");
    for (double step : {1e100, -1e100})
    {
        for (unsigned i = 0; i < 100; ++i)
            (void)camera.execute({GAViewCommandType::Zoom, 0, 0, step});
        const auto m = camera.viewProjection(wide);
        check(m.has_value(), "Repeated extreme zoom invalidated matrix");
        for (auto value : *m)
            check(std::isfinite(value), "Zoom overflow");
    }
    check(camera.setBounds({1, 1, 1}, {1, 1, 1}, true), "Point fit failed");
    contained(*camera.viewProjection(wide), {1, 1, 1}, {1, 1, 1});
    GAOrbitCameraPolicy invalid;
    invalid.minimumZoom = 0;
    bool rejected = false;
    try
    {
        GAOrbitCamera bad(invalid);
    }
    catch (const std::invalid_argument&)
    {
        rejected = true;
    }
    check(rejected, "Invalid policy accepted");
    // Normalized deltas and aspect ratio are independent of DPI.
    check(camera.viewProjection({400, 300, 1}) == camera.viewProjection({400, 300, 2}), "DPI scaled camera twice");
}
} // namespace
int main()
{
    try
    {
        run();
        std::cout << "Orbit camera tests passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
