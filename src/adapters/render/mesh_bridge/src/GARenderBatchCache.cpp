#include "GARenderBatchCache.h"

#include <algorithm>
#include <stdexcept>

namespace ga::render::detail
{
namespace
{
constexpr std::size_t MinimumBatchMembers = 2;
bool compatible(const MeshDraw& first, const MeshDraw& draw)
{
    return draw.geometry->lines.empty() && !draw.wireframe && !draw.showNormals && draw.color.a == 1 && first.model == draw.model &&
           first.color == draw.color && first.normalColors == draw.normalColors;
}
} // namespace
RenderBatchPlan RenderBatchCache::prepare(const MeshFrame& input, const MeshBatchPolicy& policy) const
{
    if (policy.enabled && (!policy.maximumPageMembers || !policy.maximumPageVertices))
        throw std::invalid_argument("Batch page budgets must be positive");
    RenderBatchPlan plan;
    plan.frame.viewProjection = input.viewProjection;
    plan.frame.background = input.background;
    plan.frame.meshes.reserve(input.meshes.size());
    if (!policy.enabled)
    {
        plan.frame.meshes = input.meshes;
        return plan;
    }
    std::map<std::uint64_t, std::size_t> runs;
    for (std::size_t i = 0; i < input.meshes.size(); ++i)
        if (i == 0 || input.meshes[i].batchGroup != input.meshes[i - 1].batchGroup)
            ++runs[input.meshes[i].batchGroup];
    for (std::size_t begin = 0; begin < input.meshes.size();)
    {
        const auto& first = input.meshes[begin];
        auto end = begin + 1;
        while (end < input.meshes.size() && input.meshes[end].batchGroup == first.batchGroup)
            ++end;
        bool accepted = first.batchGroup && runs[first.batchGroup] == 1 && end - begin >= MinimumBatchMembers &&
                        end - begin <= policy.maximumPageMembers;
        std::size_t vertices = 0;
        for (auto i = begin; accepted && i < end; ++i)
        {
            const auto& draw = input.meshes[i];
            if (!compatible(first, draw) || draw.geometry->triangles.size() > policy.maximumPageVertices - vertices)
                accepted = false;
            else
                vertices += draw.geometry->triangles.size();
        }
        if (!accepted || vertices == 0)
        {
            plan.frame.meshes.insert(plan.frame.meshes.end(), input.meshes.begin() + begin, input.meshes.begin() + end);
            begin = end;
            continue;
        }
        RenderBatchPage page;
        std::vector<std::uint64_t> ids;
        page.members.reserve(end - begin);
        ids.reserve(end - begin);
        for (auto i = begin; i < end; ++i)
        {
            page.members.push_back({input.meshes[i].id, input.meshes[i].geometry});
            ids.push_back(input.meshes[i].id);
        }
        const auto old = pages_.find(first.batchGroup);
        if (old != pages_.end() && old->second.members == page.members)
            page.geometry = old->second.geometry;
        else
        {
            // Exact input order, no transform baking or global repacking; replace this bounded page only.
            auto geometry = std::make_shared<MeshGeometry>();
            geometry->triangles.reserve(vertices);
            for (const auto& member : page.members)
                geometry->triangles.insert(geometry->triangles.end(), member.geometry->triangles.begin(),
                                           member.geometry->triangles.end());
            page.geometry = std::move(geometry);
            ++plan.rebuiltPages;
        }
        auto draw = first;
        draw.geometry = page.geometry;
        plan.frame.meshes.push_back(std::move(draw));
        plan.members.emplace(first.id, std::move(ids));
        plan.pages.emplace(first.batchGroup, std::move(page));
        begin = end;
    }
    return plan;
}
} // namespace ga::render::detail
