#pragma once

#include "GAMeshDataObject.h"
#include "IGASpatialMotionBackend.h"
#include "IGAMeshInputRepairer.h"

#include <vector>

class GASpatialBooleanSession;
struct GASpatialMeshSnapshotPolicy
{
    std::size_t maximumVertices = 10'000'000;
    std::size_t maximumIndices = 30'000'000;
};

// Convert a placed native solid to export precision and verify the resulting mesh.
[[nodiscard]] std::unique_ptr<GAMeshDataObject> gaBuildSpatialSolidExport(GASpatialGeometry geometry,
    const IGASpatialGeometryBackend& validator, GASpatialMeshSnapshotPolicy policy = {},
    const IGAMeshInputRepairer* repairer = nullptr, const GAMeshInputRepairOptions& options = {});

// The owner captures immutable bodies and a worker builds the requested mesh.
class GASpatialMeshSnapshot
{
public:
    static GASpatialMeshSnapshot capture(const GASpatialBooleanSession& scene);
    static GASpatialMeshSnapshot fromGeometry(GASpatialGeometry geometry);
    GASpatialMeshSnapshot withPlacement(std::shared_ptr<const IGASpatialMotionBackend> backend,
                                        ga::coordinates::FrameTransformSnapshot placement) const;
    [[nodiscard]] std::unique_ptr<GAMeshDataObject> build(GASpatialMeshSnapshotPolicy policy = {}) const;
    [[nodiscard]] std::unique_ptr<GAMeshDataObject> buildUnion(const IGASpatialGeometryBackend& backend,
        GASpatialMeshSnapshotPolicy policy = {}, const IGAMeshInputRepairer* repairer = nullptr,
        const GAMeshInputRepairOptions& options = {}) const;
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
