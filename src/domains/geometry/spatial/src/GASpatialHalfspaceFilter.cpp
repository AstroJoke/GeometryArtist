#include "GASpatialHalfspaceFilter.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ga::spatial_scene
{
namespace
{
bool valid(CoefficientInterval v) noexcept
{
    return std::isfinite(v.lower) && std::isfinite(v.upper) && v.lower <= v.upper;
}
double downward(double value) noexcept
{
    return std::nextafter(value, -std::numeric_limits<double>::infinity());
}
} // namespace
bool outsideConvexHalfspaces(const Bounds& bounds, std::span<const ConservativeHalfspace> planes) noexcept
{
    if (!bounds.valid())
        return false;
    for (const auto& plane : planes)
    {
        if (!valid(plane.offset))
            continue;
        double lower = plane.offset.lower;
        bool certain = true;
        for (int axis = 0; axis < topology::kAxisCount; ++axis)
        {
            const auto coefficient = plane.normal[axis];
            if (!valid(coefficient))
            {
                certain = false;
                break;
            }
            const std::array products{coefficient.lower * bounds.min[axis], coefficient.lower * bounds.max[axis],
                                      coefficient.upper * bounds.min[axis], coefficient.upper * bounds.max[axis]};
            if (!std::all_of(products.begin(), products.end(),
                             [](double x)
                             {
                                 return std::isfinite(x);
                             }))
            {
                certain = false;
                break;
            }
            // Expand each product/sum downward by one ULP; fast-math is forbidden.
            const double product = downward(*std::min_element(products.begin(), products.end()));
            const double sum = lower + product;
            if (!std::isfinite(sum))
            {
                certain = false;
                break;
            }
            lower = downward(sum);
        }
        if (certain && lower > 0)
            return true;
    }
    return false;
}
} // namespace ga::spatial_scene
