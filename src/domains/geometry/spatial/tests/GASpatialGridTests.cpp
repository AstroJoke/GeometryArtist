#include "GASpatialGrid.h"
#include "GASpatialHalfspaceFilter.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>

using namespace ga::spatial_scene;
void require(bool condition)
{
    if (!condition)
        throw std::runtime_error("Spatial scene test failed");
}
int main()
{
    try
    {
        const ConservativeHalfspace plane{{{{1, 1}, {1, 1}, {0, 0}}}, {-2, -2}};
        const std::array planes{plane};
        require(outsideConvexHalfspaces({{1.5, 1.5, 0}, {2, 2, 1}}, planes));
        require(!outsideConvexHalfspaces({{1, 1, 0}, {2, 2, 1}}, planes));
        require(!outsideConvexHalfspaces({{0, 0, 0}, {2, 2, 1}}, planes));
        auto uncertain = plane;
        uncertain.offset = {-10, 10};
        require(!outsideConvexHalfspaces({{1.5, 1.5, 0}, {2, 2, 1}}, std::span(&uncertain, 1)));
        auto invalid = plane;
        invalid.normal[0] = {NAN, NAN};
        require(!outsideConvexHalfspaces({{1.5, 1.5, 0}, {2, 2, 1}}, std::span(&invalid, 1)));
        auto overflow = plane;
        overflow.normal[0] = {1e308, 1e308};
        require(!outsideConvexHalfspaces({{2, 2, 0}, {3, 3, 1}}, std::span(&overflow, 1)));
        ConservativeHalfspace largeOffset;
        largeOffset.offset = {1.5e308, 1.5e308};
        largeOffset.normal[0] = {1e308, 1e308};
        require(!outsideConvexHalfspaces({{1, 0, 0}, {1, 1, 1}}, std::span(&largeOffset, 1)));
        const double next = std::nextafter(1.0, 2.0);
        // A one-ULP separation may be uncertain; never reject the touching box.
        require(!outsideConvexHalfspaces({{1, 1, 0}, {next, next, 1}}, planes));
        // Integer oracle: any reported separation must also hold for exact small integers.
        std::mt19937 filterRandom(314159);
        for (int test = 0; test < 2000; ++test)
        {
            ConservativeHalfspace candidate;
            Bounds box;
            long long minimum = int(filterRandom() % 21) - 10;
            const double offset = double(minimum);
            candidate.offset = {offset - 0.25, offset + 0.25};
            for (int axis = 0; axis < topology::kAxisCount; ++axis)
            {
                const int coefficient = int(filterRandom() % 21) - 10;
                const int low = int(filterRandom() % 21) - 10;
                const int high = low + 1 + int(filterRandom() % 10);
                box.min[axis] = low;
                box.max[axis] = high;
                candidate.normal[axis] = {coefficient - 0.25, coefficient + 0.25};
                minimum += coefficient * (coefficient >= 0 ? low : high);
            }
            if (outsideConvexHalfspaces(box, std::span(&candidate, 1)))
                require(minimum > 0);
        }
        std::cout << "Conservative halfspace tests passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
