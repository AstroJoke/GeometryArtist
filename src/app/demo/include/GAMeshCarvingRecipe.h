#pragma once
#include "GASpatialPreviewSession.h"

#include <cstdint>
#include <filesystem>
#include <stop_token>

// Target and carving policy belong to the application demo; output neutral meshes and explicit operations.
enum class GACarvingOrientation
{
    FixedZ,
    ThreeAxes
};
struct GAMeshCarvingPolicy
{
    static constexpr std::uint32_t DefaultCoordinateDenominator = 1'000'000;
    static constexpr std::uint32_t DefaultQuaternionDenominator = 1'000'000'000;
    GACarvingOrientation orientation = GACarvingOrientation::ThreeAxes;
    bool cutDuringReorientation = true;
    double maximumRotationStepDegrees = 5;
    double toolRadius = .09, toolHeight = .12, lateralPitch = .11, layerPitch = .10;
    unsigned toolSegments = 16, maximumSweepRefinements = 4;
    std::size_t maximumGridPoints = 100000, maximumOperations = 100000;
    GAGeometryInputPrecision stockPrecision{DefaultCoordinateDenominator};
    GAGeometryInputPrecision sourcePrecision{DefaultCoordinateDenominator};
    ga::coordinates::PoseInputPrecision posePrecision{DefaultCoordinateDenominator, DefaultQuaternionDenominator};
};
struct GAMeshCarvingStatistics
{
    std::size_t testedPositions = 0, targetFaces = 0, translationSweeps = 0, rejectedSweeps = 0;
    std::size_t rotationCuts = 0, nonCuttingTurns = 0;
    double protectionRadius = 0, planningMilliseconds = 0;
};
struct GAMeshCarvingRecipe
{
    std::shared_ptr<const GADataObject> stock, operand;
    GASpatialPreviewMotion motion;
    GAMeshCarvingStatistics statistics;
    bool cancelled = false;
    GAGeometryInputPrecision stockPrecision;
};
GAMeshCarvingPolicy gaBunnyDetailPolicy(unsigned detail);
GAMeshCarvingRecipe gaMeshCarvingRecipe(const std::filesystem::path& target, GAMeshCarvingPolicy policy = {},
                                        std::stop_token cancellation = {});
