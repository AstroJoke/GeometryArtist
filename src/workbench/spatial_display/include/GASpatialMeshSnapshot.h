#pragma once

#include "GAMeshDataObject.h"
#include "IGASpatialMotionBackend.h"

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
    GASpatialMeshSnapshot withPlacement(std::shared_ptr<const IGASpatialMotionBackend> backend,
                                        ga::coordinates::FrameTransformSnapshot placement) const;
    [[nodiscard]] std::unique_ptr<GAMeshDataObject> build(GASpatialMeshSnapshotPolicy policy = {}) const;
    [[nodiscard]] GASpatialGeometryResult unite(const IGASpatialGeometryBackend& backend) const;
    [[nodiscard]] std::uint64_t revision() const noexcept
    {
        return revision_;
    }
    [[nodiscard]] std::size_t bodyCount() const noexcept
    {
        return bodies_.size();
    }

private:
    GASpatialGeometryResult place(GASpatialGeometry geometry) const;
    std::shared_ptr<const IGASpatialMotionBackend> placementBackend_;
    ga::coordinates::FrameTransformSnapshot placement_;
    std::uint64_t revision_ = 0;
    std::vector<GASpatialGeometry> bodies_;
};
