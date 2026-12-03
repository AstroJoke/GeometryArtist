#pragma once
#include "GAGeometryTypes.h"
#include "GAMeshDataObject.h"

#include <memory>
#include <string>

struct GAMeshInputRepairOptions
{
    bool mergeCoincidentVertices = true;
    bool removeDegenerateTriangles = true;
    bool removeDuplicateTriangles = true;
    bool orientSolid = true;
    bool fillHoles = false; // Explicit geometry addition, never implicit import policy.
    std::size_t maximumHoleEdges = 16;
    std::size_t maximumHoles = 8;
    std::size_t maximumVertices = 1'000'000;
    std::size_t maximumTriangles = 2'000'000;
    // Explicit exact-coplanar remeshing, off in the ordinary import/Boolean path.
    bool remeshPlanarPatches = false;
    // Explicit topology policies; never infer permission from a failed import/export.
    bool splitNonManifoldVertices = false;
    bool stitchBorders = false;
    // Reconstructing intersecting patches can change the shape.
    static constexpr std::size_t DefaultSelfIntersectionIterations = 7;
    static constexpr std::size_t MaximumSelfIntersectionIterations = 64;
    bool repairSelfIntersections = false;
    std::size_t maximumSelfIntersectionIterations = DefaultSelfIntersectionIterations;
};
struct GAMeshInputRepairReport
{
    std::size_t inputVertices = 0, inputTriangles = 0, outputVertices = 0, outputTriangles = 0;
    std::size_t mergedVertices = 0, removedDegenerateTriangles = 0, removedDuplicateTriangles = 0;
    std::size_t removedIsolatedVertices = 0, filledHoles = 0, addedTriangles = 0;
    std::size_t planarInputTriangles = 0, planarOutputTriangles = 0;
    bool planarRemeshed = false;
    std::size_t splitVertices = 0, stitchedBorderPairs = 0;
    bool selfIntersectionRepairAttempted = false;
    // Algorithm return value only; overall success still requires strict output validation.
    bool selfIntersectionAlgorithmSucceeded = false;
    std::size_t selfIntersectionIterations = 0;
    std::size_t selfIntersectionInputTriangles = 0, selfIntersectionOutputTriangles = 0;
};
struct GAMeshInputRepairResult
{
    GAGeometryStatus status = GAGeometryStatus::Failed;
    std::unique_ptr<GAMeshDataObject> mesh;
    GAMeshInputRepairReport report;
    std::string message;
};
// Borrow immutable input, return a new closed solid mesh and owned diagnostics. Failure returns no mesh.
// This pre-import port does not mutate native handles or implement rollback or precision reduction.
class IGAMeshInputRepairer
{
public:
    virtual ~IGAMeshInputRepairer() = default;
    virtual GAMeshInputRepairResult repair(const GADataObject& input,
                                           const GAMeshInputRepairOptions& options = {}) const = 0;
};
