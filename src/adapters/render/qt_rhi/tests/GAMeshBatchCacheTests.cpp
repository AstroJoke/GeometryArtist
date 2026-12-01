#include "GAMeshBatchCache.h"

#include <iostream>
#include <stdexcept>
using namespace ga::render;
namespace
{
void require(bool v)
{
    if (!v)
        throw std::runtime_error("Batch cache regression");
}
std::shared_ptr<const MeshGeometry> geometry(int triangles)
{
    auto g = std::make_shared<MeshGeometry>();
    for (int i = 0; i < triangles; ++i)
    {
        g->triangles.push_back({{float(i), 0, 0}, {0, 0, 1}});
        g->triangles.push_back({{float(i) + 1, 0, 0}, {0, 0, 1}});
        g->triangles.push_back({{float(i), 1, 0}, {0, 0, 1}});
    }
    return g;
}
} // namespace
int main()
{
    try
    {
        MeshFrame f;
        for (std::uint64_t i = 1; i <= 8; ++i)
        {
            f.meshes.push_back({i, geometry(2)});
            f.meshes.back().batchGroup = i <= 4 ? 1 : 2;
        }
        detail::MeshBatchCache cache;
        MeshBatchPolicy policy{true, 4, 64};
        auto result = cache.prepare(f, policy);
        require(result.size() == 2 && result[0].page && result[1].page);
        require(result[0].page->indices.size() == 24 && result[0].page->dirty.size() == 4);
        result = cache.prepare(f, policy);
        require(result[0].page->dirty.empty() && !result[0].page->indicesChanged);
        const auto offset = result[0].page->memberRanges.at(1).offset;
        f.meshes[0].geometry = geometry(2);
        result = cache.prepare(f, policy);
        require(result[0].page->dirty.size() == 1 && result[0].page->dirty[0].count == 6);
        require(!result[0].page->indicesChanged && result[1].page->dirty.empty());
        require(result[0].page->memberRanges.at(1).offset == offset);
        f.meshes.erase(f.meshes.begin() + 1);
        result = cache.prepare(f, policy);
        require(result[0].page->dirty.empty() && result[0].page->indicesChanged &&
                result[0].page->indices.size() == 18);
        f.meshes[0].geometry = geometry(7);
        result = cache.prepare(f, policy);
        require(result[0].page && !result[0].page->dirty.empty() && result[1].page->dirty.empty());
        for (auto& d : f.meshes)
        {
            d.model.elements[12] = 2;
            d.color = {0, 1, 0, 1};
        }
        result = cache.prepare(f, policy);
        require(result[0].page->dirty.empty() && result[1].page->dirty.empty());
        f.meshes[0].color = {1, 0, 0, 1};
        result = cache.prepare(f, policy);
        require(!result[0].page && result.back().page);
        f.meshes[0].color = {0, 1, 0, 1};
        f.meshes[0].wireframe = true;
        result = cache.prepare(f, policy);
        require(!result[0].page);
        f.meshes[0].wireframe = false;
        f.meshes[0].geometry = geometry(64);
        result = cache.prepare(f, policy);
        require(!result[0].page && result.back().page);
        f.meshes[0].geometry = geometry(2);
        std::swap(f.meshes[1], f.meshes[4]);
        result = cache.prepare(f, policy);
        for (auto item : result)
            require(!item.page); // noncontiguous groups retain order
        f.meshes.clear();
        require(cache.prepare(f, policy).empty());
        for (std::uint64_t i = 1; i <= 4; ++i)
        {
            f.meshes.push_back({i, geometry(4)});
            f.meshes.back().batchGroup = 1;
        }
        result = cache.prepare(f, policy);
        require(result[0].page);
        f.meshes.erase(f.meshes.begin() + 2); // Fragment the full page before enlarging its first member.
        f.meshes[0].geometry = geometry(8);
        result = cache.prepare(f, policy);
        require(result[0].page && result[0].page->dirty.size() == 3);
        require(result[0].page->indices.size() == 48);
        policy.enabled = false;
        result = cache.prepare(f, policy);
        require(result.size() == 3 && !result[0].page);
        f.meshes.clear();
        require(cache.prepare(f, policy).empty());
        std::cout << "Batch locality, partial update, deletion, growth, uniform and fallback checks passed\n";
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
