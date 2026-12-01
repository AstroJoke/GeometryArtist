#pragma once
#include <GAMeshFrame.h>
#include <map>
#include <span>

namespace ga::render::detail
{
struct VertexRange
{
    std::size_t offset = 0, count = 0;
};
struct BatchSlot
{
    std::size_t offset = 0, capacity = 0;
    std::shared_ptr<const MeshGeometry> geometry;
};
struct BatchPage
{
    std::map<std::uint64_t, BatchSlot> memberRanges;
    std::vector<MeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<std::uint64_t> order;
    std::vector<VertexRange> dirty, active;
    bool indicesChanged = false;
};
struct PreparedDraw
{
    const MeshDraw* draw = nullptr;
    BatchPage* page = nullptr;
};
// Display-only cache. Group IDs are optional locality hints, never geometry ownership.
class MeshBatchCache
{
public:
    std::vector<PreparedDraw> prepare(const MeshFrame&, const MeshBatchPolicy&);
    void clear()
    {
        pages_.clear();
    }

private:
    std::map<std::uint64_t, BatchPage> pages_;
    bool update(BatchPage&, std::span<const MeshDraw>, const MeshBatchPolicy&);
};
} // namespace ga::render::detail
