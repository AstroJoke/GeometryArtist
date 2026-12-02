#pragma once
#include "GADataTypes.h"
#include "GAGeometryInputPrecision.h"
#include "GAGeometryTypes.h"
#include "GASpatialGrid.h"
#include "GASpatialHalfspaceFilter.h"

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

class GADataObject;
class GADataStore;

// Immutable native geometry; absent bounds mean a valid empty solid, otherwise a conservative enclosure.
class IGASpatialGeometrySnapshot
{
public:
    virtual ~IGASpatialGeometrySnapshot() = default;
    virtual std::optional<ga::spatial_scene::Bounds> bounds() const noexcept = 0;
    // Cached native face count, when the backend can supply it.
    virtual std::optional<std::size_t> boundaryFaceCount() const noexcept
    {
        return std::nullopt;
    }
    virtual GADataHandle exportGeometry(const char* name, GADataStore& destination) const = 0;
};
using GASpatialGeometry = std::shared_ptr<const IGASpatialGeometrySnapshot>;
struct GASpatialGeometryResult
{
    GAGeometryStatus status = GAGeometryStatus::Failed;
    GASpatialGeometry geometry;
    std::string message;
};

// bounds() supplies a conservative query enclosure. prepare() builds the immutable operand on the worker thread.
class IGASpatialOperandPreparation
{
public:
    virtual ~IGASpatialOperandPreparation() = default;
    virtual std::optional<ga::spatial_scene::Bounds> bounds() const noexcept = 0;
    virtual GASpatialGeometryResult prepare() const = 0;
};

// A worker belongs to one thread, borrows immutable inputs, and returns independent snapshots.
class IGASpatialBooleanWorker
{
public:
    virtual ~IGASpatialBooleanWorker() = default;
    virtual GASpatialGeometryResult difference(const GASpatialGeometry& input) = 0;
};

struct GASpatialCandidateFilterPolicy
{
    static constexpr std::size_t DefaultValidationLimit = 256;
    bool enabled = true;
    std::size_t maximumFaces = DefaultValidationLimit;
    std::size_t maximumVertices = DefaultValidationLimit;
};
class IGASpatialGeometryBackend
{
public:
    virtual ~IGASpatialGeometryBackend() = default;
    virtual GASpatialGeometryResult importGeometry(const GADataObject& source) const = 0;
    virtual GASpatialGeometryResult importGeometry(const GADataObject& source, GAGeometryInputPrecision precision) const
    {
        if (precision.coordinateDenominator != 0)
            return {GAGeometryStatus::Unsupported, {}, "Input quantization is unsupported"};
        return importGeometry(source);
    }
    virtual GASpatialGeometryResult unite(std::span<const GASpatialGeometry>) const
    {
        return {GAGeometryStatus::Unsupported, {}, "Native union is unsupported"};
    }
    // Each plane must enclose the whole operand. Empty results leave all candidates eligible.
    virtual std::vector<ga::spatial_scene::ConservativeHalfspace>
    candidateHalfspaces(const GASpatialGeometry&, const GASpatialCandidateFilterPolicy&) const
    {
        return {};
    }
    // May be called concurrently. Each worker retains its right operand for all differences in this step.
    virtual std::unique_ptr<IGASpatialBooleanWorker> createWorker(const GASpatialGeometry& operand) const = 0;
};
