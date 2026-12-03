#include "GAMeshBatchCache.h"

#include <algorithm>
#include <bit>
#include <set>

namespace ga::render::detail
{
namespace
{
bool compatible(const MeshDraw& a, const MeshDraw& b)
{
    return b.geometry->lines.empty() && !b.wireframe && !b.showNormals && b.color.a == 1.0f && a.model == b.model && a.color == b.color &&
           a.normalColors == b.normalColors;
}
std::size_t capacity(std::size_t count)
{
    return std::bit_ceil(std::max(count, std::size_t(1)));
}
} // namespace
bool MeshBatchCache::update(BatchPage& page, std::span<const MeshDraw> draws, const MeshBatchPolicy& policy)
{
    if (draws.size() > policy.maximumPageMembers)
        return false;
    std::size_t required = 0;
    for (const auto& draw : draws)
    {
        if (!compatible(draws.front(), draw))
            return false;
        const auto size = capacity(draw.geometry->triangles.size());
        if (size > policy.maximumPageVertices - required)
            return false;
        required += size;
    }
    page.dirty.clear();
    page.active.clear();
    std::set<std::uint64_t> live;
    for (const auto& draw : draws)
        live.insert(draw.id);
    std::erase_if(page.memberRanges,
                  [&](const auto& item)
                  {
                      return !live.contains(item.first);
                  });
    for (const auto& draw : draws)
    {
        auto it = page.memberRanges.find(draw.id);
        if (it != page.memberRanges.end() && it->second.capacity < draw.geometry->triangles.size())
            page.memberRanges.erase(it);
    }
    bool repack = page.vertices.size() != policy.maximumPageVertices;
    for (const auto& draw : draws)
    {
        if (page.memberRanges.contains(draw.id))
            continue;
        std::vector<VertexRange> used;
        for (const auto& [id, slot] : page.memberRanges)
            used.push_back({slot.offset, slot.capacity});
        std::sort(used.begin(), used.end(),
                  [](auto a, auto b)
                  {
                      return a.offset < b.offset;
                  });
        const auto size = capacity(draw.geometry->triangles.size());
        std::size_t offset = 0;
        for (auto range : used)
        {
            if (offset + size <= range.offset)
                break;
            offset = range.offset + range.count;
        }
        if (offset + size > policy.maximumPageVertices)
        {
            repack = true;
            break;
        }
        page.memberRanges.emplace(draw.id, BatchSlot{offset, size, {}});
    }
    // Fragmentation/capacity changes repack this page only, never unrelated pages.
    if (repack)
    {
        page.memberRanges.clear();
        page.vertices.resize(policy.maximumPageVertices);
        std::size_t offset = 0;
        for (const auto& draw : draws)
        {
            const auto size = capacity(draw.geometry->triangles.size());
            page.memberRanges.emplace(draw.id, BatchSlot{offset, size, {}});
            offset += size;
        }
    }
    std::vector<std::uint64_t> order;
    for (const auto& draw : draws)
        order.push_back(draw.id);
    bool topologyChanged = repack || order != page.order;
    for (const auto& draw : draws)
    {
        const auto& slot = page.memberRanges.at(draw.id);
        topologyChanged =
            topologyChanged || !slot.geometry || slot.geometry->triangles.size() != draw.geometry->triangles.size();
    }
    std::vector<std::uint32_t> indices;
    if (topologyChanged)
        indices.reserve(required);
    for (const auto& draw : draws)
    {
        auto& slot = page.memberRanges.at(draw.id);
        const auto count = draw.geometry->triangles.size();
        if (count)
            page.active.push_back({slot.offset, count});
        if (slot.geometry != draw.geometry)
        {
            std::copy(draw.geometry->triangles.begin(), draw.geometry->triangles.end(),
                      page.vertices.begin() + slot.offset);
            if (count)
                page.dirty.push_back({slot.offset, count});
            slot.geometry = draw.geometry;
        }
        if (topologyChanged)
            for (std::size_t i = 0; i < count; ++i)
                indices.push_back(static_cast<std::uint32_t>(slot.offset + i));
    }
    page.indicesChanged = topologyChanged && page.indices != indices;
    page.order = std::move(order);
    if (page.indicesChanged)
        page.indices = std::move(indices);
    return true;
}
std::vector<PreparedDraw> MeshBatchCache::prepare(const MeshFrame& frame, const MeshBatchPolicy& policy)
{
    std::vector<PreparedDraw> result;
    if (!policy.enabled)
    {
        pages_.clear();
        result.reserve(frame.meshes.size());
        for (const auto& draw : frame.meshes)
            result.push_back({&draw, nullptr});
        return result;
    }
    std::map<std::uint64_t, std::size_t> runs;
    for (std::size_t i = 0; i < frame.meshes.size(); ++i)
        if (i == 0 || frame.meshes[i].batchGroup != frame.meshes[i - 1].batchGroup)
            ++runs[frame.meshes[i].batchGroup];
    std::set<std::uint64_t> livePages;
    for (std::size_t begin = 0; begin < frame.meshes.size();)
    {
        const auto& first = frame.meshes[begin];
        std::size_t end = begin + 1;
        while (end < frame.meshes.size() && frame.meshes[end].batchGroup == first.batchGroup)
            ++end;
        bool batched = false;
        // Batch contiguous runs only, preserving original draw/triangle order at depth ties.
        if (policy.enabled && first.batchGroup && runs[first.batchGroup] == 1 && end - begin > 1)
        {
            auto& page = pages_[first.batchGroup];
            batched = update(page, std::span(frame.meshes).subspan(begin, end - begin), policy);
            if (batched)
            {
                livePages.insert(first.batchGroup);
                result.push_back({&first, &page});
            }
        }
        if (!batched)
            for (auto i = begin; i < end; ++i)
                result.push_back({&frame.meshes[i], nullptr});
        begin = end;
    }
    std::erase_if(pages_,
                  [&](const auto& item)
                  {
                      return !livePages.contains(item.first);
                  });
    return result;
}
} // namespace ga::render::detail
