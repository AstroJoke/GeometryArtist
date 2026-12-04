#pragma once
#include <cstddef>

// Last successful resource preparation, not GPU timing or completed scanout.
struct GARenderBatchStatistics
{
    std::size_t sourceDraws = 0;
    std::size_t drawItems = 0;
    std::size_t batchPages = 0;
    std::size_t rebuiltPages = 0;
    std::size_t uploadedMeshes = 0;
};
