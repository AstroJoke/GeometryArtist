#pragma once
#include <cstddef>
#include <cstdint>
struct GARandomDemoSettings
{
    static constexpr std::size_t MaximumPoses = 16384;
    static constexpr unsigned MaximumPartitionDepth = 3;
    std::uint32_t seed = 42;
    std::size_t poses = 64;
    unsigned partitionDepth = 1;
    double translationStep = .04, translationLimit = .65, rotationDegrees = 15;
};
