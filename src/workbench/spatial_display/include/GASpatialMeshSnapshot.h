#pragma once

#include "GAMeshDataObject.h"
#include "IGASpatialGeometryBackend.h"

#include <vector>

class GASpatialBooleanSession;
struct GASpatialMeshSnapshotPolicy
{
    std::size_t maximumVertices = 10'000'000;
    std::size_t maximumIndices = 30'000'000;
};

// The owner captures immutable bodies. A worker exports their double-precision triangles,
// retaining each partition's vertices and internal faces.
class GASpatialMeshSnapshot
{
public:
    static GASpatialMeshSnapshot capture(const GASpatialBooleanSession& scene);
    static GASpatialMeshSnapshot fromGeometry(GASpatialGeometry geometry);
    [[nodiscard]] std::unique_ptr<GAMeshDataObject> build(GASpatialMeshSnapshotPolicy policy = {}) const;
    [[nodiscard]] std::uint64_t revision() const noexcept
    {
        return revision_;
    }
    [[nodiscard]] std::size_t bodyCount() const noexcept
    {
        return bodies_.size();
    }

private:
    std::uint64_t revision_ = 0;
    std::vector<GASpatialGeometry> bodies_;
};
