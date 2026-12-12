#pragma once
#include "GAMeshFrame.h"

#include <map>

namespace ga::render::detail
{
struct RenderBatchMember
{
    std::uint64_t id;
    std::shared_ptr<const MeshGeometry> geometry;
    bool operator==(const RenderBatchMember&) const = default;
};
struct RenderBatchPage
{
    std::vector<RenderBatchMember> members;
    std::shared_ptr<const MeshGeometry> geometry;
};
struct RenderBatchPlan
{
    MeshFrame frame;
    std::map<std::uint64_t, RenderBatchPage> pages;
    std::map<std::uint64_t, std::vector<std::uint64_t>> members;
    std::size_t rebuiltPages = 0;
};
// Prepare without changing the committed cache. The bridge commits only after all uploads succeed.
class RenderBatchCache
{
public:
    RenderBatchPlan prepare(const MeshFrame&, const MeshBatchPolicy&) const;
    void commit(RenderBatchPlan& plan) noexcept
    {
        pages_.swap(plan.pages);
    }
    void clear() noexcept
    {
        pages_.clear();
    }

private:
    std::map<std::uint64_t, RenderBatchPage> pages_;
};
} // namespace ga::render::detail
